# Building the firmware

## Requirements

* [PlatformIO](https://platformio.org) (the command line version is enough). It fetches the compiler and the libraries.
* Python 3.11 or newer for the tools and tests
* For the tests on the PC: g++, node, mtools, dosfstools, openssl and mbedTLS (headers and library, `libmbedtls-dev` on Debian)
* Only for making the files of the SD card: numpy. Only for making symbols and fonts again: Pillow

## Build and flash

```
pio run -d firmware -e release -t upload
```

| Environment | Purpose |
|---|---|
| `release` | for use |
| `debug` | adds commands over the serial port: simulated touch, exact screenshots, test failures, see `tools/dev.py` |
| `demo` | airports of two countries in the program memory, for trials without an SD card. Make its files first, see [below](#the-files-on-the-sd-card) |

For a build of your own set `kRelease` in `src/version.hpp` to 0. Then it does not look for official versions by itself, which would replace your changes.
It does not fill the SD card either: copy the five `.bin` files of a release to the card yourself.

## Tests

```
pio run -d firmware -e debug
sh firmware/tools/test.sh
```

The first command also fetches the libraries that the tests use. Tests that need the files of the SD card are skipped without them.
Parser, geometry, entries, file formats, the web page and the signature of updates are tested on the PC, with the same code that runs on the device.

## The files on the SD card

The finished files are part of each release, so nobody has to do this. To make them yourself, load the raw data into `firmware/card_raw`, without unpacking them:

| File in `firmware/card_raw` | From |
|---|---|
| `airports.csv`, `runways.csv` | https://davidmegginson.github.io/ourairports-data/airports.csv and `runways.csv` there |
| `cities5000.zip` | https://download.geonames.org/export/dump/cities5000.zip |
| `vrs.tar.gz` | https://github.com/vradarserver/standing-data/archive/refs/heads/main.tar.gz, renamed |
| `ne_10m_land.zip`, `ne_10m_lakes.zip`, `ne_10m_lakes_europe.zip`, `ne_10m_rivers_lake_centerlines.zip`, `ne_10m_rivers_europe.zip` | https://naciscdn.org/naturalearth/10m/physical/ and the name of the file |
| `ne_10m_admin_0_boundary_lines_land.zip` | https://naciscdn.org/naturalearth/10m/cultural/ne_10m_admin_0_boundary_lines_land.zip |

Then, in this order:

```
cd firmware/tools/card
python3 tables.py
python3 map.py
python3 layout_extract.py europe/germany europe/great-britain
python3 layout.py
```

* The results are in `firmware/card_files`: `airports.bin`, `cities.bin`, `routes.bin`, `map.bin`, `layout.bin`. Copy them to the main folder of the card.
* `layout_extract.py` loads the regions itself from [Geofabrik](https://download.geofabrik.de), named as in the addresses there. Germany alone is more than 4 GB;
  they are deleted afterwards. `layout.py` takes all regions that were loaded. The files of the releases contain the whole world.
* For the environment `demo`: the two regions above, then `python3 tables.py demo` and `python3 layout.py demo`.

The formats are described in [CARD_FORMAT.md](CARD_FORMAT.md), the licenses in [DATA_LICENSES.md](../DATA_LICENSES.md).

## Hardware

| Part | Pins |
|---|---|
| Display ST7789, 240 x 320, SPI | SCLK 14, MOSI 13, MISO 12, CS 15, DC 2, backlight 27 |
| Touch CST820, I2C address 0x15 | SDA 33, SCL 32, RST 25 |
| SD card, SPI | CS 5, CLK 18, MISO 19, MOSI 23 |
| RGB LED, active low, not used | 4, 16, 17 |

ESP32 with two cores, 520 KB of memory without PSRAM, 4 MB flash. Memory is the limit everywhere: about 50 KB are free while the radar runs. The comments in the
code explain what was done about it.

## Structure

| Folder in `firmware/src` | Content |
|---|---|
| `radar` | data from adsb.fi, geometry, map layers, routes |
| `input` | touch, with simulated touch for tests |
| `ui` | screens, themes, MCDU pages |
| `card`, `board` | file formats and the SD card, display, LED |
| `update` | signed updates, see [UPDATES.md](UPDATES.md) |
| `net`, `web` | WiFi, web page with its small API |
