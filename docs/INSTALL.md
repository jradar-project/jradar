# Installation

Only needed once. Later versions come over WiFi if there is an SD card in the device; without one, install them in the same way as the first.

## Which board?

The board is called **JC2432W328C**. There are many "cheap yellow displays" that look nearly the same, and jRadar runs only on this one:

* **JC2432W328C**: right. Capacitive touch, reacts to a light touch like a phone.
* The same number with **another letter**, such as **JC2432W328R**: wrong. Resistive touch or no touch at all.
* **ESP32-2432S028** ("CYD"): wrong. Other display and touch chips.

The name is usually printed in the description of the shop, not always on the board. If the picture appears but the display does not react
to your finger, it is probably one of the others.

<img src="images/photo_mcdu.jpg" alt="The board from the front" width="420">

## With the browser

1. Open the [installation page](https://jradar-project.github.io/jradar/install/) with **Chrome**, **Edge** or **Firefox** (version 151 or newer) on a PC.
   Chrome on Android may work, too, but we have not tested it: if it does not, use a PC. Safari and iPhones do not work.
2. Connect the board with a USB **data** cable. Some cables can only charge.
3. Click *Install*, choose the port (often "USB Serial" or "CH340") and wait for about a minute.

**No port in the list?** Try another cable first. Windows may need the driver of the USB chip, which is a CH340.
On Linux your user needs access to serial ports, usually membership in the group `dialout` or `uucp`.

## With esptool

1. Get `jradar-complete.bin` from the [newest release](https://github.com/jradar-project/jradar/releases/latest).
2. Install [esptool](https://docs.espressif.com/projects/esptool/) and run

   ```
   esptool --chip esp32 write-flash 0x0 jradar-complete.bin
   ```

This erases the settings of an earlier installation. The firmware that came with the board is replaced; save it before with
`esptool --chip esp32 read-flash 0 0x400000 original.bin` if you want to go back one day.

## First start

Insert an SD card first, if you have one, while the device is switched off. It has to be formatted as FAT32. Cards up to 32 GB usually are,
larger ones have to be formatted. Other files on the card are not touched.

The device then asks for everything it needs. Each step can be skipped and done later:

| Step | Later |
|---|---|
| **WiFi:** choose your network and type the password. Only 2.4 GHz networks appear | gear, *System*, *WiFi* |
| **SD card:** loads the files for map, search and routes (35 MB, about 10 minutes, the radar can be used meanwhile). Updates need a card, too | *System*, *Updates*, *Load them* |
| **Where are you?** A city, an airport code or coordinates | *Map*, *Center* |

*System*, *Factory settings* erases WiFi, password, favorites and all settings, for example before you give the device away.

## Problems

| What you see | What helps |
|---|---|
| Restarts all the time, or a yellow button with a flash | Not enough power. Another cable, another power supply, no weak power bank |
| "No WiFi" for some seconds after the start | Normal: it changes to a stronger access point of your network |
| Picture, but no reaction to touch | Probably not the board with the C |
| "This card cannot be read" at the SD card | The card is probably formatted as exFAT or NTFS: format it as FAT32 |
| No aircraft at all | Range too small, or the altitude limits exclude everything: tap the altitude button, *ALL* |
