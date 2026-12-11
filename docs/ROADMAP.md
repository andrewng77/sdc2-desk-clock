# Roadmap

Open items, with the context you need to pick one up. None is blocking the current release.

## In progress

**Giftable clock (Dec 2026).** Clocks are going to people the owner cannot visit, who have no pre-shared Wi-Fi password.
Landed so far: `0012` English-only settings page, `0013` no-host clock stays awake, the `IP_EVENT_STA_LOST_IP` handler, the
SNTP rotation, `SC_ROUTE_SETUP` (an AP client may reach `/setup`), the Wi-Fi setup page itself (`GET /setup`, `POST /setup/save`,
authorised by a code on the screen) and the setup screen that shows the AP name, `192.168.4.1` and that code (`0006`). Host-tested
only. The clock also now says **why** a join failed, including the WPA3-only case it cannot serve.
**The network scan was built, measured and dropped**: +5,536 bytes at best against 6,272 of headroom, which leaves less than the
1,500-byte margin kept for safety. It was not made to fit by removing the UTF-8 validation or the SSID de-duplication (those SSIDs
are attacker-controlled text rendered next to a password field), and raising the 778,240 cap was rejected because the remaining
8 KB to the slot boundary protects a stock-updater limit `DEVICE-FACTS.md` records as never tested at or above it. The working
diff is kept out of tree. The rescue AP itself was **exercised on hardware on 2026-12-10** (step 12, on v0.7). Still to come: the first hardware run of the setup page and its screen (R11, `TESTING.md` steps 16-19), which have never been on a device.
**The rescue AP everything else stands on was exercised on hardware on 2026-12-10 and behaved exactly as specified.** The setup page built on top of it has still never run on a device.

## Open items

| # | Item | Context | Size |
|---|---|---|---|
| R1 | **Flash headroom** | The release image is **767,200 bytes: 11,040 under the 778,240 cap** (Dec 2026). Patch `0012` gave back 3,360 bytes by removing the settings page's Ukrainian table; `0013`, the LOST_IP handler and the SNTP rotation cost about 290 together. **Measured:** the IDF scan API (`esp_wifi_scan_start` + `esp_wifi_scan_get_ap_records`) costs **3,504 bytes** of linked code before any list UI. What could be trimmed next: the unused weather-icon and scene code paths (measure with `idf.py size-components`), more fonts or glyph sets, the three vendored decoders' unused features, dropping `-fpermissive` workarounds, a scene pack cut (measured earlier: only about 10.7 KB, and it resets favourites). Anything that needs a new `sdkconfig.defaults` value is off the table (that file is frozen, `SAFETY.md`) | open |
| R2 | **PC-side holiday auto-fetch** | A SessionStart hook or a small script on the computer fetches data.gov.sg (HTTPS works on a PC) monthly and `POST /api/holidays` (about 1 KB) to the clock, so new years need no rebuild. Needs a firmware endpoint, RAM storage or a settings-record field, and a host-side script. The owner has not confirmed it | medium |
| R3 | **Slideshow settings persistence** | `on` and `idle` are RAM-only (D14). Persisting means a new key in upstream's settings record (four upstream files, A/B record format). Only worth it if headroom allows | medium |
| R4 | **Remaining lint style items** | `LINT-REPORT.md` items 8-20: `Conn` copy deleted, `atoi`/`atol` to `strtol`, `memcmp` as boolean, CASET/RASET cache never invalidated (latent), `used[sec]` before `nvs_commit`, `-Wconversion` in `scenes_sg.cpp` (60), enum sizes, 23 `uninitMemberVarNoCtor`. Promote a check to a gate once its count is 0 | small, many |
| R5 | **Kept build whose Wi-Fi never starts has no automatic revert** | `wifi_err` is shown in `/safety/status`, a trial build is reverted by its timer, but a kept build keeps running with no network (the crash counter does not fire because nothing crashes). Escapes: the unplug hatch, or the rescue AP only after 60 s without an IP, which needs the radio. A kept build that cannot start the radio could revert after N boots; needs a new counter and a decision | medium |
| R6 | **Pairing and revert for a never-paired kept clock** | It cannot be reverted over HTTP, and the rescue AP blocks `/api/pair`. Today the answer is "pair right after install". Option: let the AP allow pairing, or count a pairing request | design needed |
| R7 | **Observed-holiday scenes** | When a holiday falls on a Sunday, the Monday is "(Observed)" and gets no scene (`gen_table.py` skips these rows). Decide whether to show one and how | small |
| R8 | **Upstream contribution path** | The shims and patches are specific to the C2 clock. Candidates to offer upstream: patch 0001 (no float printf), the forecast cards (0002-0004), the setup-screen fix. A C2 target would need an upstream decision. Check `THIRD_PARTY_NOTICES.md` and keep MIT attribution. Start by opening an issue, not a pull request | open |
| R9 | **WPA3-only networks** | `CONFIG_ESP_WIFI_ENABLE_WPA3_SAE=n` in the frozen sdkconfig, so a WPA3-only network cannot join. Enabling it changes sdkconfig (breaks hard rule 1) and costs flash. WPA2/WPA3 mixed mode works. Document, do not fix, unless the startup path is re-proven on hardware | blocked |
| R10 | **`pwr_boots` display** | `/safety/status` shows the boot-time value; the 10 s clear is not reflected (`main.c:429` sets `s_pwr` once, the clear at `main.c:388` never updates it). Cosmetic | tiny |
| R11 | **Setup page never exercised on hardware** | The rescue AP was proven on 2026-12-10 (`TESTING.md` step 12): it appeared, the screen named it, `/safety/status` answered and `/status` was refused. The setup page and its screen (steps 16-19) have still never run on a device, and their httpd glue cannot be proven in the simulator. Do it once with the owner | small |
| R12 | **Unlisted `image.jpg` default** | We play a photo the config does not mention; stock's own behaviour for it is unknown | tiny |
| R13 | **Stale text** | `THIRD_PARTY_NOTICES.md` (slideshow libraries), `CLAUDE.md` `flash_get` wording, `LINT-REPORT.md` branch wording (`RELEASE.md` checklist) | tiny |
| R14 | **Stage 3 multi-session** | Four-row multi-session display and same-folder labels were planned as an own change on top of upstream; not started | large |
| R15 | **HTTPS** | Rejected on an estimated 40-60 KB flash + ~30 KB RAM. Measure with a real `esp-tls` build only if flash is freed (R1) | blocked |

## Not planned

- An OTA updater in our image (`SAFETY.md` section 5).
- Ukrainian, upstream's Wi-Fi setup portal and the QR code (`DECISIONS.md` D5). Our own small `/setup` page is not that portal.
- mDNS.
