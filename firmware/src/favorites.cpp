// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "favorites.hpp"

#include <Preferences.h>

#include <algorithm>

#include "radar/altitude_band.hpp"

namespace favorites {
namespace {

// Each list is stored as one block: version, number, entries.
constexpr uint8_t kVersion = 2, kViewVersion = 3;
constexpr char kSpace[] = "cyd_fav", kViews[] = "views", kTraffic[] = "traffic";

std::vector<View> viewList;
std::vector<Traffic> trafficList;
bool testMode = false;

template <class T>
void sort(std::vector<T>& list) {
  std::sort(list.begin(), list.end(), [](const T& a, const T& b) {
    const int c = strcasecmp(a.name, b.name);
    return c ? c < 0 : a.id < b.id;
  });
}

template <class T>
bool store(const std::vector<T>& list, const char* key) {
  if (testMode) return true;
  std::vector<uint8_t> block(2 + list.size() * sizeof(T));
  block[0] = std::is_same<T, View>::value ? kViewVersion : kVersion;
  block[1] = list.size();
  if (!list.empty()) memcpy(&block[2], list.data(), list.size() * sizeof(T));
  Preferences p;
  p.begin(kSpace, false);
  const bool ok = p.putBytes(key, block.data(), block.size()) == block.size();
  p.end();
  return ok;
}

// Calls use(entry) for each entry of a stored block.
template <class T, class Use>
void read(Preferences& p, const char* key, uint8_t version, Use use) {
  if (!p.isKey(key)) return;
  std::vector<uint8_t> block(p.getBytesLength(key));
  p.getBytes(key, block.data(), block.size());
  if (block.size() < 2 || block[0] != version || block.size() != 2 + block[1] * sizeof(T)) return;
  for (int i = 0; i < block[1]; ++i) {
    T entry;
    memcpy(static_cast<void*>(&entry), &block[2 + i * sizeof(T)], sizeof(T));
    use(entry);
  }
}

// Views without the name of the place.
struct ViewVersion2 {
  uint16_t id;
  int16_t minFl, maxFl;
  uint16_t options;
  char name[32];
  float lat, lon, rangeNm;
};
static_assert(sizeof(ViewVersion2) == 52 && offsetof(View, place) == 52, "beginning of the present one");

// The common list of version 0.5.
struct OldFavorite {
  uint16_t id;
  uint8_t kind;  // place, flight, aircraft
  char name[32], target[12];
  float lat, lon, rangeNm;
  int16_t minFl, maxFl;
};

bool ended(const char* s, size_t size) { return strnlen(s, size) < size; }

template <class T>
const T* find(const std::vector<T>& list, uint16_t id) {
  for (const auto& e : list) {
    if (e.id == id) return &e;
  }
  return nullptr;
}

template <class T>
uint16_t save(std::vector<T>& list, T entry, const char* key) {
  if (!valid(entry)) return 0;
  const auto before = list;
  if (entry.id == 0) {
    if (list.size() >= kMax) return 0;
    for (entry.id = 1; find(list, entry.id);) ++entry.id;
    list.push_back(entry);
  } else {
    const auto it =
        std::find_if(list.begin(), list.end(), [&](const T& x) { return x.id == entry.id; });
    if (it == list.end()) return 0;
    *it = entry;
  }
  sort(list);
  if (store(list, key)) return entry.id;
  list = before;
  return 0;
}

template <class T>
bool remove(std::vector<T>& list, uint16_t id, const char* key) {
  const auto it = std::find_if(list.begin(), list.end(), [&](const T& x) { return x.id == id; });
  if (it == list.end()) return false;
  list.erase(it);
  store(list, key);
  return true;
}

void takeOver(const OldFavorite& o) {
  if (o.kind == 0) {
    View v;
    v.id = viewList.size() + 1;
    memcpy(v.name, o.name, sizeof(v.name));
    v.lat = o.lat;
    v.lon = o.lon;
    v.rangeNm = o.rangeNm;
    v.minFl = o.minFl == 0 ? band::kGround : o.minFl;  // 0 included the ground
    v.maxFl = o.maxFl;
    if (valid(v)) viewList.push_back(v);
  } else {
    Traffic t;
    t.id = trafficList.size() + 1;
    t.kind = o.kind == 1 ? Kind::Flight : Kind::Aircraft;
    memcpy(t.name, o.name, sizeof(t.name));
    memcpy(t.target, o.target, sizeof(t.target));
    if (valid(t)) trafficList.push_back(t);
  }
}

}  // namespace

settings::Radar View::radar() const {
  settings::Radar r;
  r.lat = lat;
  r.lon = lon;
  r.rangeNm = rangeNm;
  r.minFl = minFl;
  r.maxFl = maxFl;
  r.place = place;
  return r;
}

void View::set(const settings::Radar& r, bool rings) {
  lat = r.lat;
  lon = r.lon;
  rangeNm = r.rangeNm;
  minFl = r.minFl;
  maxFl = r.maxFl;
  place = r.place;
  options = rings ? 1 : 0;
}

void load() {
  viewList.clear();
  trafficList.clear();
  Preferences p;
  p.begin(kSpace, false);
  read<View>(p, kViews, kViewVersion, [](const View& v) {
    if (v.id && valid(v)) viewList.push_back(v);
  });
  read<ViewVersion2>(p, kViews, 2, [](const ViewVersion2& o) {
    View v;
    memcpy(static_cast<void*>(&v), &o, sizeof(o));
    if (v.id && valid(v)) viewList.push_back(v);
  });
  read<Traffic>(p, kTraffic, kVersion, [](const Traffic& t) {
    if (t.id && valid(t)) trafficList.push_back(t);
  });
  const bool old = p.isKey("list") && !p.isKey(kViews) && !p.isKey(kTraffic);
  if (old) read<OldFavorite>(p, "list", 1, takeOver);
  p.end();
  sort(viewList);
  sort(trafficList);
  if (old) {  // the old list stays as a backup, it is not read again
    store(viewList, kViews);
    store(trafficList, kTraffic);
  }
}

const std::vector<View>& views() { return viewList; }
const std::vector<Traffic>& traffic() { return trafficList; }
const View* findView(uint16_t id) { return find(viewList, id); }
const Traffic* findTraffic(uint16_t id) { return find(trafficList, id); }

bool valid(const View& v) {
  // Written so that NAN fails, too.
  return v.name[0] && ended(v.name, sizeof(v.name)) && ended(v.place.name, sizeof(v.place.name)) && fabsf(v.lat) <= 85 && fabsf(v.lon) <= 180 &&
         settings::validRange(v.rangeNm) && band::valid(v.minFl, v.maxFl);
}

bool valid(const Traffic& t) {
  if (!t.name[0] || !ended(t.name, sizeof(t.name)) || !ended(t.target, sizeof(t.target)) ||
      t.kind > Kind::Aircraft) {
    return false;
  }
  const size_t n = strlen(t.target);
  return n >= 2 && n <= 10 && std::all_of(t.target, t.target + n, [](char c) {
           return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
         });
}

uint16_t save(View v) { return save(viewList, v, kViews); }
uint16_t save(Traffic t) { return save(trafficList, t, kTraffic); }
bool removeView(uint16_t id) { return remove(viewList, id, kViews); }
bool removeTraffic(uint16_t id) { return remove(trafficList, id, kTraffic); }

const Traffic* match(const char* callsign, const char* registration) {
  for (const auto& t : trafficList) {
    if (!strcmp(t.target, t.kind == Kind::Flight ? callsign : registration)) return &t;
  }
  return nullptr;
}

#if CYD_DEBUG
int oldEntries() {
  Preferences p;
  p.begin(kSpace, true);
  int n = -1;
  if (p.isKey("list")) {
    std::vector<uint8_t> block(p.getBytesLength("list"));
    p.getBytes("list", block.data(), block.size());
    if (block.size() >= 2) n = block[1];
  }
  p.end();
  return n;
}
void useTestList() {
  testMode = true;
  viewList.clear();
  trafficList.clear();
}
#endif

}  // namespace favorites
