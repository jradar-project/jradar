<h1 align="center"><img src="docs/images/logo.svg" alt="jRadar" height="72"></h1>

<p align="center"><b>The open flight radar for your desk.</b><br>
A small touch display that shows who is flying around you, or anywhere else in the world.</p>

<p align="center"><img src="docs/images/photo_radar.jpg" alt="jRadar shows the traffic at Frankfurt airport" width="640"></p>

jRadar turns an inexpensive ESP32 board with a 2.8 inch display into a live air traffic radar. No antenna, no soldering,
no account: it gets its data over WiFi from the community network [adsb.fi](https://adsb.fi).

It is made for people who like airplanes and hate fiddly settings. Everything can be done with a finger on the device itself.

| | |
|---|---|
| ![Radar](docs/images/radar.png) | ![Heathrow at 1 NM](docs/images/airport.png) |
| Traffic with callsign, level, climb or descent and speed | Zoom in until you see gates and taxiways, worldwide |
| ![Details](docs/images/details.png) | ![Altitude scale](docs/images/altitude.png) |
| Tap an aircraft: type, registration, probable route | Drag the scale to choose the altitudes you want to see |
| ![MCDU](docs/images/mcdu.png) | ![Search](docs/images/search.png) |
| For the pilots: settings as pages of an MCDU | Search 65,000 cities and 10,000 airports, or type coordinates |

Plans of the airports in the pictures: map data [© OpenStreetMap contributors](https://www.openstreetmap.org/copyright), [ODbL](https://opendatacommons.org/licenses/odbl/1-0/).

## What it can do

* **Live traffic** with ranges from 0.5 to 250 NM, different symbols for airliners, business jets, helicopters, gliders and vehicles
* **Follow an aircraft** wherever it goes, with ground speed, altitude, climb rate and track always in view
* **Airports** with runways, taxiways, terminals and gates of 8,400 airports, and ground traffic with its speed
* **Map** with coasts, rivers, borders and cities that give way to the traffic
* **Routes**: where a flight probably comes from and where it goes
* **Favorites** for views, flights and single aircraft
* **Emergencies**: an alert for squawk 7500, 7600 and 7700 within a distance of your choice, and a list of all that are active
* **Web page** of the device: change the settings from your phone or PC
* **Updates over WiFi**, signed, with an automatic way back if something goes wrong
* **Three themes**, 16 colors for aircraft and range rings, and Zulu time, of course

## What you need

| | |
|---|---|
| Board | **JC2432W328C**. The **C** at the end matters: it stands for capacitive touch. Similar boards do not work, see [Which board?](docs/INSTALL.md#which-board) |
| microSD card | any size up to 32 GB. Without a card the radar works, but without map, search, routes and updates over WiFi |
| Power | USB with 5 V and at least 1 A, and a decent cable |
| WiFi | 2.4 GHz |

## Get started

1. **Install:** connect the board to a PC and follow [docs/INSTALL.md](docs/INSTALL.md). This takes a few minutes and is only needed once: with an SD card, later updates come over WiFi.
2. **Insert the card** (FAT32) while the device is switched off, then switch it on.
3. **Follow the display:** it asks for your WiFi, loads 35 MB of maps, places and routes to the card and wants to know where you are.

And then: tap anything that looks like a button. The [manual](docs/MANUAL.md) explains the rest.

## Please note

* **Not for navigation.** jRadar is a gadget. Aircraft can be missing, late or in the wrong place.
* The flight data of adsb.fi are free for **personal, non-commercial use**. Please do not sell devices that depend on them.
  If you like the service, consider [feeding data to it](https://adsb.fi).
* Routes come from a public table and can be out of date, that is why the display says "probably".

## Build it yourself

The firmware is made with PlatformIO, see [docs/BUILD.md](docs/BUILD.md).

## License

The program is free software under the [GNU GPL, version 3 or later](LICENSE), with an [exception](LICENSE_EXCEPTION.md) for the closed
WiFi libraries of the ESP32. The data come from other projects with their own licenses: [DATA_LICENSES.md](DATA_LICENSES.md).
Libraries and fonts: [THIRD_PARTY.md](THIRD_PARTY.md).

Thanks to adsb.fi and everybody who feeds data to it, [OpenStreetMap](https://www.openstreetmap.org/copyright) and its contributors, OurAirports, GeoNames, Natural Earth and Virtual Radar Server.

---

<p align="center"><i>This project was made with the friendly support of <a href="https://claude.com/claude-code">Claude Code</a>.</i></p>
