# How updates work

## A version

A version is a fixed set: one program and exactly the card files it was tested with. `release.json` describes it. The first line is a signature
(ECDSA P-256 with SHA-256, r and s in base64), then follows the signed JSON:

| Field | Meaning |
|---|---|
| `format` | 1; a device that knows only older formats refuses newer ones |
| `board` | `JC2432W328C`, others refuse it |
| `version`, `name`, `date` | a number that counts up by one, "1.3.0", the day |
| `program` | path, size, SHA-256 |
| `files` | the card files: name, path, size, SHA-256. An unchanged file refers to the older release, such as `v12/routes.bin` |
| `changes` | what is new, for all versions between the own one and this |

`updates/stable.json` in this repository is the newest list for everybody, `updates/test.json` the one for devices with *Test versions* switched on. The files are in
the [releases](https://github.com/jradar-project/jradar/releases), the tag is the number: `v12`.

## On the device

1. **Check** once a day, or on request: load the list, check signature, board and number.
2. **Load** only the files that are not on the SD card (without a card there are no updates), in pieces between the requests for the radar. After a broken connection or a restart it goes on where it stopped.
   A file counts only when it was read again from the card and its checksum is right.
3. **Install** the program into the half of the flash memory that is not in use, then restart.
4. **Confirm:** when the new version has run for 30 seconds and received flight data, it stays. If it crashes or is switched off before that, the next start brings
   the old one back, together with its card files.

Files get the beginning of their checksum as a name, so the files of an old and a new version can be on the card together. Files with other names are never touched.

## Making a version (maintainers)

1. Texts for the user in `firmware/CHANGES.md`, number and name in `firmware/src/version.hpp`
2. `pio run -d firmware -e release`
3. `python3 firmware/tools/release.py make NUMBER test`, later without `test`
4. Pack the licenses, they belong to every finished firmware:
   `zip -r firmware/release/vNUMBER/licenses.zip LICENSE LICENSE_EXCEPTION.md THIRD_PARTY.md DATA_LICENSES.md LICENSES`
5. Upload the files of `firmware/release/vNUMBER` as release `vNUMBER`, a test version with the mark *pre-release* (otherwise "newest release" leads to it): program, card files, list, licenses, and `jradar-complete.bin` for new boards
6. Copy `stable.json` and `test.json` into `updates/`. From then on the devices offer the version
7. Not for a test version: copy `jradar-complete.bin` and `manifest.json` into `install/`

The private key is not in this repository. For firmware with updates of your own, make a key pair with `release.py key` and change the addresses in
`firmware/src/update/updater.cpp`.

## Tests

`firmware/test/update_server.py` plays the server for a board with the debug build, `firmware/test/update_builds.sh` builds a version that works and one that crashes.
Tested on the device: changed list, wrong signature, wrong byte in a file, cut connection, restart while loading and while installing, a version that crashes.
