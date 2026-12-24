# Files on the SD card

Made on the PC by firmware/tools/card/tables.py and map.py from the raw data in
firmware/card_raw (sources and licenses: DATA_LICENSES.md). Both folders,
card_raw and card_files, are not in git. The readers are in firmware/src/card, tested
on the PC with firmware/test/test_card.cpp. One file per source, because of the
licenses and for separate updates.

| File | Content | Size | Source, license |
|---|---|---|---|
| airports.bin | 10,879 airports, 11,843 runways | 2.2 MB | OurAirports, public domain; order of results by VRS routes |
| cities.bin | 64,730 cities from 5,000 inhabitants on, and seats of administrative divisions | 5.7 MB | GeoNames, CC BY 4.0 |
| routes.bin | 632,087 callsigns: departure, stops, arrival | 10.3 MB | VRS, CC0 |
| map.bin | coasts, lakes, rivers, borders in 3 levels of detail | 6.7 MB | Natural Earth, public domain |
| layout.bin | taxiways, terminals, buildings, gates of 8,456 airports | 10.2 MB | OpenStreetMap contributors, ODbL 1.0 |

Preparing a card: format it as FAT32, copy these five files into the main
folder (not into a subfolder). An empty card is best: files in many pieces are
slower. The device can also load them itself. layout.bin is described below.

tables.py can also make airlines.bin (names of airlines) and aircraft.bin (type, serial number, year, from
the database of Mictronics, ODC-By). The program does not use them yet, and they are not in the releases.

## Common rules
* Little-endian, records of a fixed size, sorted for binary search.
* Header of 64 bytes: magic (4), version (2), header size (2), date YYYYMMDD (4),
  CRC32 of the rest (4), then up to 12 numbers: offset and count of each section.
* Texts: ASCII with a zero at the end (umlauts written as ae, oe, ue).
* All reading is done in sectors of 512 bytes, one sector is kept in memory.

## Places (airports.bin CYDP kind 1, cities.bin CYDP kind 0)
* Grid of 1 x 1 degree: number of the first place of each cell, west to east,
  south to north. Places are sorted by cell, so one row of cells is one read.
* Place, 32 bytes: position, text, value (population or elevation), ICAO, IATA (or
  country), importance, first runway, number of runways, size.
* Keys, 16 bytes: 10 characters, kind (0 code, 1 name or city, 2 later word,
  3 other name), importance, number of the place. Search: codes, whole names,
  beginnings, later words, each by importance.
* Runway, 28 bytes: both ends, length, width in feet (0: unknown), "estimated" (2,541 have no exact ends:
  drawn from airport position, length and runway number), names of both ends.

## Map (map.bin CYDM)
* Tiles of 1, 2 and 4 degrees with an error of 0.0015, 0.006 and 0.015 degrees,
  for ranges up to 25, 50 and 100 NM.
* Tile: list of lines. Line: kind (coast, lake, river, border) with importance,
  number of points, points as 16 bit within the tile.
* Coasts and lake shores have the water on the LEFT.

## Airport layouts (layout.bin CYDG)
Made by layout_extract.py (download and selection) and layout.py from
OpenStreetMap, ODbL: keep it in its own file and name the source. Worldwide
(December 2026): 8,456 airports, 10.2 MB. `layout.py demo`: Germany and Great Britain,
351 airports, 0.55 MB. Reader: card/layout.hpp.
* Rows by latitude: 181 numbers, first airport of each degree.
* Airport, 24 bytes: ICAO, position (1e-5 degrees), reach to the east and north in
  meters, offset and size of its lines.
* Line: kind (taxiway, terminal, building, apron, gate), number of points, name
  (4 characters), 2 unused bytes, then points as 2 x int16 in 0.25 m from the
  position of the airport. Simplified to 3 m.
* Runways are not in there, they come from airports.bin (with width).

## Routes (routes.bin CYDR)
* Route, 16 bytes, sorted by callsign: callsign (8 characters), then the numbers of up to four airports
  (16 bit each, 0xFFFF: none): departure, stops, arrival.
* Airport, 16 bytes: ICAO code, position (1e-5 degrees), text with name and city.

## Cost of reading (counted on the PC, in sectors)
| What | Sectors |
|---|---|
| map for one view | 5 to 35, at most about 1,000 lines |
| airports within 100 NM | 20 |
| cities within 100 NM | 180 |
| search with 5 letters | about 20; with 2 letters 220, 1 letter 580: ask for 2 letters |
| aircraft or route | about 15 to 20 |
| text anywhere inside city names | 14,600, so only in small steps, as a last resort |
