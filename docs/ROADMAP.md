# Roadmap

Open items, with the context you need to pick one up. None is blocking the current release.

## In progress

**v0.6: humidity on the weather card.** Work in progress on a separate branch (`humidity`), as patch `0009`. Expect changes in
`fetch.cpp`/`info` code via the patch, a new test, and a flash cost against the headroom below. Merge it first if your change touches the weather
card; otherwise `0009` and your patch may conflict. The setup guide says humidity is "planned for v0.6" until it lands.

## Open items

| # | Item | Context | Size |
|---|---|---|---|
| R1 | **Flash headroom** | v0.5 is 765,728 bytes: 12,512 bytes under the 778,240 cap (v0.6 is 766,032; the 12-hour clock mode of patch 0011 adds about 2.1 KB on top), and the slideshow was "the last big feature that fits". What could be trimmed next: the unused weather-icon and scene code paths (measure with `idf.py size-components`), more fonts or glyph sets, the three vendored decoders' unused features, dropping `-fpermissive` workarounds, a scene pack cut (measured earlier: only about 10.7 KB, and it resets favourites). Anything that needs a new `sdkconfig.defaults` value is off the table (that file is frozen, `SAFETY.md`) | open |
| R2 | **PC-side holiday auto-fetch** | A SessionStart hook or a small script on the computer fetches data.gov.sg (HTTPS works on a PC) monthly and `POST /api/holidays` (about 1 KB) to the clock, so new years need no rebuild. Needs a firmware endpoint, RAM storage or a settings-record field, and a host-side script. The owner has not confirmed it | medium |
| R3 | **Slideshow settings persistence** | `on` and `idle` are RAM-only (D14). Persisting means a new key in upstream's settings record (four upstream files, A/B record format). Only worth it if headroom allows | medium |
| R4 | **Remaining lint style items** | `LINT-REPORT.md` items 8-20: `Conn` copy deleted, `atoi`/`atol` to `strtol`, `memcmp` as boolean, CASET/RASET cache never invalidated (latent), `used[sec]` before `nvs_commit`, `-Wconversion` in `scenes_sg.cpp` (60), enum sizes, 23 `uninitMemberVarNoCtor`. Promote a check to a gate once its count is 0 | small, many |
| R5 | **Kept build whose Wi-Fi never starts has no automatic revert** | `wifi_err` is shown in `/safety/status`, a trial build is reverted by its timer, but a kept build keeps running with no network (the crash counter does not fire because nothing crashes). Escapes: the unplug hatch, or the rescue AP only after 60 s without an IP, which needs the radio. A kept build that cannot start the radio could revert after N boots; needs a new counter and a decision | medium |
| R6 | **Pairing and revert for a never-paired kept clock** | It cannot be reverted over HTTP, and the rescue AP blocks `/api/pair`. Today the answer is "pair right after install". Option: let the AP allow pairing, or count a pairing request | design needed |
| R7 | **Observed-holiday scenes** | When a holiday falls on a Sunday, the Monday is "(Observed)" and gets no scene (`gen_table.py` skips these rows). Decide whether to show one and how | small |
| R8 | **Upstream contribution path** | The shims and patches are specific to the C2 clock. Candidates to offer upstream: patch 0001 (no float printf), the forecast cards (0002-0004), the setup-screen fix. A C2 target would need an upstream decision. Check `THIRD_PARTY_NOTICES.md` and keep MIT attribution. Start by opening an issue, not a pull request | open |
| R9 | **WPA3-only networks** | `CONFIG_ESP_WIFI_ENABLE_WPA3_SAE=n` in the frozen sdkconfig, so a WPA3-only network cannot join. Enabling it changes sdkconfig (breaks hard rule 1) and costs flash. WPA2/WPA3 mixed mode works. Document, do not fix, unless the startup path is re-proven on hardware | blocked |
| R10 | **`pwr_boots` display** | `/safety/status` shows the boot-time value; the 10 s clear is not reflected (`main.c:429` sets `s_pwr` once, the clear at `main.c:388` never updates it). Cosmetic | tiny |
| R11 | **Rescue AP never exercised on hardware** | All logic is natively tested, but no supervised AP test is recorded (`TESTING.md` step 12). Do it once with the owner | small |
| R12 | **Unlisted `image.jpg` default** | We play a photo the config does not mention; stock's own behaviour for it is unknown | tiny |
| R13 | **Stale text** | `THIRD_PARTY_NOTICES.md` (slideshow libraries), `CLAUDE.md` `flash_get` wording, `LINT-REPORT.md` branch wording (`RELEASE.md` checklist) | tiny |
| R14 | **Stage 3 multi-session** | Four-row multi-session display and same-folder labels were planned as an own change on top of upstream; not started | large |
| R15 | **HTTPS** | Rejected on an estimated 40-60 KB flash + ~30 KB RAM. Measure with a real `esp-tls` build only if flash is freed (R1) | blocked |

## Not planned

- An OTA updater in our image (`SAFETY.md` section 5).
- Ukrainian, the Wi-Fi setup portal and the QR code (`DECISIONS.md` D5).
- mDNS.
