// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "update/updater.hpp"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_ota_ops.h>

#include <mutex>

#include "board/sd_card.hpp"
#include "board/sd_writer.hpp"
#include "radar/map_layer.hpp"
#include "radar/route_info.hpp"
#include "settings.hpp"
#include "update/public_key.hpp"
#include "version.hpp"

// The Arduino libraries would accept every new program at once.
extern "C" bool verifyRollbackLater() { return true; }

namespace updater {
namespace {

// Where the versions are. These addresses are in every device: they must stay.
constexpr char kListUrl[] = "https://raw.githubusercontent.com/jradar-project/jradar/main/updates/";
constexpr char kFilesUrl[] = "https://github.com/jradar-project/jradar/releases/download/";
constexpr uint32_t kFirstCheckMs = 120000, kCheckEveryMs = 86400000;

constexpr uint32_t kPieceMs = 20000;  // then the radar gets new data
constexpr uint32_t kRetryMs = 10000;
constexpr int kMaxErrors = 5;  // in a row
constexpr size_t kBlock = 4096;

std::mutex mutex;  // guards these
Status now;
update::Release release;
std::string listText;  // as it was signed
int errors = 0;
uint32_t waitSince = 0;
bool loadAfterCheck = false;
bool quiet = false;      // checked by itself: no message if there is no answer
bool cardFilled = false;  // the main loop has to read the card again
uint32_t answered = 0;   // time of the last answer
uint32_t laterSince = 0;

bool tunnel = false;
#if CYD_DEBUG
NetworkServer* server = nullptr;
#endif

void set(State s, const char* problem = "") {
  std::lock_guard<std::mutex> lock(mutex);
  now.state = s;
  now.problem = problem;
  errors = 0;
  waitSince = 0;
}

// Something that may be better later. After some of them in a row it is a failure.
void trouble(const char* problem, State before) {
  std::lock_guard<std::mutex> lock(mutex);
  if (now.state != before) return;  // canceled
  now.problem = problem;
  waitSince = millis() | 1;
  if (++errors < kMaxErrors) return;
  now.state = quiet && before == State::Checking ? State::Idle : State::Failed;
}

// A connection that exists only during one piece of work.
class Download {
 public:
  Download() {
    http_.setReuse(true);
    http_.setUserAgent("jradar");
    http_.setConnectTimeout(8000);
    http_.setTimeout(8000);
    http_.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);  // GitHub sends files from another address
  }
  ~Download() { http_.end(); }

  // Returns the HTTP code. "from": continue at this byte.
  int get(const char* base, const std::string& path, uint32_t from) {
    http_.end();
#if CYD_DEBUG
    if (tunnel) {
      const uint32_t start = millis();
      while (!plain_.connected() && millis() - start < 5000) {
        plain_ = server->accept();
        delay(10);
      }
      // Not with a URL: that function closes a connection which exists already.
      if (!plain_.connected() || !http_.begin(plain_, "pc", 80, ("/" + path).c_str(), false)) return -1;
      return request(from);
    }
#endif
    if (!tls_) {
      tls_.reset(new (std::nothrow) NetworkClientSecure);
      if (!tls_) return -1;
      tls_->useBuiltinCACertBundle();
      tls_->setHandshakeTimeout(10);
    }
    return http_.begin(*tls_, (base + path).c_str()) ? request(from) : -1;
  }
  int length() { return http_.getSize(); }
  // At least one byte; 0: ended or broken.
  size_t read(uint8_t* out, size_t size) {
    NetworkClient& s = http_.getStream();
    const uint32_t start = millis();
    while (millis() - start < 8000) {
      const int n = s.available();
      if (n > 0) return max(0, s.read(out, min<size_t>(size, n)));
      if (!s.connected()) return 0;
      delay(2);
    }
    return 0;
  }

 private:
  int request(uint32_t from) {
    if (from) http_.addHeader("Range", ("bytes=" + std::to_string(from) + "-").c_str());
    return http_.GET();
  }
  std::unique_ptr<NetworkClientSecure> tls_;
  NetworkClient plain_;
  HTTPClient http_;
};

// What a version needs. The program is not needed for the own version.
std::vector<const update::Item*> itemsOf(const update::Release& r, bool withProgram) {
  std::vector<const update::Item*> items;
  for (const auto& f : r.files) items.push_back(&f);
  if (withProgram) items.push_back(&r.program);
  return items;
}

void checkNow() {
  bool own;
  {
    std::lock_guard<std::mutex> lock(mutex);
    own = now.filling;
  }
  std::string text;
  {
    Download d;
    const int code = own ? d.get(kFilesUrl, "v" + std::to_string(kRelease) + "/release.json", 0)
                         : d.get(kListUrl, settings::updateTest() ? "test.json" : "stable.json", 0);
    if (code != 200) return trouble("no answer", State::Checking);
    const int size = d.length();
    if (size <= 0 || size > int(update::kMaxListSize)) return set(State::Failed, "list not valid");
    text.resize(size);
    for (size_t at = 0; at < text.size();) {
      const size_t n = d.read(reinterpret_cast<uint8_t*>(&text[at]), text.size() - at);
      if (!n) return trouble("connection broken", State::Checking);
      at += n;
    }
  }
  update::Release r;
  const auto result = update::read(text.data(), text.size(), update::kPublicKeys,
                                   sizeof(update::kPublicKeys) / sizeof(update::kPublicKeys[0]), r);
  if (result == update::Result::Signature) return set(State::Failed, "signature not valid");
  if (result != update::Result::Ok || (own && r.version != kRelease)) return set(State::Failed, "list not valid");
  answered = millis() | 1;
  if (!own && r.version <= kRelease) return set(State::UpToDate);
  uint64_t missing = 0;
  sd_writer::Card card;
  const bool hasCard = card.open();
  for (const auto* item : itemsOf(r, !own)) {
    if (!hasCard || card.size(update::cardName(*item).c_str()) != item->size) missing += item->size;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (now.state != State::Checking) return;
  release = std::move(r);
  listText = std::move(text);
  now = {};
  now.state = loadAfterCheck ? State::Loading : State::Available;
  now.version = release.version;
  now.name = release.name;
  now.totalKb = std::max<uint32_t>(1, missing / 1024);
  now.filling = own;
  errors = 0;
}

bool canceled() {
  std::lock_guard<std::mutex> lock(mutex);
  return now.state != State::Loading;
}
void progress(uint32_t doneKb) {
  std::lock_guard<std::mutex> lock(mutex);
  now.doneKb = doneKb;
  now.problem = "";  // it goes on
}

// One file, or a part of it if the time is over. Returns true if it is complete and checked.
bool loadItem(sd_writer::Card& card, Download& d, const update::Item& item, uint8_t* block, uint32_t before,
              uint32_t until) {
  const std::string name = update::cardName(item), part = update::cardName(item, "TMP");
  int64_t have = std::max<int64_t>(0, card.size(part.c_str()));
  if (have > item.size) have = 0;
  if (have < item.size) {
    const int code = d.get(kFilesUrl, item.path, uint32_t(have));
    if (code != 200 && code != 206) {
      trouble("no answer", State::Loading);
      return false;
    }
    if (code == 200) have = 0;  // the server sends everything
    if (d.length() != int(item.size - have)) {
      set(State::Failed, "file not valid");
      return false;
    }
    sd_writer::File f;
    if (!f.open(card, part.c_str(), have > 0)) {
      set(State::Failed, "card not writable");
      return false;
    }
    size_t filled = 0;
    bool broken = false;
    while (have < item.size && !broken) {
      const size_t n = d.read(block + filled, std::min<int64_t>(kBlock, item.size - have) - filled);
      broken = !n;
      filled += n;
      if (filled && (broken || filled == kBlock || have + filled == item.size)) {
        if (!f.write(block, filled)) {
          set(State::Failed, "card not writable");
          return false;
        }
        have += filled;
        filled = 0;
        progress((before + uint32_t(have)) / 1024);
        if (canceled() || int32_t(millis() - until) >= 0) break;
      }
    }
    if (!f.close()) {
      set(State::Failed, "card not writable");
      return false;
    }
    if (broken && have < item.size) trouble("connection broken", State::Loading);
    if (have < item.size) return false;
  }
  // As it is on the card, not as it came from the network.
  uint8_t sha256[32];
  if (!card.hash(part.c_str(), block, kBlock, sha256)) {
    set(State::Failed, "card not readable");
    return false;
  }
  if (memcmp(sha256, item.sha256, 32)) {
    card.remove(part.c_str());
    trouble("file damaged", State::Loading);
    return false;
  }
  card.remove(name.c_str());  // same name with another size: damaged
  if (!card.rename(part.c_str(), name.c_str())) {
    set(State::Failed, "card not writable");
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  errors = 0;
  return true;
}

void loadNow() {
  const uint32_t until = millis() + kPieceMs;
  sd_writer::Card card;
  std::unique_ptr<uint8_t[]> block(new (std::nothrow) uint8_t[kBlock]);
  if (!block || !card.open()) return set(State::Failed, "no SD card");
  // "release" changes only in checkNow(), in the same task.
  const bool own = status().filling;
  const auto items = itemsOf(release, !own);
  std::vector<const update::Item*> missing;
  uint64_t total = 0, done = 0;
  for (const auto* item : items) {
    if (card.size(update::cardName(*item).c_str()) == item->size) continue;
    missing.push_back(item);
    total += item->size;
    done += std::max<int64_t>(0, card.size(update::cardName(*item, "TMP").c_str()));
  }
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!now.totalKb) now.totalKb = std::max<uint32_t>(1, total / 1024);
  }
  if (card.freeBytes() < total - done + (1 << 20)) return set(State::Failed, "SD card full");
  const uint32_t before = now.totalKb * 1024 - uint32_t(std::min<uint64_t>(total, now.totalKb * 1024ull));
  uint32_t finished = before;
  {
    Download d;
    for (const auto* item : missing) {
      if (canceled() || int32_t(millis() - until) >= 0 || !loadItem(card, d, *item, block.get(), finished, until)) return;
      finished += item->size;
    }
  }
  // The list comes last: it says that everything is there.
  const std::string name = update::listName(release.version);
  sd_writer::File f;
  if (!f.open(card, name.c_str(), false) || !f.write(listText.data(), listText.size()) || !f.close()) {
    return set(State::Failed, "card not writable");
  }
  set(own ? State::UpToDate : State::Ready);
  std::lock_guard<std::mutex> lock(mutex);
  now.filling = false;
  cardFilled = own;
}

void installNow() {
  sd_writer::Card card;
  std::unique_ptr<uint8_t[]> block(new (std::nothrow) uint8_t[kBlock]);
  if (!block || !card.open()) return set(State::Failed, "no SD card");
  const auto& item = release.program;
  const std::string name = update::cardName(item);
  uint8_t sha256[32];
  if (card.size(name.c_str()) != item.size || !card.hash(name.c_str(), block.get(), kBlock, sha256) ||
      memcmp(sha256, item.sha256, 32)) {
    card.remove(name.c_str());  // is loaded again
    return set(State::Failed, "file damaged");
  }
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  esp_ota_handle_t handle = 0;
  if (!target || esp_ota_begin(target, item.size, &handle) != ESP_OK) return set(State::Failed, "not installable");
  uint32_t at = 0;
  const bool ok = card.read(name.c_str(), block.get(), kBlock, [&](size_t n) {
    at += n;
    progress(at / 1024);
    return esp_ota_write(handle, block.get(), n) == ESP_OK;
  });
  // esp_ota_end checks the program once more, as it is in the flash memory now.
  if (!ok || at != item.size) {
    esp_ota_abort(handle);
    return set(State::Failed, "not installable");
  }
  if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(target) != ESP_OK) {
    return set(State::Failed, "not installable");
  }
  settings::setTriedUpdate(release.version);
  Serial.printf("update: version %d installed, restart\n", release.version);
  delay(300);
  ESP.restart();
}

// Removes what belongs neither to the running version nor to the user.
void cleanUp() {
  sd_writer::Card card;
  std::string text;
  update::Release r;
  if (!card.open()) return;
  const std::string own = update::listName(kRelease);
  const int64_t size = card.size(own.c_str());
  if (size <= 0 || size > int64_t(update::kMaxListSize)) return;
  text.reserve(size);
  char block[256];
  if (!card.read(own.c_str(), block, sizeof(block), [&](size_t n) { text.append(block, n); return true; }) ||
      update::parse(text.data(), text.size(), r) != update::Result::Ok) {
    return;
  }
  std::vector<std::string> remove;
  card.list([&](const char* name, uint32_t) {
    if (!update::ownName(name) || own == name) return;
    for (const auto& item : r.files) {
      if (update::cardName(item) == name) return;
    }
    remove.push_back(name);
  });
  for (const auto& name : remove) card.remove(name.c_str());
  Serial.printf("update: %u old files removed\n", unsigned(remove.size()));
}

bool cleanUpDue = false;
bool skippedChanged = true;

}  // namespace

bool configured() { return kListUrl[0] || tunnel; }

namespace {
bool startCheck(bool own, bool alone, bool loadThem = false) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!configured() || now.state == State::Checking || now.state == State::Loading || now.state == State::Installing) return false;
  now = {};
  now.state = State::Checking;
  loadAfterCheck = loadThem;
  now.filling = own;
  quiet = alone;
  laterSince = 0;
  errors = 0;
  waitSince = 0;
  return true;
}
}  // namespace

void check() { startCheck(false, false); }
bool checkOwn(bool loadThem) { return kRelease && startCheck(true, false, loadThem); }

void poll(bool online) {
  bool filled;
  {
    std::lock_guard<std::mutex> lock(mutex);
    filled = cardFilled;
    cardFilled = false;
  }
  if (filled && !sd_writer::inUse()) {
    sd_card::begin();
    map_layer::begin();
    route_info::begin();
  }
  static bool first = true;
  if (first) {
    first = false;
    // A version that did not start is not offered again by itself. The user can still ask for it.
    const int tried = wentBack() ? settings::triedUpdate() : 0;
    if (tried > kRelease) settings::setSkippedUpdate(tried);
  }
  static uint32_t last = 0;
  const uint32_t t = millis();
  // Development versions have no number: every version would be newer.
  if (!online || !kRelease || t < kFirstCheckMs || (last && t - last < kCheckEveryMs) || !settings::updateSearch()) return;
  last = t | 1;
  const State s = status().state;
  if (s == State::Idle || s == State::UpToDate || s == State::Available) startCheck(false, true);
}

bool notice() {
  std::lock_guard<std::mutex> lock(mutex);
  if (now.filling || (now.state != State::Available && now.state != State::Ready)) return false;
  if (laterSince && millis() - laterSince < kCheckEveryMs) return false;
  static int skipped = -1;
  if (skippedChanged || skipped < 0) skipped = settings::skippedUpdate();
  skippedChanged = false;
  return now.version != skipped;
}

void later() {
  std::lock_guard<std::mutex> lock(mutex);
  laterSince = millis() | 1;
}

void skip() {
  const int version = status().version;
  settings::setSkippedUpdate(version);
  std::lock_guard<std::mutex> lock(mutex);
  skippedChanged = true;
}

int32_t checkedAgo() { return answered ? int32_t((millis() - answered) / 1000) : -1; }

bool cardIncomplete() {
  if (!kRelease || !configured() || sd_card::state() != sd_card::State::Ready) return false;
  for (int i = 0; i < sd_card::kFiles; ++i) {
    if (!sd_card::has(sd_card::File(i))) return true;
  }
  return false;
}

void load() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!release.version || (now.state != State::Available && now.state != State::Failed)) return;
  now.state = State::Loading;
  now.problem = "";
  now.doneKb = now.totalKb = 0;
  now.version = release.version;
  now.name = release.name;
  errors = 0;
  waitSince = 0;
}

void install() {
  std::lock_guard<std::mutex> lock(mutex);
  if (now.state != State::Ready) return;
  now.state = State::Installing;
  now.doneKb = 0;
  now.totalKb = release.program.size / 1024;
}

void confirm(bool works) {
  static bool done = false;
  if (done || !works || millis() < 30000) return;
  done = true;
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
      state != ESP_OTA_IMG_PENDING_VERIFY) {
    return;
  }
  esp_ota_mark_app_valid_cancel_rollback();
  Serial.println("update: new version confirmed");
  std::lock_guard<std::mutex> lock(mutex);
  cleanUpDue = true;
}

bool wentBack() {
  const esp_partition_t* bad = esp_ota_get_last_invalid_partition();
  return bad && bad != esp_ota_get_running_partition();
}

void cancel() {
  std::lock_guard<std::mutex> lock(mutex);
  if (now.state == State::Loading) now.state = State::Available;
  now.problem = "";
  if (now.state == State::Checking) now.state = State::Idle;
}

Status status() {
  std::lock_guard<std::mutex> lock(mutex);
  return now;
}

std::vector<update::Change> changes() {
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<update::Change> out;
  for (const auto& c : release.changes) {
    if (c.version > kRelease) out.push_back(c);
  }
  return out;
}

bool hasWork() {
  std::lock_guard<std::mutex> lock(mutex);
  if (cleanUpDue || now.state == State::Installing) return true;
  if (now.state != State::Checking && now.state != State::Loading) return false;
  return !waitSince || millis() - waitSince > kRetryMs;
}

void work() {
  const State s = status().state;
  bool clean;
  {
    std::lock_guard<std::mutex> lock(mutex);
    clean = cleanUpDue;
    cleanUpDue = false;
  }
  if (clean) cleanUp();
  if (s == State::Installing) installNow();
  if (s == State::Checking) checkNow();
  if (s == State::Loading) loadNow();
}

#if CYD_DEBUG
bool command(const char* s) {
  if (!strcmp(s, "tunnel")) {  // the PC connects to the device and answers over this connection
    if (!server) {
      server = new NetworkServer(8081);
      server->begin();
    }
    tunnel = true;
  } else if (!strcmp(s, "check")) {
    check();
  } else if (!strcmp(s, "own")) {
    checkOwn();
  } else if (!strcmp(s, "load")) {
    load();
  } else if (!strcmp(s, "install")) {
    install();
  } else if (!strcmp(s, "clean")) {  // after tests: removes all files of updates from the card
    sd_writer::Card card;
    std::vector<std::string> names;
    if (!card.open()) return false;
    card.list([&](const char* name, uint32_t) { if (update::ownName(name)) names.push_back(name); });
    settings::setTriedUpdate(0);
    settings::setSkippedUpdate(0);
    skippedChanged = true;
    for (const auto& name : names) card.remove(name.c_str());
    Serial.printf("update: %u files removed\n", unsigned(names.size()));
  } else if (!strcmp(s, "cancel")) {
    cancel();
  } else if (strcmp(s, "status")) {
    return false;
  }
  const Status x = status();
  Serial.printf("update: running %d%s, state %d, version %d %s, %u of %u KB, errors %d %s\n", kRelease, wentBack() ? " again" : "", int(x.state), x.version, x.name.c_str(),
                unsigned(x.doneKb), unsigned(x.totalKb), errors, x.problem);
  return true;
}
#endif

}  // namespace updater
