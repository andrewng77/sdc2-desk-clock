# Changelog

Firmware versions are `FW_VERSION` in `port/main/CMakeLists.txt` and `VER` in `port/main/main.c`. The app descriptor stays "0.1" on purpose (sdkconfig must equal stage 1's).

## 0.7
- Backup image 0.2 (`SDC2_deskclock_backup_v0.2.bin`): fixes it never joining Wi-Fi (the saved SSID was wiped before the asynchronous STA_START
  event; now a `s_have_wifi` flag is tested); header comment no longer claims a bootloader rollback. `tools/backup.py` creates and checks `--out` before
  downloading, writes atomically, and on a failed validation no longer reverts by itself (exit 2). `tools/install.py` caps the size at
  778,240 B, requires HTTP 200 + "OK" for the upload, reads the app descriptor, and only says "Done" when the restarted clock identifies itself
  (else "uncertain", exit 3). Docs: unpaired-clock-on-new-Wi-Fi recovery path, weather card text, rollback wording.
- Licence compliance for the public release: `NOTICE-BINARY.md` (everything linked into both images, from the linker maps), full licence

- 12-hour clock mode, **the default**, switchable to 24 h (patch 0011; the version number is set when this is merged): every face shows
  hours 1-12 without a leading zero and a small AM/PM in its own style (classic and minimal: 48 px digits and a small marker at the
  baseline; pixel, segment, flip: a small "PM" beside the digits and a blank tens digit; terminal: `$ date +%I:%M` and "2:05 PM"; binary: a
  PM dot and "2:05"; night screen: AM/PM under the time). The top-bar time ("2:05p", without the letter next to an alert or meeting pill), the limit screen's "resets at 5:28pm", a meeting's
  "At 2:00pm" and the forecast hint ("78% · rain 5pm") follow the mode; durations do not. `GET /api/clock` -> `{"h12":true}`,
  `POST /api/clock {"h12":bool}` (token, Host guard) redraws at once. Stored as one u8 `h12` in our own NVS namespace `deskclock`, read after
  NVS init (12 h when absent or NVS unavailable), written only when it changes. About +2.1 KB flash. Tests: `port/test/test_clock12`;
  simulator shots: `sim/h12_shots.sh`.
- Licence compliance for the public release (docs only): `NOTICE-BINARY.md` (everything linked into both images, from the linker maps), full licence
  texts in `port/third_party/licenses/`, `docs/COMPLIANCE.md` checklist, `holidays/README.md` (Singapore Open Data Licence attribution),
  `LICENSE` carve-out for third-party parts, Apache 4(b) notice in `gif.inl`, TFT_eSPI licence for `tft_core.cpp`, README warranty/brick
  disclaimer and trademark lines, release step that attaches the licences zip.
- Festive decorations on top of the idle season scenery (patch 0010, `port/sg/festive.{h,cpp}`): Chinese New Year red lanterns + mandarin oranges
  (7 days before day 1 .. Chap Goh Mei, day 1 + 14), Hari Raya Puasa pelita + a hanging ketupat (-7 .. +14 days), National Day red-and-white
  bunting (all of August, any year), Deepavali diyas + twinkling lights (-7 .. +3 days). Windows come from the generated SG table (years in
  it only; an unknown year has none, National Day always); overlapping windows draw the nearest festival only. They animate (flame flicker,
  1 px sway) only while the season does. Christmas / New Year: upstream's hat season, unchanged. `port/test/test_festive`.
- National Day scene (9 Aug): the flag is redrawn to the official geometry (2:3, red over white, crescent and five stars inside the canton).
  The August overlay is bunting, deliberately not a flag (a pixel flag cannot keep the legal proportions).
- Simulator: `SIM_DATE=YYYY-MM-DD[THH:MM]` forces the clock's date (sim only); `sim/festive_shots.sh` -> `sim/shots/festive-*.png`.


## 0.6
- Humidity on the current-weather card (patch 0009): `main.humidity` of the answer upstream already fetches (0..100, otherwise unknown).
  Line 2 reads "feels +34° · 78%" (with the wind it would be 149 px wide, the card's text 142 px, so the wind makes room), and with a
  rain/snow/storm hint "78% · rain 17h" ("feels" makes room). Without a humidity in the answer both lines are upstream's. 5-day cards unchanged.

## 0.5
- Idle photo/GIF slideshow from the stock firmware's photo partition (read-only LittleFS, vendored littlefs/tjpgd/AnimatedGIF). After 10 quiet
  minutes on the clock face; ends at once on any event. `GET/POST /api/slideshow` (token, Host guard). On/off and idle delay are RAM only.
- Host guard (`Host`/`Origin`) now applies to GET too: a rebound DNS name can not read `/status` or `/safety/status`.
- Web layer: a request that was answered but whose handler was still running no longer frees the slot early (it stays abandoned until the
  handler returns). Token compare in constant time. `/safety/revert` reverts synchronously if its task cannot be created.
  Wi-Fi bring-up errors are checked and shown as `wifi_err` in `/safety/status`.
- HTTP client: bodies with a NUL are not cut; `host:80x` is rejected; the 5-day forecast stream may take 8 s (others 4 s).
- `scripts/lint.sh` (clang-tidy, cppcheck, gcc warnings, project gates), `LINT-REPORT.md`. Docs: a kept, never-paired clock can be reverted only by the unplug hatch: pair right after install.
- The backup image's source moved to `backup-fw/`; `backup/` (the owner's own full-flash dump) is git-ignored as a whole.

## 0.4 (hardening)
- The device token is always required for `POST /safety/revert`. Release images have no flash reader (`/safety/flash` is developer-only).
- Every request goes through one check: while the rescue AP is up it reaches only `GET /safety/status` and `POST /safety/revert`; state-changing requests need the clock's own `Host`.
- Release build refuses to configure if `secrets.h` exists.
- New: `backup-fw/` (one-shot backup image), `tools/backup.py`, `tools/install.py`, release docs.

## 0.3
- Singapore public-holiday scenes: Chinese New Year, Hari Raya Puasa, Hari Raya Haji, Vesak Day, National Day, Deepavali, Labour Day. Dates come from `holidays/sg/*.csv`.

## 0.2
- Weather plus a 5-day forecast on the info line (plain HTTP to OpenWeather, geocode without float printf).
- Wi-Fi is read, read-only, from the stock firmware's saved config. No credentials in the image.
- Safety core in pure C with native tests (843 checks, 100 % branch coverage, 138 of 138 mutants killed). Unplug hatch: 3 power-ups, each cut within 10 s.

## 0.1
- Port of upstream's firmware to the ESP32-C2 clock: ST7789 driver, English-only fonts, HTTP server, patches applied to a copy at build time. Stock firmware stays in app0.
- Safety net: crash counter, 10-minute trial per image, `POST /safety/revert`, rescue AP `DeskClock-Rescue`.

## Stages before the port (history)
- Stage 0: probe firmware (no flash writes except otadata), proved the OTA path and the revert.
- Stage 1: stage 0 plus an ST7789 test pattern; its sdkconfig is the proven startup path that every later image must keep.
