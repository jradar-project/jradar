# Data and their licenses

The program is under the GPL. The files on the SD card are **not**: each one keeps the license of its source, which is why there is one file for each source.

| File | Content | Source | License |
|---|---|---|---|
| `airports.bin` | airports, runways | [OurAirports](https://ourairports.com/data/) | public domain |
| `cities.bin` | cities | [GeoNames](https://www.geonames.org) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `map.bin` | coasts, lakes, rivers, borders | [Natural Earth](https://www.naturalearthdata.com) | public domain |
| `layout.bin` | taxiways, terminals, buildings, gates | © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright) | [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/) |
| `routes.bin` | departure and arrival by callsign | [Virtual Radar Server, standing-data](https://github.com/vradarserver/standing-data) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |

* All files were converted: selected, simplified and packed. The programs for that are in `firmware/tools/card`, the formats in [docs/CARD_FORMAT.md](docs/CARD_FORMAT.md).
* `layout.bin` is a database derived from OpenStreetMap. It is available under the ODbL: whoever passes on a changed version has to do so under the same license.
* `cities.bin`: names were converted to ASCII, places with less than 5,000 inhabitants are missing, except seats of administrative divisions.

The **codes of airlines** in the program (LH is DLH) come from [Virtual Radar Server, standing-data](https://github.com/vradarserver/standing-data), CC0 1.0.

**Flight data** come live from [adsb.fi](https://adsb.fi) while the device runs, free for personal, non-commercial use. None of them are stored here.
