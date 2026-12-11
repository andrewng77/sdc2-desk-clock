# DeskClock developer handbook

Entry point for developers who want to continue this project, usually together with Claude Code.

## Who this is for

- You own the same clock: the JUZIPi "SD PRO" cube whose stock `/version` page says `SDC2 V1.2.x` (ESP32-C2, 4 MB flash, 240x240 ST7789).
- You use Claude Code (or read C/C++ comfortably) and want to add a feature, fix a bug or review a change.
- You do **not** need to know the ESP8266 original. This repo ports it, and the handbook explains the seams.

If you only want to install the firmware, read `docs/SETUP-GUIDE.md`. The repository is named `sdc2-desk-clock`. If you are about to change code, read this page, then `CLAUDE.md`.

**Reference point.** File and line numbers in these docs refer to commit `a37eddf` (v0.5, the version that runs on the owner's
device). Commit `3d5c9c9` on top of it only scrubs private strings from a test and a log. Lines move: use the numbers as a
starting point and confirm with `git grep`. v0.6 (humidity on the weather card) is in progress on another branch and is not described
here as done.

## Status

| Version | What | State |
|---|---|---|
| 0.1 | Port of upstream to the ESP32-C2, safety net, English-only fonts | shipped, device-proven |
| 0.2 | Weather + 5-day forecast, Wi-Fi read from stock, safety core in pure C | shipped, device-proven |
| 0.3 | Singapore holiday scenes | shipped |
| 0.4 | Hardening (token always, Host/Origin guard, no flash reader in release) | shipped |
| 0.5 | Idle slideshow, race fixes, lint gate, backup image, docs | shipped, installed and tested on a real clock |
| 0.6 | Humidity on the weather card | **in progress** (separate branch, patch 0009) |

All four safety nets were proven on real hardware (see `SAFETY.md`). Everything else is in `ROADMAP.md`.

## The 10-minute orientation

1. **What it is.** A firmware for a cheap Wi-Fi desk clock that shows what Claude Code is doing (via hooks that talk to the clock over
   HTTP), usage gauges, a mascot, weather with a 5-day forecast, holiday scenes and an idle photo slideshow.
2. **Where the code comes from.** The clock's application code is [claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock)
   (MIT, ESP8266 + Arduino). We keep it **unmodified** in a gitignored `upstream/` checkout. Small changes are numbered patches in
   `port/patches/`. The ESP32-C2 side is our own "shims": a few files that give upstream's Arduino calls an ESP-IDF body.
   See `ARCHITECTURE.md`.
3. **The device has no serial port** (USB is power only) and no bootloader rollback. A bad image can only be undone by our own
   safety code or by a hand-held unplug sequence. This shapes every rule. See `SAFETY.md` and `DEVICE-FACTS.md`.
4. **We never overwrite the stock firmware.** The clock has two app slots. Stock lives in `app0`, ours in `app1`. Going "back to stock"
   means pointing otadata at `app0`. Updating means: back to stock, then upload through stock's own web page.
5. **Everything is tested without hardware first.** A PC simulator (`sim/`) compiles the same patched upstream sources, a native test
   suite covers the logic, and `port/main/safety_core.c` has 100 % branch coverage and a mutation test. Hardware is touched only
   by the owner, under supervision. See `TESTING.md`.
6. **The hard rules** (`CLAUDE.md`): sdkconfig stays byte-identical to the proven stage 1, no 64-bit/float printf, no static
   constructors that do I/O, never write stock flash, never edit upstream, no secrets in git.

## Rules for automated work (Claude Code and humans)

- **Never contact a device or an API from automation.** No `curl` to the clock, no OpenWeather calls, no flashing. The owner does
  device tests by hand with the checklist in `TESTING.md`.
- Prove a change in the simulator and the host tests first.
- One concern per commit. Update `README.md` / `CHANGELOG.md` when behaviour changes. Never describe the unverified as verified.
- Secrets never enter git or an image (see `RELEASE.md` for the export that enforces it).

## Repo map

| Path | What it is |
|---|---|
| `README.md` | User guide: check, back up, install, connect, go back to stock |
| `CLAUDE.md` | Hard rules and the gate list for Claude Code |
| `CHANGELOG.md` | Per-version changes (`FW_VERSION` in `port/main/CMakeLists.txt` and `VER` in `port/main/main.c`) |
| `LINT-REPORT.md` | Ranked static-analysis findings and their status on v0.5 |
| `THIRD_PARTY_NOTICES.md`, `LICENSE` | Licences and credits (see the pre-release note in `RELEASE.md`) |
| `docs/` | This handbook |
| `port/` | The firmware (ESP-IDF 5.5.1, target esp32c2) |
| `port/main/` | `main.c` (boot, safety, Wi-Fi), `safety_core.c/h` (pure decisions), `dc_pure.cpp/h` (pure device logic), `web_idf.cpp` (HTTP server shim), `platform_idf.cpp` (time, NVS-backed flash store), `tft_idf.cpp` (display), `port_main.cpp` (firmware task), `slide_part_idf.cpp` (photo partition), `rt/secrets.h` (runtime credentials shim) |
| `port/patches/` | Numbered patches to a copy of upstream, plus `apply.sh` |
| `port/sg/` | Our Singapore holiday scene pack (`scenes_sg.cpp`) and its README |
| `port/weather/` | Forecast aggregation (`forecast.cpp`), streaming reader, `fmt2.h` (decimals without float printf) |
| `port/slide/` | Idle slideshow: policy, read-only LittleFS access, decoders, run loop |
| `port/third_party/` | Vendored littlefs, tjpgd, AnimatedGIF (with licences) |
| `port/tools/mkfonts_en.py` | Generates the English-only 4-bit fonts `port/main/fonts_en.h` |
| `port/test/` | Host tests: `run.sh`, `test_*` dirs, `safety/` (coverage and mutation) |
| `port/sdkconfig.defaults`, `port/partitions.csv` | Build config, byte-identical to stage 1's sdkconfig (hard rule) |
| `stage0/`, `stage1/` | The two proven probe firmwares. Stage 1's sdkconfig is the reference startup path |
| `backup-fw/` | One-shot read-only backup image (stage 0 code, Wi-Fi from stock) |
| `tools/` | `backup.py`, `install.py`, `test_tools.py`, `export_release.sh` |
| `sim/` | PC simulator: shims, viewer, `scenario.sh`, `sg_shots.sh`, fixtures, screenshots in `sim/shots/` |
| `holidays/` | Singapore public-holiday CSVs, `fetch_sg.py`, `gen_table.py` |
| `scripts/` | `lint.sh` (gate) and its config files |
| `upstream/` | **Not in git.** A checkout of the upstream project (see `DEV-SETUP.md`). Never edit |

## Reading order

1. `README.md` (10 min) then `CLAUDE.md` (5 min).
2. `ARCHITECTURE.md`: how upstream runs on the C2, and where the patches fit.
3. `SAFETY.md`: the four safety nets and the one risk that is left. Read before touching `main.c`, `safety_core.c`, `web_idf.cpp`,
   `sdkconfig.defaults` or anything that runs before `app_main`.
4. `DEV-SETUP.md`, then `TESTING.md`: get a build and the gates running.
5. `DEVICE-FACTS.md` and `LESSONS.md`: what is known about the hardware and what has already gone wrong.
6. `DECISIONS.md`: why things are the way they are (do not relitigate without new evidence).
7. `ROADMAP.md`: what is open. `RELEASE.md`: when you cut a release or share the repo.

## Document index

| Doc | Content |
|---|---|
| [SETUP-GUIDE.md](SETUP-GUIDE.md) | Step-by-step for end users, unboxing to a working clock |
| [PROVISIONING.md](PROVISIONING.md) | Batch runbook: flash several clocks in a row, no pairing (new owner pairs); section 6 is the checklist before giving one away |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Boot order, shims, patch system, budgets, hand-off state machine, slideshow, weather, holidays |
| [DEVICE-FACTS.md](DEVICE-FACTS.md) | Every hardware/firmware fact, how it was established, assumed vs measured |
| [SAFETY.md](SAFETY.md) | The four safety nets, the rescue AP, residual risk, serial recovery |
| [DECISIONS.md](DECISIONS.md) | Decision log with alternatives and reasons |
| [LESSONS.md](LESSONS.md) | What bit us and how it is now prevented |
| [TESTING.md](TESTING.md) | Every gate and command, the on-device checklist, the review practice |
| [DEV-SETUP.md](DEV-SETUP.md) | Toolchain, building, simulator, platform notes |
| [RELEASE.md](RELEASE.md) | Cutting a release and exporting a history-free shared repo |
| [ROADMAP.md](ROADMAP.md) | Open items with context |

## Working with Claude Code on this repo

- Start a session by pointing Claude at `CLAUDE.md` and this handbook. The rules there are written for it.
- Good tasks for an agent: a new patch (with a simulator shot and a host test), a new holiday year, a lint item, a doc fix.
- Tasks that need a human decision: anything that changes `sdkconfig.defaults`, the partition use, the safety constants, or adds a
  dependency or network call. Stop and ask.
- Review practice for risky changes (blind second review, independent external review) is in `TESTING.md`.
