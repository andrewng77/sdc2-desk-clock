# Notices for the binary release

This file goes with the two firmware files on the Releases page:

- `SDC2_deskclock_vX.Y.bin`: the clock firmware (ESP-IDF v5.5.1 application image for the ESP32-C2).
- `SDC2_deskclock_backup_vX.bin`: the one-shot backup image (`backup-fw/`).

Neither file contains a bootloader or a partition table: the clock keeps its stock ones. Code in the chip's mask ROM is not
distributed by us.

The licences below require their copyright notice and licence text to travel with binary copies. The full texts are in this
repository and in the `licenses` archive attached to each release (see `docs/RELEASE.md`):
`LICENSE`, `NOTICE-BINARY.md` (this file) and the folder `port/third_party/licenses/`, plus the licence files kept next to the vendored
code (`port/third_party/*/LICENSE*`, `sim/third_party/ArduinoJson/LICENSE.txt`).

The list was taken from the linker map of a release build (`idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build`, `port/build/deskclock.map`,
and `backup-fw/build/deskclock_backup.map`): every archive that contributes code is covered. Check it again when the build changes.

## In both images

| Component | Copyright | Licence | Full text |
|---|---|---|---|
| This project (the ESP32-C2 port, safety code, holiday scenes, slideshow; the backup image `backup-fw/`) | Copyright (c) 2026 the DeskClock SDC2 contributors | MIT | `LICENSE` (first notice) |
| ESP-IDF v5.5.1 (system, drivers, Wi-Fi/netif glue, HTTP server, NVS, esp_lcd, heap, newlib glue, pthread, app_update, efuse, ...) | Espressif Systems (Shanghai) Co. Ltd. | Apache-2.0 | `port/third_party/licenses/Apache-2.0.txt` |
| Espressif Wi-Fi and PHY libraries (binary only: `libcore`, `libnet80211`, `libpp`, `libespnow`, `libphy`) | Espressif Systems (Shanghai) Co. Ltd. | Apache-2.0 (`components/esp_wifi/lib/LICENSE`, `components/esp_phy/lib/LICENSE` in ESP-IDF) | `port/third_party/licenses/Apache-2.0.txt` |
| FreeBSD net80211 (inside `libnet80211`, per ESP-IDF's `docs/en/COPYRIGHT.rst`) | Copyright (c) 2001 Atsushi Onoe; Copyright (c) 2002-2009 Sam Leffler, Errno Consulting | BSD-2-Clause | `port/third_party/licenses/net80211-LICENSE.txt` |
| wpa_supplicant (`libwpa_supplicant`) | Copyright (c) 2002-2022, Jouni Malinen and contributors | BSD-3-Clause (no advertising clause) | `port/third_party/licenses/wpa_supplicant-LICENSE.txt` |
| lwIP (`liblwip`) | Copyright (c) 2001, 2002 Swedish Institute of Computer Science | BSD-3-Clause | `port/third_party/licenses/lwIP-COPYING.txt` |
| FreeRTOS Kernel V10.5.1, ESP-IDF SMP (`libfreertos`) | Copyright (C) 2021 Amazon.com, Inc. or its affiliates | MIT | `port/third_party/licenses/FreeRTOS-Kernel-LICENSE.txt` |
| Mbed TLS (`libmbedcrypto`: crypto for WPA2) | Copyright The Mbed TLS Contributors | Apache-2.0 (Mbed TLS is "Apache-2.0 OR GPL-2.0-or-later"; this release uses it under Apache-2.0) | `port/third_party/licenses/Apache-2.0.txt` |
| http_parser (`libhttp_parser`, used by the ESP-IDF HTTP server) | Based on NGINX, copyright Igor Sysoev; additional changes copyright Joyent, Inc. and other Node contributors | MIT | `port/third_party/licenses/http_parser-LICENSE.txt` |
| TLSF allocator (inline helpers in ESP-IDF's `esp_rom_tlsf.c`; the allocator itself is in ROM) | Copyright (c) 2006-2016, Matthew Conte | BSD-3-Clause | `port/third_party/licenses/TLSF-LICENSE.txt` |
| Newlib C and maths library, nano variant (`libc_nano`, `libm_nano`) | Various, as listed | BSD-style licences, as listed | `port/third_party/licenses/newlib-COPYING.NEWLIB.txt` |
| GCC runtime (`libgcc`, `libstdc++`) | Free Software Foundation, Inc. | GPL-3.0 with the GCC Runtime Library Exception: no notice is required for a compiled program; listed for completeness | - |

## Only in the clock firmware (`SDC2_deskclock_vX.Y.bin`)

| Component | Copyright | Licence | Full text |
|---|---|---|---|
| claude-code-desk-clock (the upstream clock firmware, compiled in with our patches) | Copyright (c) 2026 BolgarMaxym97 | MIT | `LICENSE` (second notice) |
| ArduinoJson 7.4.3 | Copyright (c) 2014-2026, Benoit Blanchon | MIT | `sim/third_party/ArduinoJson/LICENSE.txt` |
| Drawing maths adapted from TFT_eSPI 2.5.43 (`sim/shim/tft_core.cpp`) | Copyright (c) 2023 Bodmer; Adafruit_GFX parts Copyright (c) 2012 Adafruit Industries | FreeBSD (BSD-2-Clause) and BSD | `port/third_party/licenses/TFT_eSPI-license.txt` |
| littlefs 2.11 (read-only build) | Copyright (c) 2022, The littlefs authors; Copyright (c) 2017, Arm Limited | BSD-3-Clause | `port/third_party/littlefs/LICENSE.md` |
| AnimatedGIF @ bbe834c (modified: three guard lines, see `port/third_party/AnimatedGIF/README.txt`) | Copyright 2020 BitBank Software, Inc. | Apache-2.0 | `port/third_party/AnimatedGIF/LICENSE` |
| TJpgDec R0.03 (from esp_jpeg 1.3.2) | Copyright (C) 2021, ChaN | ChaN's licence (in the header of `port/third_party/tjpgd/tjpgd.c`; quoted below) | below |
| Inter (bitmap subset in `port/main/fonts_en.h`) | Copyright (c) 2016 The Inter Project Authors (https://github.com/rsms/inter) | SIL Open Font License 1.1 | `port/third_party/licenses/OFL-1.1-Inter.txt` |
| JetBrains Mono (bitmap subset in `port/main/fonts_en.h`) | Copyright 2020 The JetBrains Mono Project Authors (https://github.com/JetBrains/JetBrainsMono) | SIL Open Font License 1.1 | `port/third_party/licenses/OFL-1.1-JetBrainsMono.txt` |
| Singapore public-holiday dates (built-in table) | Ministry of Manpower, via data.gov.sg | Singapore Open Data Licence 1.0 | attribution below |

TJpgDec licence, as in its source:

> The TJpgDec is a generic JPEG decompressor module for tiny embedded systems. This is a free software that opened for education,
> research and commercial developments under license policy of following terms.
> Copyright (C) 2021, ChaN, all right reserved.
> \* The TJpgDec module is a free software and there is NO WARRANTY.
> \* No restriction on use. You can use, modify and redistribute it for personal, non-profit or commercial products UNDER YOUR RESPONSIBILITY.
> \* Redistributions of source code must retain the above copyright notice.

The fonts in the firmware are 4-bit bitmap renderings of subsets of Inter and JetBrains Mono (a Modified Version under the OFL). They
are distributed under the SIL Open Font License 1.1 only. Neither font declares a Reserved Font Name, and the image contains no font
name.

Singapore holiday data: Contains information from Singapore Public Holidays (consolidated) accessed on 5 December 2026 from
data.gov.sg (https://data.gov.sg/collections/691/view) which is made available under the terms of the Singapore Open Data Licence
version 1.0 (https://data.gov.sg/open-data-licence). This project is not endorsed by, and has no official status with, the Ministry
of Manpower or any Singapore Government agency.

Not in either image: QRCode (`sim/third_party/QRCode`, replaced by a stub), the TFT_eSPI library itself, the ESP8266 Arduino core,
and esp_jpeg's own code (only its copy of TJpgDec is used).

## Trademarks

Unofficial. Not affiliated with, endorsed by or supported by Anthropic, JUZIPi or the upstream author. "Claude" and "Claude Code" are
trademarks of Anthropic, PBC. "JUZIPi" and "SD PRO" belong to their owners and are used only to say which clock this fits.

## No warranty

Every component above, and this firmware as a whole, is provided "AS IS", without warranty of any kind. See each licence for the
full disclaimer.
