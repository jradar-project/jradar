# Software and fonts of others

The finished firmware contains the following parts. All license texts are in the folder [LICENSES](LICENSES), which belongs to every release.

| Part | License | Text |
|---|---|---|
| [LVGL](https://lvgl.io), user interface | MIT | [LVGL.txt](LICENSES/LVGL.txt) |
| [QR code generator](https://www.nayuki.io/page/qr-code-generator-library) of Project Nayuki, in LVGL | MIT | [QR-Code-generator.txt](LICENSES/QR-Code-generator.txt) |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX), display | BSD 2-Clause, parts BSD 3-Clause, MIT and Apache 2.0 | [LovyanGFX.txt](LICENSES/LovyanGFX.txt) |
| [ArduinoJson](https://arduinojson.org) | MIT | [ArduinoJson.txt](LICENSES/ArduinoJson.txt) |
| [Arduino core for the ESP32](https://github.com/espressif/arduino-esp32) | LGPL 2.1 or later | [LGPL-2.1.txt](LICENSES/LGPL-2.1.txt) |
| [ESP-IDF](https://github.com/espressif/esp-idf) 6.1.1 | Apache 2.0 | [Apache-2.0.txt](LICENSES/Apache-2.0.txt), [list of its parts](LICENSES/ESP-IDF-COPYRIGHT.rst) |
| WiFi, radio and coexistence libraries of Espressif, in ESP-IDF | Apache 2.0, but only in binary form, without source code: see [LICENSE_EXCEPTION.md](LICENSE_EXCEPTION.md) | [Apache-2.0.txt](LICENSES/Apache-2.0.txt) |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls), in ESP-IDF | Apache 2.0 or GPL 2.0 or later | [Apache-2.0.txt](LICENSES/Apache-2.0.txt) |
| [FreeRTOS](https://www.freertos.org), in ESP-IDF | MIT | [FreeRTOS.txt](LICENSES/FreeRTOS.txt) |
| [lwIP](https://savannah.nongnu.org/projects/lwip/), in ESP-IDF | BSD 3-Clause, its PPP part similar licenses of several universities and companies | [lwIP.txt](LICENSES/lwIP.txt) |
| [wpa_supplicant](https://w1.fi/wpa_supplicant/), in ESP-IDF | BSD 3-Clause | [wpa_supplicant.txt](LICENSES/wpa_supplicant.txt) |
| [FatFs](http://elm-chan.org/fsw/ff/), in ESP-IDF | license of FatFs, like BSD 1-Clause | [FatFs.txt](LICENSES/FatFs.txt) |
| [TLSF](https://github.com/mattconte/tlsf), memory management, in ESP-IDF | BSD 3-Clause | [TLSF.txt](LICENSES/TLSF.txt) |
| UBSan runtime of Linaro and HelenOS, in ESP-IDF | BSD 2-Clause | [UBSan-runtime.txt](LICENSES/UBSan-runtime.txt) |
| net80211 of [FreeBSD](https://www.freebsd.org), parts of it in the WiFi library of Espressif | BSD 2-Clause | [FreeBSD-net80211.txt](LICENSES/FreeBSD-net80211.txt) |
| [fastpbkdf2](https://github.com/ctz/fastpbkdf2), in ESP-IDF | CC0 1.0, public domain | |
| List of root certificates of [Mozilla](https://curl.se/docs/caextract.html), in ESP-IDF, made from [certdata.txt](https://raw.githubusercontent.com/mozilla-firefox/firefox/refs/heads/release/security/nss/lib/ckfw/builtins/certdata.txt) | MPL 2.0 | [MPL-2.0.txt](LICENSES/MPL-2.0.txt) |
| http_parser, in ESP-IDF | MIT | [http_parser.txt](LICENSES/http_parser.txt) |
| [newlib](https://sourceware.org/newlib/), C library | BSD and similar | [newlib.txt](LICENSES/newlib.txt) |
| Libraries of the compiler [GCC](https://gcc.gnu.org) | GPL 3.0 or later with the GCC Runtime Library Exception | [GCC-exception-3.1.txt](LICENSES/GCC-exception-3.1.txt), [LICENSE](LICENSE) |
| Xtensa HAL of Cadence | MIT | [Xtensa-HAL.txt](LICENSES/Xtensa-HAL.txt) |
| Fonts: Montserrat and Font Awesome Free (in LVGL), Noto Sans Mono (converted for the MCDU pages) | SIL Open Font License 1.1 | [OFL-1.1.txt](LICENSES/OFL-1.1.txt), [FontAwesome.txt](LICENSES/FontAwesome.txt) |

The source code of all parts except the libraries named above is public, and jRadar can be built with changed versions of them: [docs/BUILD.md](docs/BUILD.md).

The installation page uses [ESP Web Tools](https://esphome.github.io/esp-web-tools/) (Apache 2.0), loaded from a public server.

jRadar is not connected with adsb.fi, Airbus, Espressif or any airline. Names are used only to describe things.
