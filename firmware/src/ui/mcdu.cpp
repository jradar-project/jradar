// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#include "ui/mcdu.hpp"

#include <algorithm>

#include "board/sd_card.hpp"
#include "radar/coordinates.hpp"
#include "radar/map_layer.hpp"
#include "radar/mcdu_entry.hpp"
#include "radar/view.hpp"
#include "settings.hpp"
#include "ui/emergency_view.hpp"
#include "ui/palette.hpp"
#include "ui/radar_view.hpp"
#include "ui/screens.hpp"
#include "ui/text.hpp"
#include "ui/theme.hpp"
#include "ui/ui.hpp"
#include "ui/update_screen.hpp"

LV_FONT_DECLARE(font_mcdu_big);
LV_FONT_DECLARE(font_mcdu_small);

namespace mcdu {
namespace {

constexpr uint32_t kCyan = 0x3CD7F0, kGreen = 0x46E15A, kWhite = 0xE8E8E8, kAmber = 0xFFAA28;
constexpr uint32_t kCase = 0x4A5460, kKey = 0x2C3036, kKeyDown = 0x5A626C, kEdge = 0x78828E, kGlass = 0x040608;
constexpr int kBigWidth = 11, kSmallWidth = 7;
// Codes of the arrows in the fonts, see tools/make_font.py.
#define ARROW_LEFT "`"
#define ARROW_RIGHT "a"

constexpr int kRows = 4, kTop = 28, kRowH = 42, kKeyW = 48;
constexpr int kPadY = 198, kPadW = 222, kPageKeyW = 46;

WifiManager* net = nullptr;
WebInterface* web = nullptr;

// ---- Pages ---------------------------------------------------------------

enum Item : uint8_t {
  Nothing, Upper, Lower, Range, Center, Emergencies, EmergencyList, Marked, Rings, Symbols, PlusKey,
  AircraftColor, RingColor,
  Wifi, Web, SdCard, ThemeItem, Help, Legend, About, Updates, Restart, Reset,
  FirstLayer  // and all the other layers of the map
};
struct Page {
  const char* title;
  Item items[kRows];
};
constexpr int kMaxPages = 7 + (map_layer::kLayers + kRows - 1) / kRows;
Page pages[kMaxPages];
int pageCount = 0;
int shown = 0;  // stays while the device is on

void collectPages() {
  pageCount = 0;
  pages[pageCount++] = {"RADAR SETUP", {Upper, Lower, Range, Center}};
  for (int first = 0; map_layer::available() && first < map_layer::kLayers; first += kRows) {
    Page& p = pages[pageCount++];
    p = {"MAP LAYERS", {}};
    for (int i = 0; i < kRows && first + i < map_layer::kLayers; ++i) {
      p.items[i] = Item(FirstLayer + first + i);
    }
  }
  pages[pageCount++] = {"TRAFFIC", {EmergencyList, Emergencies, Marked}};
  pages[pageCount++] = {"DISPLAY", {Rings, Symbols, PlusKey}};
  pages[pageCount++] = {"COLORS", {AircraftColor, RingColor, ThemeItem}};
  pages[pageCount++] = {"SYSTEM", {Wifi, Web, SdCard, Updates}};
  pages[pageCount++] = {"HELP", {Help, Legend, About}};
  pages[pageCount++] = {"MAINTENANCE", {Restart, Reset}};
  shown = std::min(shown, pageCount - 1);
}

struct Row {
  char label[36], value[24], right[28];
  uint32_t color, rightColor;
};
Row rows[kRows];

char pad[19] = "";               // scratchpad
const char* message = nullptr;   // covers the scratchpad until it is cleared
bool restartAsked = false;
// Several places for the text of the center: a page to choose from, as on the original.
map_layer::Hit duplicates[map_layer::kMaxHits];
int duplicateCount = 0, duplicatePage = 0;
map_layer::Found duplicateRows[kRows];  // of the page that is shown
constexpr const char* kClear = "CLR";  // in the scratchpad: back to the default

void capitals(char* s) {
  for (; *s; ++s) *s = char(toupper((unsigned char)*s));
}

void describeLevel(char* out, size_t size, int level) {
  if (level >= band::kUnlimited) {
    snprintf(out, size, "NO LIMIT");
  } else {
    band::format(out, size, level);
  }
}

void describe(Item item, Row& r) {
  r = {};
  r.color = kCyan;
  r.rightColor = kGreen;
  auto set = [&r](const char* label, const char* value) {
    snprintf(r.label, sizeof(r.label), "%s", label);
    snprintf(r.value, sizeof(r.value), "%s", value);
  };
  auto prompt = [&](const char* label, const char* value) {  // opens another page
    set(label, value);
    r.color = kWhite;
  };
  const auto& cfg = view::active();
  switch (item) {
    case Nothing: return;
    case Upper:
      set("UPPER LIMIT", "");
      describeLevel(r.value, sizeof(r.value), cfg.maxFl);
      break;
    case Lower:
      set("LOWER LIMIT", "");
      band::format(r.value, sizeof(r.value), cfg.minFl);
      break;
    case Range:
      set("RANGE", "");
      screens::formatRange(r.value, sizeof(r.value), cfg.rangeNm);
      break;
    case Center: {
      const auto& home = settings::radar();
      char at[40];
      coordinates::formatMinutes(at, sizeof(at), home.lat, home.lon);
      set("CENTER", at);
      const char* name = home.centerName();
      snprintf(r.right, sizeof(r.right), "%s", name[0] ? name : map_layer::airportAt(home.lat, home.lon));
      capitals(r.right);
      break;
    }
    case Emergencies: {
      const int nm = settings::emergencyNm();
      set("EMERGENCY ALERT", nm == 0 ? "OFF" : "WORLDWIDE");
      if (nm && nm < settings::kWorldwide) snprintf(r.value, sizeof(r.value), "%d NM", nm);
      break;
    }
    case EmergencyList: {
      const int n = emergency_view::count().all;
      prompt("ACTIVE EMERGENCIES", "<LIST");
      snprintf(r.right, sizeof(r.right), n ? "%d" : "NONE", n);
      if (n) r.rightColor = kAmber;
      break;
    }
    case Marked: set("ONLY MARKED TRAFFIC", settings::trafficOnly() ? "ON" : "OFF"); break;
    case Rings: set("RANGE RINGS", settings::rings() ? "ON" : "OFF"); break;
    case Symbols: set("AIRCRAFT SYMBOLS", settings::planes() ? "PLANES" : "ARROWS"); break;
    case PlusKey: set("PLUS KEY", settings::plusZoomsIn() ? "ZOOM IN" : "LARGER RANGE"); break;
    case AircraftColor:
      set("AIRCRAFT", palette::name(settings::aircraftColor(), theme::current().dark));
      r.color = theme::aircraftColor();
      break;
    case RingColor:
      set("RANGE RINGS", palette::name(settings::ringColor(), theme::current().dark));
      // The shade of the rings would be too dark for a text.
      if (settings::ringColor()) r.color = palette::color(settings::ringColor(), theme::current().dark);
      break;
    case Wifi:
      prompt("WIFI", "<NETWORKS");
      if (net->state() == WifiManager::State::Connected) {
        snprintf(r.right, sizeof(r.right), "%d DBM", net->rssi() / 5 * 5);
      } else {
        snprintf(r.right, sizeof(r.right), "NOT CONNECTED");
        r.rightColor = kAmber;
      }
      break;
    case Web:
      prompt("WEB ACCESS", "<ACCESS");
      snprintf(r.right, sizeof(r.right), "%s", web->hasPassword() && web->enabled() ? "ON" : "OFF");
      break;
    case SdCard: {
      prompt("SD CARD", "<FILES");
      const bool ok = sd_card::state() == sd_card::State::Ready;
      snprintf(r.right, sizeof(r.right), "%s", ok ? "OK" : "NOT AVAILABLE");
      if (!ok) r.rightColor = kAmber;
      break;
    }
    case ThemeItem:
      prompt("COLORS AND STYLE", "<THEME");
      snprintf(r.right, sizeof(r.right), "%s", theme::current().name);
      break;
    case Help: prompt("HOW TO USE", "<HELP"); break;
    case Legend: prompt("SYMBOLS", "<LEGEND"); break;
    case Updates: prompt("NEW VERSIONS", "<UPDATES"); break;
    case About: prompt("VERSION, LICENSES", "<ABOUT"); break;
    case Restart:
      prompt("DEVICE", restartAsked ? "CONFIRM*" : "RESTART*");
      r.color = kAmber;
      break;
    case Reset:
      prompt("ERASE ALL SETTINGS", "<FACTORY RESET");
      r.color = kAmber;
      break;
    default: {
      const auto layer = map_layer::Layer(item - FirstLayer);
      const auto mode = map_layer::mode(layer);
      set(text::kLayerNames[layer], mode == map_layer::Mode::Auto ? text::kAuto
                                    : mode == map_layer::Mode::On ? text::kOn
                                                                  : text::kOff);
      capitals(r.label);
    }
  }
  capitals(r.value);
  capitals(r.right);
}

// ---- Entries -------------------------------------------------------------

const char* problem(mcdu_entry::Result r) {
  switch (r) {
    case mcdu_entry::Result::Ok: return nullptr;
    case mcdu_entry::Result::Range: return "ENTRY OUT OF RANGE";
    default: return "FORMAT ERROR";
  }
}

int duplicatePages() { return (duplicateCount + kRows - 1) / kRows; }

void showDuplicates(int page) {
  duplicatePage = page;
  for (int i = 0; i < kRows; ++i) {
    duplicateRows[i] = {};
    const int k = page * kRows + i;
    if (k < duplicateCount) map_layer::details(duplicates[k], duplicateRows[i]);
  }
}

const char* enterCenter(const char* s) {
  auto c = settings::radar();
  const size_t n = strlen(s);
  if (std::none_of(s, s + n, [](char x) { return x >= '0' && x <= '9'; })) {
    duplicateCount = n < 2 ? 0 : map_layer::findHits(s, duplicates, map_layer::kMaxHits);
    if (!duplicateCount) return "NOT IN DATA BASE";
    showDuplicates(0);
    // Nothing is taken unseen, not even a code: PFO is Paphos, but also the beginning of
    // Pforzheim. Codes come first in the list.
    return nullptr;
  } else {
    coordinates::Position at;
    const auto result = coordinates::parse(s, at);
    if (result == coordinates::Result::Range || result == coordinates::Result::Minutes) {
      return "ENTRY OUT OF RANGE";
    }
    if (result != coordinates::Result::Ok) return "FORMAT ERROR";
    c.setCenter(at.lat, at.lon);
  }
  view::setRegular(c);
  return nullptr;
}

// Takes the text over. Returns a message if that is not possible.
const char* enter(Item item, const char* text) {
  char s[sizeof(pad)];
  mcdu_entry::compact(text, s, sizeof(s));
  const bool clear = !strcmp(s, kClear);
  auto cfg = view::active();
  switch (item) {
    case Upper:
    case Lower: {
      const bool upper = item == Upper;
      int level = upper ? band::kUnlimited : band::kGround;
      const char* error = clear ? nullptr : problem(mcdu_entry::level(s, upper, level));
      if (error) return error;
      band::choose(cfg.minFl, cfg.maxFl, upper, level);
      view::change(cfg);
      return nullptr;
    }
    case Range: {
      if (clear) return "NOT ALLOWED";
      double nm;
      const char* error = problem(mcdu_entry::number(s, settings::kRanges[0], 99999, nm));
      if (error) return error;
      // More than the largest range means the largest one.
      cfg.rangeNm = std::min(settings::kMaxRangeNm, roundf(float(nm) * 10) / 10);
      view::change(cfg);
      return nullptr;
    }
    case Center: return clear ? "NOT ALLOWED" : enterCenter(text);  // may contain a space
    case Emergencies: {
      double nm = 0;
      if (!clear && strcmp(s, "OFF") && strcmp(s, "0")) {
        const char* error = problem(mcdu_entry::number(s, 10, settings::kMaxEmergencyNm, nm));
        if (error) return error;
      }
      settings::setEmergencyNm(int(nm));
      emergency_view::applySettings();
      return nullptr;
    }
    default: return "NOT ALLOWED";
  }
}

// The value as it would be typed.
void copyDown(Item item, const Row& r) {
  snprintf(pad, sizeof(pad), "%s", r.value);
  if (item == Range || item == Emergencies) {
    if (char* unit = strstr(pad, " NM")) *unit = 0;
  }
  if (item == Upper && view::active().maxFl >= band::kUnlimited) pad[0] = 0;
  if (item == Lower && view::active().minFl >= band::kUnlimited) pad[0] = 0;
  if (!strcmp(pad, "0 FT")) strcpy(pad, "0");
  if (!strcmp(pad, "WORLDWIDE")) pad[0] = 0;
}

void keypad(lv_obj_t* screen);
char typed[sizeof(pad)];      // on the keypad
Item typedFor = Nothing;      // set if the keypad was opened for one line

void openKeypad(Item item) {
  snprintf(typed, sizeof(typed), "%s", pad);
  typedFor = item;
  ui::open(keypad);
}

// "direct": the value was tapped instead of the key. That does not exist in the
// original, but is the fastest way to all possible values.
void select(int row, bool direct) {
  if (duplicateCount) {
    if (!duplicateRows[row].title[0]) return;
    auto c = settings::radar();
    c.setCenter(duplicateRows[row].lat, duplicateRows[row].lon, duplicateRows[row].title);
    duplicateCount = 0;
    pad[0] = 0;
    view::setRegular(c);
    return;
  }
  const Item item = pages[shown].items[row];
  if (item == Nothing) return;
  message = nullptr;
  if (item != Restart) restartAsked = false;
  const bool takesText =
      item == Upper || item == Lower || item == Range || item == Center || item == Emergencies;
  // Switches and other pages work no matter what is in the scratchpad.
  if (pad[0] && takesText) {
    message = enter(item, pad);
    if (!message && !duplicateCount) pad[0] = 0;
    return;
  }
  if (!direct && takesText) {
    copyDown(item, rows[row]);
    if (pad[0]) return;
    // Nothing that could be typed, like "NO LIMIT": offer all values instead.
  }
  switch (item) {
    case Upper:
    case Lower: screens::openAltitudeTable(item == Upper); break;
    case Range: ui::open(radar_view::rangeTable); break;
    case Center: openKeypad(Center); break;
    case Emergencies: ui::open(emergency_view::settings); break;
    case EmergencyList: emergency_view::openList(); break;
    case Marked: settings::setTrafficOnly(!settings::trafficOnly()); break;
    case Rings: settings::setRings(!settings::rings()); break;
    case Symbols: settings::setPlanes(!settings::planes()); break;
    case PlusKey: settings::setPlusZoomsIn(!settings::plusZoomsIn()); break;
    case AircraftColor:
    case RingColor: screens::openColors(item == RingColor); break;
    case Wifi: ui::open(screens::wifi); break;
    case Web: ui::open(screens::webAccess); break;
    case SdCard: ui::open(screens::sdCard); break;
    case ThemeItem: ui::open(screens::themes); break;
    case Help: ui::open(radar_view::help); break;
    case Legend: ui::open(radar_view::legend); break;
    case Updates: ui::open(update_screen::build); break;
    case About: ui::open(screens::about); break;
    case Reset: ui::open(screens::factoryReset); break;
    case Restart:
      if (restartAsked) ESP.restart();
      restartAsked = true;
      break;
    default: {
      const auto layer = map_layer::Layer(item - FirstLayer);
      map_layer::setMode(layer, map_layer::Mode((int(map_layer::mode(layer)) + 1) % 3));
    }
  }
}

// ---- Drawing -------------------------------------------------------------

struct Painter {
  lv_layer_t* layer;

  bool hidden(int y0, int y1) const { return y1 < layer->_clip_area.y1 || y0 > layer->_clip_area.y2; }

  void box(int x, int y, int w, int h, uint32_t color, bool key = false) const {
    if (hidden(y, y + h)) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    if (key) {
      d.radius = 4;
      d.border_width = 1;
      d.border_color = lv_color_hex(kEdge);
    }
    const lv_area_t area = {x, y, x + w - 1, y + h - 1};
    lv_draw_rect(layer, &d, &area);
  }

  // x is the left end; "middle" the vertical middle of the capital letters.
  void text(int x, int middle, const char* s, uint32_t color, bool big) const {
    const lv_font_t& font = big ? font_mcdu_big : font_mcdu_small;
    const int capital = font.cap_height, top = middle - capital / 2 - (font.line_height - font.base_line - capital);
    if (!s[0] || hidden(top, top + font.line_height)) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = &font;
    d.color = lv_color_hex(color);
    d.text = s;
    d.text_local = 1;
    const lv_area_t area = {x, top, x + int(strlen(s) + 1) * width(big), top + font.line_height};
    lv_draw_label(layer, &d, &area);
  }
  static int width(bool big) { return big ? kBigWidth : kSmallWidth; }

  void key(int x, int y, int w, int h, const char* s, uint32_t color, bool big, bool down) const {
    box(x, y, w, h, down ? kKeyDown : kKey, true);
    text(x + (w - int(strlen(s)) * width(big)) / 2, y + h / 2, s, color, big);
  }
};

// Which key is held down. -1: none.
int pressed = -1;
lv_obj_t* surface = nullptr;  // everything is drawn on this one object

// Keys of a page: 0 RADAR, 1 to 4 the line select keys, 5 to 8 the values, 9 the
// scratchpad, 10 and 11 the page keys.
lv_area_t pageKeyArea(int key) {
  if (key == 0) return {0, 0, kKeyW, kTop};
  if (key == 9) return {0, kPadY, kPadW, kScreenH};
  if (key >= 10) return {kPadW, kPadY, kScreenW, kScreenH};
  const int y = kTop + (key - 1) % kRows * kRowH;
  if (key < 5) return {0, y, kKeyW, y + kRowH};
  return {kKeyW, y, kScreenW, y + kRowH};
}

bool clearable() { return message || pad[0]; }

int pageKeyAt(int x, int y) {
  if (y >= kPadY - 2) return x < kPadW + 2 ? 9 : x < kPadW + 4 + kPageKeyW ? 10 : 11;
  if (y < kTop) return x < 80 ? 0 : -1;
  const int row = std::min((y - kTop) / kRowH, kRows - 1);
  return row + (x < kKeyW + 4 ? 1 : 5);
}

void drawPage(lv_event_t* e) {
  const Painter p{lv_event_get_layer(e)};
  p.box(0, 0, kScreenW, kScreenH, kCase);
  p.box(kKeyW + 2, 0, kScreenW - kKeyW - 2, kTop + kRows * kRowH, kGlass);
  p.key(2, 1, kKeyW - 4, kTop - 3, "RADAR", kWhite, false, pressed == 0);
  const Page page = duplicateCount ? Page{duplicateCount > 1 ? "DUPLICATE NAMES" : "SELECT PLACE", {}} : pages[shown];
  p.text(kKeyW + 2 + (kScreenW - kKeyW - 2 - int(strlen(page.title)) * kBigWidth) / 2, 13, page.title,
         kWhite, true);
  char number[24];
  snprintf(number, sizeof(number), "%d/%d", duplicateCount ? duplicatePage + 1 : shown + 1,
           duplicateCount ? duplicatePages() : pageCount);
  p.text(kScreenW - 5 - int(strlen(number)) * kSmallWidth, 13, number, kWhite, false);
  for (int i = 0; i < kRows; ++i) {
    const int y = kTop + i * kRowH;
    p.box(2, y + 2, kKeyW - 4, kRowH - 4, pressed == i + 1 ? kKeyDown : kKey, true);
    p.box(14, y + kRowH / 2 - 1, kKeyW - 28, 3, kWhite);
    const Row& r = rows[i];
    if (pressed == i + 5 && r.label[0]) p.box(kKeyW + 4, y, kScreenW - kKeyW - 6, kRowH - 1, kKey);
    p.text(kKeyW + 9, y + 8, r.label, kWhite, false);
    p.text(kKeyW + 9, y + 27, r.value, r.color, true);
    p.text(kScreenW - 6 - int(strlen(r.right)) * kSmallWidth, y + (strlen(r.right) > 12 ? 8 : 29), r.right, r.rightColor, false);
  }
  p.box(2, kPadY, kPadW - 2, 40, pressed == 9 ? kKey : kGlass, true);
  if (message) {
    p.text(11, kPadY + 20, message, kWhite, true);
  } else if (pad[0]) {
    p.text(11, kPadY + 20, pad, kWhite, true);
  } else {
    p.box(11, kPadY + 27, 11, 2, kEdge);
  }
  // The pages go round, so one arrow is enough while there is something to clear.
  if (duplicateCount) {
    p.key(kPadW + 3, kPadY, kPageKeyW, 40, "BACK", kWhite, false, pressed == 10);
    p.key(kPadW + 5 + kPageKeyW, kPadY, kPageKeyW, 40, "NEXT", duplicatePages() > 1 ? kWhite : kEdge, false,
          pressed == 11);
    return;
  }
  if (clearable()) {
    p.key(kPadW + 3, kPadY, kPageKeyW, 40, "CLR", kAmber, true, pressed == 10);
  } else {
    p.key(kPadW + 3, kPadY, kPageKeyW, 40, ARROW_LEFT, kWhite, true, pressed == 10);
  }
  p.key(kPadW + 5 + kPageKeyW, kPadY, kPageKeyW, 40, ARROW_RIGHT, kWhite, true, pressed == 11);
}

void fillRows() {
  if (duplicateCount) {
    for (int i = 0; i < kRows; ++i) {
      rows[i] = {};
      snprintf(rows[i].label, sizeof(rows[i].label), "%s", duplicateRows[i].detail);
      snprintf(rows[i].value, sizeof(rows[i].value), "%s", duplicateRows[i].title);
      capitals(rows[i].label);
      capitals(rows[i].value);
      rows[i].color = kCyan;
    }
    return;
  }
  for (int i = 0; i < kRows; ++i) describe(pages[shown].items[i], rows[i]);
}

void updatePage() {  // for example the state of the WiFi
  Row before[kRows];
  memcpy(before, rows, sizeof(rows));
  fillRows();
  if (memcmp(before, rows, sizeof(rows))) lv_obj_invalidate(surface);
}

void pressPageKey(int key) {
  if (duplicateCount && key == 11) {
    showDuplicates((duplicatePage + 1) % duplicatePages());
    fillRows();
    lv_obj_invalidate(surface);
    return;
  }
  if (duplicateCount && (key == 0 || key >= 9)) {  // no choice: center and scratchpad stay
    duplicateCount = 0;
    if (key == 10) {
      fillRows();
      lv_obj_invalidate(surface);
      return;
    }
  }
  if (key == 0) {
    restartAsked = false;
    ui::back();
    return;
  }
  if (key == 9) {
    message = nullptr;  // the entry is still there and can be corrected
    openKeypad(Nothing);
    return;
  } else if (key == 10 && clearable()) {
    // As on the original: first the message, then the entry.
    if (message) message = nullptr;
    else pad[0] = 0;
  } else if (key >= 10) {
    shown = (shown + (key == 10 ? pageCount - 1 : 1)) % pageCount;
    restartAsked = false;
  } else {
    select((key - 1) % kRows, key >= 5);
  }
  fillRows();
  lv_obj_invalidate(surface);
}

// ---- Keypad --------------------------------------------------------------

// Arranged as on the original: digits on the left, letters on the right.
constexpr int kColumns = 8, kKeypadRows = 6, kCellW = 40, kCellH = 34, kKeypadY = 36;
struct PadKey {
  uint8_t column, row, span;
  char text[7];
};
constexpr PadKey kSpecial[] = {{0, 0, 3, "RETURN"}, {0, 1, 3, "CLR"}, {2, 5, 1, "+/-"},
                               {5, 5, 1, "SP"},     {6, 5, 1, "DEL"}, {7, 5, 1, "OK"}};
constexpr char kCells[kKeypadRows][kColumns + 1] = {"   ABCDE", "   FGHIJ", "123KLMNO",
                                                    "456PQRST", "789UVWXY", ".0 Z/   "};

const PadKey* specialAt(int column, int row) {
  for (const auto& k : kSpecial) {
    if (row == k.row && column >= k.column && column < k.column + k.span) return &k;
  }
  return nullptr;
}

int cellAt(int x, int y) {
  if (y < kKeypadY) return -1;
  const int row = std::min((y - kKeypadY) / kCellH, kKeypadRows - 1), column = std::min(x / kCellW, kColumns - 1);
  const PadKey* k = specialAt(column, row);
  return row * kColumns + (k ? k->column : column);
}

lv_area_t cellArea(int cell) {
  const int x = cell % kColumns * kCellW, y = kKeypadY + cell / kColumns * kCellH;
  const PadKey* k = specialAt(cell % kColumns, cell / kColumns);
  return {x, y, x + (k ? k->span : 1) * kCellW, y + kCellH};
}

void drawKeypad(lv_event_t* e) {
  const Painter p{lv_event_get_layer(e)};
  p.box(0, 0, kScreenW, kScreenH, kCase);
  p.box(2, 1, kScreenW - 4, kKeypadY - 3, kGlass, true);
  p.text(11, 17, typed, kWhite, true);
  p.box(11 + int(strlen(typed)) * kBigWidth, 24, kBigWidth, 2, kEdge);
  for (int row = 0; row < kKeypadRows; ++row) {
    const int y = kKeypadY + row * kCellH;
    if (p.hidden(y, y + kCellH)) continue;
    for (int column = 0; column < kColumns; ++column) {
      const PadKey* k = specialAt(column, row);
      if (k && k->column != column) continue;
      const char single[2] = {kCells[row][column], 0};
      const uint32_t color = !k ? kWhite : !strcmp(k->text, "OK") ? kGreen : !strcmp(k->text, "CLR") ? kAmber : kWhite;
      p.key(column * kCellW + 1, y + 1, (k ? k->span : 1) * kCellW - 2, kCellH - 2, k ? k->text : single,
            color, !k, pressed == row * kColumns + column);
    }
  }
}

void leaveKeypad(bool ok) {
  if (ok) {
    snprintf(pad, sizeof(pad), "%s", typed);
    message = nullptr;
    if (typedFor != Nothing && pad[0]) {
      message = enter(typedFor, pad);
      if (!message && !duplicateCount) pad[0] = 0;
    }
  }
  ui::back();
}

void pressPadKey(int cell) {
  const int row = cell / kColumns, column = cell % kColumns;
  const PadKey* k = specialAt(column, row);
  const size_t n = strlen(typed);
  auto add = [n](char c) {
    if (n + 1 < sizeof(typed)) {
      typed[n] = c;
      typed[n + 1] = 0;
    }
  };
  // "CLR" is one unit in the scratchpad.
  const bool clear = !strcmp(typed, kClear);
  if (!k) {
    if (clear) {
      typed[0] = kCells[row][column];
      typed[1] = 0;
    } else {
      add(kCells[row][column]);
    }
  } else if (!strcmp(k->text, "RETURN")) {
    leaveKeypad(false);
    return;
  } else if (!strcmp(k->text, "OK")) {
    leaveKeypad(true);
    return;
  } else if (!strcmp(k->text, "CLR")) {
    strcpy(typed, n ? "" : kClear);
  } else if (!strcmp(k->text, "DEL")) {
    if (clear) typed[0] = 0;
    else if (n) typed[n - 1] = 0;
  } else if (!clear) {
    if (!strcmp(k->text, "SP")) {
      if (n) add(' ');
    } else if (n && (typed[n - 1] == '-' || typed[n - 1] == '+')) {
      typed[n - 1] = typed[n - 1] == '-' ? '+' : '-';
    } else {
      add('-');
    }
  }
  lv_area_t area = {0, 0, kScreenW, kKeypadY};
  lv_obj_invalidate_area(surface, &area);
}

// ---- Both ----------------------------------------------------------------

using KeyAt = int (*)(int, int);
using KeyArea = lv_area_t (*)(int);
using PressKey = void (*)(int);

// Only the key itself is drawn again, so that typing is fast.
template <KeyAt At, KeyArea Area, PressKey Press>
void onTouch(lv_event_t* e) {
  const auto code = lv_event_get_code(e);
  lv_point_t at;
  lv_indev_get_point(lv_indev_active(), &at);
  if (code == LV_EVENT_PRESSED) {
    pressed = At(at.x, at.y);
    if (pressed >= 0) {
      const lv_area_t area = Area(pressed);
      lv_obj_invalidate_area(surface, &area);
    }
    return;
  }
  const int key = pressed;
  if (key < 0) return;
  pressed = -1;
  const lv_area_t area = Area(key);
  lv_obj_invalidate_area(surface, &area);
  // The key counts on which the finger was put down.
  if (code == LV_EVENT_RELEASED) Press(key);
}

template <KeyAt At, KeyArea Area, PressKey Press>
void build(lv_obj_t* screen, lv_event_cb_t draw) {
  pressed = -1;
  surface = lv_obj_create(screen);
  lv_obj_remove_style_all(surface);
  lv_obj_set_size(surface, kScreenW, kScreenH);
  lv_obj_set_scrollable(surface, false);
  lv_obj_add_event_cb(surface, draw, LV_EVENT_DRAW_MAIN, nullptr);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    lv_obj_add_event_cb(surface, onTouch<At, Area, Press>, code, nullptr);
  }
}

void keypad(lv_obj_t* screen) { build<cellAt, cellArea, pressPadKey>(screen, drawKeypad); }

}  // namespace

void begin(WifiManager& wifi, WebInterface& w) {
  net = &wifi;
  web = &w;
}

void page(lv_obj_t* screen) {
  collectPages();
  fillRows();
  build<pageKeyAt, pageKeyArea, pressPageKey>(screen, drawPage);
  ui::addTimer(screen, updatePage, 1000);
}

}  // namespace mcdu
