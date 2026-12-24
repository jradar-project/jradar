// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The map behind the aircraft: shores, rivers, borders, cities, runways and airport layouts.
// The lines are read when the view changes and kept as pixels.
#pragma once

#include <lvgl.h>

#include "settings.hpp"

namespace map_layer {

// Stored in this order: add new ones at the end.
enum Layer { Runways, Taxiways, Terminals, Buildings, Gates, Shores, Rivers, Borders, Cities, kLayers };
enum class Mode : uint8_t { Auto, On, Off };  // Auto: depends on the range

struct Name {
  int16_t x, y;
  char text[5];
};
struct City {
  int16_t x, y;
  bool chosen;  // by the user, see settings::NamedPlace
  char text[28];
};

void begin();      // again after the SD card was read
bool available();  // is there any data?

// By its code of 3 or 4 letters.
bool findAirport(const char* code, float& lat, float& lon);

// Airports and cities for a text: code, or beginning of the name or of a word in it.
struct Found {
  float lat, lon;
  uint8_t kind;     // 0: code, 1: whole name, more: a part of the name
  bool airport;
  char title[28];   // "EDDF/FRA", "Hamburg"
  char detail[36];  // "Frankfurt Main Airport", "DE, 1.8 million"
};
bool canFind();
int find(const char* text, Found* out, int max);  // the best first; ASCII, takes up to 0.2 s
// The same in two steps, for long lists: only the numbers, then one of them.
struct Hit {
  uint32_t id;
  uint8_t kind;
  bool airport;
};
constexpr int kMaxHits = 40;
int findHits(const char* text, Hit* out, int max);
bool details(const Hit& h, Found& f);

void iataOf(const char* icao, char (&iata)[4]);  // empty if there is none

// Position of the center on the screen and pixels per nautical mile. Reads only
// if something changed. Returns true if there is something new to draw.
bool update(const settings::Radar& view, int centerX, int centerY, int width, int height,
            float pixelsPerNm);
void draw(lv_layer_t* layer);
// Carries out everything that was drawn with LVGL so far.
void finishDrawing(lv_layer_t* layer);

Mode mode(Layer l);
void setMode(Layer l, Mode m);

const Name* names(int& count);     // of taxiways, only at the smallest range
const City* cities(int& count);  // the chosen one, then the largest in view
constexpr int kMaxCities = 5;
const char* centeredAirport();     // "EDDF/FRA", or empty
const char* airportAt(float lat, float lon);  // the same for another center

struct Statistics {
  int lines, dropped;
  uint32_t readMicros, drawMicros;  // drawing: the whole screen
  uint32_t mapMicros, cityMicros;   // parts of reading
};
bool showsLayout();  // taxiways, buildings ...: OpenStreetMap has to be named beside them
Statistics statistics();

}  // namespace map_layer
