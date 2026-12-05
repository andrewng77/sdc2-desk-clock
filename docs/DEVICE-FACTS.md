# Device facts

Every hardware and firmware fact the project depends on, how it was established, and how sure we are.

Evidence codes:

| Code | Meaning |
|---|---|
| **DEV** | Observed on the real clock during a supervised session (dates are 2026-12-04 and 2026-12-05) |
| **DUMP** | Read from a full 4 MB flash dump taken from the clock through the read-only backup image (the dump itself is private and never shared; see `SAFETY.md` for the serial recovery that uses it) |
| **REF** | Taken from a reference project's README or source (credited at the end); not verified by us until a DEV or DUMP line says so |
| **HOST** | Measured on a PC (tests, link sizes) |
| **ASSUMED** | Believed, not checked |

Nothing here contains a personal value: the clock's network name, address, MAC and Wi-Fi settings are deliberately not recorded.

## 1. Hardware

| Fact | Value | Evidence |
|---|---|---|
| Product | JUZIPi "SD PRO" smart weather clock, hardware revision shown as **SDC2** (ESP32-C2). The older ESP8266 clock shows `SDP ...` | DEV: stock `GET /version` answers `SDC2 V1.2.0` |
| Chip | ESP32-C2 (esptool "Chip ID 12"), RISC-V, no RTC memory | DUMP: the stock app image header has chip id 12 and magic 0xE9 (`tools/backup.py --check` verifies this); our images carry the same header (`esptool.py image_info` in the gate) |
| Crystal | 26 MHz (IDF's default for the C2 is 40 MHz, so `CONFIG_XTAL_FREQ_26=y` is set explicitly) | REF first (RaptHooker and another C2 project). Then DEV indirectly: images built with 26 MHz boot, join Wi-Fi and show correct SNTP time. There is no direct measurement |
| Flash | 4 MB, DIO, 60 MHz header | DUMP: a 4 MB dump read back completely and validated. The header fields match a known-booting stock image from the yanirta repo (REF) |
| USB | Power only: no USB-serial chip, no console | DEV (no serial); upstream HARDWARE.md says the same for the ESP8266 sibling |
| Display | 1.54" 240x240 IPS, ST7789, SPI **mode 3**, 40 MHz, **no CS line** (tied low), colour inversion on, RGB order, no mirror/swap/gap | REF for the pins (RaptHooker marked them "untested on a real one"), then **DEV on 2026-12-04**: the stage 1 test pattern showed correct bar order, border, top-left square and grey ramp |
| Pins | SCLK 1, MOSI 2, DC 0, RST 3, backlight GPIO 5 (active **low**, LEDC PWM) | as above (`port/main/tft_idf.cpp:17-21`) |
| Wi-Fi | 2.4 GHz only; WPA2 works. WPA3-only does not (SAE disabled in our sdkconfig to save size) | DEV for WPA2; the WPA3 limit is from `sdkconfig.defaults` (`CONFIG_ESP_WIFI_ENABLE_WPA3_SAE=n`), not tested on a WPA3 network |

## 2. Flash layout

Stock's custom table, `port/partitions.csv` (identical in `stage0/`, `stage1/`, `backup-fw/`):

```
nvs      data nvs     0x9000   0x5000
otadata  data ota     0xe000   0x2000
app0     app  ota_0   0x10000  0xc0000   <- stock firmware (never written by us)
app1     app  ota_1   0xd0000  0xc0000   <- our image
spiffs   data spiffs  0x190000 0x270000  <- stock's LittleFS (photos); read-only for us
```

Evidence: first REF (RaptHooker's `partitions-sdc2.csv`), then DUMP (the partition table at 0x8000 in the dump has these entries and the
MD5 entry; `tools/backup.py` checks it) and DEV (stock's `/photo/list` reports a total matching the 0x270000 partition).

Our image is written into `app1` through stock's own updater. The boot partition is chosen by otadata.

## 3. The stock firmware

| Fact | Value | Evidence |
|---|---|---|
| Version page | `GET /version` returns plain `SDC2 V1.2.0` | DEV |
| Update page | `POST /update_ota`, multipart field `update`, **no authentication**. The only filename check is client-side JavaScript: the name must start with `SDC2` or the page alerts "Wrong firmware!" | DEV (our own uploads went through it); REF for the field name. `tools/install.py` also enforces the name |
| Stack | Arduino-on-ESP-IDF (the hostname format and the 404 body show it) | DEV |
| IDF version | App **and bootloader** are ESP-IDF **5.3.2** (`5.3.2.250120`). Our image is built with 5.5.1 and boots fine under it | DUMP: the app description and bootloader description in the dump |
| otadata | Stock's updater writes both otadata entries as **UNDEFINED** (sequence numbers 5 and 6 when we looked). So no image is ever `PENDING_VERIFY` and **the bootloader never rolls back on this clock**. Our own code is the only net | **DEV + DUMP, 2026-12-04 22:14-22:17 ("gate 6")**. This overrode the REF and the Arduino defaults, and every reviewer's assumption (see `LESSONS.md`) |
| App slot used by the updater | It writes the slot it is **not** running from. Stock runs from `app0`, so the first upload lands in `app1` and stock survives. We never write `app0` and always return to stock before updating | DEV |
| Size cap of the updater | About 0xBE000 = **778,240** bytes (REF). Accepted on the device: 716,816 bytes (v0.1) and 765,728 bytes (v0.5). Never tested at the limit, nor above it. Our own gate uses 778,240 as the cap (`CLAUDE.md`) | REF + DEV (partial) |
| Stock NVS | Namespace **`nvs.net80211`** holds the station config: `sta.ssid` is a **36-byte blob** (little-endian u32 length + 32 bytes, zero padded) and `sta.pswd` a **65-byte blob** (64 bytes + NUL). `main.c` opens it `NVS_READONLY`, validates exact sizes and printable bytes (UTF-8 allowed), and keeps the values in RAM | DEV: read through the backup image and compared by a boolean check against the owner's known network (no values recorded here). `load_stock_wifi` is `port/main/main.c:317` |
| Other stock namespaces | Not catalogued. Rule: we touch only our own namespace `deskclock`. ESP-IDF's NVS garbage collection may relocate stock entries when we write; this is normal NVS behaviour and stock's data was intact after our NVS use and after a revert | DEV |
| Stock LittleFS | The `spiffs` partition holds LittleFS (magic present, 4 files when first looked at). Layout: `/photo/*.jpg|gif`, `/photo_config.json` (`{"name": true|false}`), plus icon JPEGs under `/ico`, `/ico2`, `/weather` that we do not use. The stock firmware keeps about 4 photos. LittleFS v2.0, 4096-byte blocks | DUMP; HOST: the image mounts read-only with our vendored littlefs; DEV: the slideshow played the photos on the device (this is what confirmed the geometry we had assumed) |
| Stock web `/config` | Serves the Wi-Fi password and the OpenWeather key unauthenticated on the LAN (so our backup/flash readers did not make anything worse, accepted in the stage 0 review) | DEV |
| Unplug hatch | Our own, not stock's. Stock has none | n/a |

## 4. Our image under that stock

| Fact | Value | Evidence |
|---|---|---|
| Startup path | `port/sdkconfig.defaults` (byte-identical to stage 1's): 26 MHz, DIO 60 MHz, 4 MB, custom partitions, no bootloader app-rollback, size optimisation, no NVS Wi-Fi storage, no PHY calibration storage, task WDT 15 s with panic, no console, silent panic reboot | stage 0 and stage 1 booted on the device; every later image keeps the file identical |
| Newlib printf | "nano" format: **no `%lld`, `%llu`, `%f`**. A 64-bit argument shifts all later ones | DEV: the first install crashed in `/status` because of `%lld`; fixed in `40ac20a` |
| Crash counter | A plain `.noinit` DRAM record survives panic/WDT/software resets and is lost on power loss. `RTC_NOINIT_ATTR` is a no-op on the C2 | DEV: counter survived resets and switched back to stock (see `SAFETY.md`) |
| `/safety/revert` round trip | About 7 s from the request to stock running again | DEV |
| 10-minute trial | Stage 1 booted 22:28:44 and went back to stock at 22:38:51 by itself, stock data intact | DEV, 2026-12-04 |
| Hatch | Power-on detection proven (`reset_reason` poweron, `pwr_boots` 1); the full 3x10 s sequence started stock on 2026-12-05 13:57 | DEV |
| Heap and stack | See `ARCHITECTURE.md` section 6: 93.5 KB free (stage 1), 75 KB / min 69.8 KB (v0.1 kept), min 44 KB during a GIF (v0.5); fw task stack min free 5.7-5.8 KB | **DEV only: these cannot be re-verified from the repo** |
| Wi-Fi from stock | v0.5 joined the network using stock's NVS credentials (`wifi_err` 0) | DEV, 2026-12-05 |
| Stock C2 ROM | No JPEG decoder in the C2 ROM (the C3 has one), so tjpgd runs from flash | REF; cost measured HOST/link: tjpgd +5.7 KB |
| Arduino for C2 | Arduino IDE/arduino-cli cannot build the C2 (hidden board, no prebuilt libs; `TFT_eSPI` does not support it), so the port is pure ESP-IDF | REF plus a check of the real sources during planning |

## 5. Assumed versus measured

| Item | Status |
|---|---|
| Crystal 26 MHz | Indirectly confirmed (a wrong crystal would not give working Wi-Fi/SNTP/SPI timing), not measured directly |
| Pin map | Confirmed on the device |
| Partition table | Confirmed by the dump |
| otadata UNDEFINED | Measured |
| Stock IDF 5.3.2 | Read from the dump |
| Stock updater cap 0xBE000 | Reference value; accepted up to 765,728, boundary untested |
| LittleFS geometry | Assumed, then indirectly confirmed by the slideshow working |
| Unlisted `image.jpg` in the photo config | Open question: we play it, stock's own handling is not known |
| WPA3-only networks | Not supported by configuration; untested |
| Heap and stack numbers | Measured on the device; not reproducible in CI |
| HTTPS cost (40-60 KB flash, ~30 KB RAM) | Estimate; the HTTP-client numbers (+129.7 KB for `esp_http_client`, +14.9 KB for ours) are measured |
| Behaviour of a crash or hang before `app_main` | Never exercised. Treated as a brick (`SAFETY.md`) |
| Behaviour of a kept build whose Wi-Fi never starts | Not automatic: see `ROADMAP.md` |

## 6. Credits for facts

Facts about this clock (pin map, flash layout, the updater's behaviour) were learned from two public projects. **No code or text was copied
from either.** They are references only:

- [yanirta/sdc2-stock-clock](https://github.com/yanirta/sdc2-stock-clock): README facts on the stock firmware and a known-booting image header.
- [roguecode/RaptHooker](https://github.com/roguecode/RaptHooker) (GPL): README and `firmware/screen/` notes: the `SDC2` partition table,
  the ST7789 pins, the 26 MHz crystal and the updater's size cap. Read for facts only, never built or copied.

The 26 MHz figure was also checked against one more C2 project ("sc-sensors" by ryucheol).
