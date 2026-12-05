# Third-party notices

This repository's own code is MIT (`LICENSE`). It also contains, or builds a firmware image from, the parts below. Each keeps its
own licence. **For the release binaries, the complete list with copyright lines is [`NOTICE-BINARY.md`](NOTICE-BINARY.md)**; full licence
texts are in `port/third_party/licenses/` and next to the vendored code. The compliance checklist is [`docs/COMPLIANCE.md`](docs/COMPLIANCE.md).

## Upstream firmware (compiled into the image, patched at build time)

| Component | Use | Licence |
|---|---|---|
| [claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock) (BolgarMaxym97) | The clock firmware (`upstream/`, a separate checkout, never edited here; our changes are `port/patches/*.patch`) and the `claude-clock` host program (not shipped here) | MIT, Copyright (c) 2026 BolgarMaxym97. Its notice is the second one in `LICENSE` and must stay with every copy, source or binary. |

## Vendored in this repository

| Component | Where | In the firmware image? | Licence (file) |
|---|---|---|---|
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) 7.4.3 (Benoit Blanchon) | `sim/third_party/ArduinoJson` | yes | MIT (`LICENSE.txt` there) |
| [littlefs](https://github.com/littlefs-project/littlefs) 2.11 (via joltwallet/esp_littlefs 1.23.4), unmodified | `port/third_party/littlefs` | yes (read-only build) | BSD-3-Clause (`LICENSE.md` there); notice required in binary distributions |
| [AnimatedGIF](https://github.com/bitbank2/AnimatedGIF) @ bbe834c (Larry Bank, BitBank Software) | `port/third_party/AnimatedGIF` | yes | Apache-2.0 (`LICENSE` there). **Modified**: `gif.inl` has three guard lines marked `DeskClock:` and a "MODIFIED FILE" header (Apache-2.0 section 4(b)). Upstream has no NOTICE file. |
| TJpgDec R0.03 (ChaN), as shipped in [esp_jpeg](https://github.com/espressif/idf-extra-components/tree/master/esp_jpeg) 1.3.2, unmodified; `tjpgdcnf.h` is ours | `port/third_party/tjpgd` | yes | ChaN's licence in the header of `tjpgd.c` (keep the notice in source); esp_jpeg's Apache-2.0 text kept as `LICENSE-esp_jpeg-APACHE2` |
| [QRCode](https://github.com/ricmoo/QRCode) (Richard Moore) | `sim/third_party/QRCode` | **no** (the Wi-Fi setup QR code is removed; `sim/shim/qrcode.h` stands in, and nothing compiles `qrcode.c`) | MIT (`LICENSE.txt` there) |

## Adapted, not vendored

| Component | Where | Licence |
|---|---|---|
| [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) 2.5.43 (Bodmer), with parts from Adafruit_GFX | `sim/shim/tft_core.cpp` adapts its drawing maths and `.vlw` font layout so pixels match; compiled into the image | FreeBSD (Bodmer) and BSD (Adafruit_GFX); full text `port/third_party/licenses/TFT_eSPI-license.txt` |
| [Inter](https://github.com/rsms/inter) (The Inter Project Authors) and [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) (The JetBrains Mono Project Authors), via upstream's `fonts.h` | English subset, 4-bit bitmap glyphs in `port/main/fonts_en.h`, made by `port/tools/mkfonts_en.py`; compiled into the image | SIL Open Font License 1.1 (`port/third_party/licenses/OFL-1.1-*.txt`). The bitmap data is a Modified Version and stays under the OFL only, not MIT. Neither font declares a Reserved Font Name (checked in both projects' licence history), and the data carries no font name. |

## Linked from the SDK (release binaries only)

[ESP-IDF](https://github.com/espressif/esp-idf) v5.5.1 (Apache-2.0) and what it links into the image: Espressif's binary Wi-Fi/PHY
libraries (Apache-2.0), FreeBSD net80211 inside them (BSD-2-Clause), wpa_supplicant (BSD-3-Clause), lwIP (BSD-3-Clause), FreeRTOS
(MIT), Mbed TLS (used under Apache-2.0), http_parser (MIT), TLSF (BSD-3-Clause), newlib nano (BSD-style), GCC runtime (runtime
exception). Details and copyright lines: `NOTICE-BINARY.md`.

## References, no code copied

The pin map, the flash layout and the stock firmware's update page were learned from these projects. They are credited as
references only. A line-by-line and 10-word-shingle comparison against both repositories (December 2026) found no shared code or text
beyond device facts (the stock partition table, flash mode/size/frequency), common ESP-IDF configuration keys and API calls, and
third-party code both projects use (TJpgDec, TFT_eSPI-style drawing):

- [yanirta/sdc2-stock-clock](https://github.com/yanirta/sdc2-stock-clock) (no licence)
- [roguecode/RaptHooker](https://github.com/roguecode/RaptHooker) (GPL-3.0)

## Data

Singapore public holidays (`holidays/sg/*.csv` and the table built from them): Contains information from Singapore Public Holidays
(consolidated) accessed on 5 December 2026 from data.gov.sg (https://data.gov.sg/collections/691/view) which is made available under
the terms of the Singapore Open Data Licence version 1.0 (https://data.gov.sg/open-data-licence). Not endorsed by the Ministry of
Manpower or any Singapore Government agency. See `holidays/README.md`.

Weather and forecast: fetched at run time from OpenWeather with the user's own key; no OpenWeather data is in this repository.

## Images

Every picture in this repository is a simulator screenshot (`sim/shots/`) of this firmware's own drawing code. The slideshow shots
show test pictures generated by `port/test/slide_fixtures/make.sh` (ImageMagick shapes, no photos). Nothing from upstream's
`docs/media/` (cover image, video) is included. The mascot sprites come from upstream's MIT code (`firmware/lib/model/sprites.cpp`).

## Trademarks

Unofficial fan project. Not affiliated with, endorsed by or supported by Anthropic, JUZIPi or the upstream author. "Claude" and
"Claude Code" are trademarks of Anthropic, PBC. "JUZIPi" and "SD PRO" belong to their owners and are used only to say which clock
this fits. "claude-code-desk-clock" is the upstream author's project name, used only to credit it.
