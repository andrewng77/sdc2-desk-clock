# Lessons

What bit us, and the check that now stops it from happening again. Each item names where to look.

| # | What happened | Prevented by |
|---|---|---|
| L1 | `%lld` crashed the first install | CLAUDE.md rule 2, lint gate (d), `fmt2.h` |
| L2 | Every reviewer assumed a bootloader rollback that does not exist | `SAFETY.md`, `DEVICE-FACTS.md`, reviewer prompt |
| L3 | `RTC_NOINIT_ATTR` is a no-op on the C2 | plain `.noinit` (`main.c:47-49`) |
| L4 | `wifi_config_t = {0}` initialises only one union member | `memset` (`main.c:365, 473`) |
| L5 | httpd to firmware hand-off races | `dc_slot_*` state machine, host tests |
| L6 | `/safety/flash` was readable before pairing | dev-only build, token always |
| L7 | Credential-bearing `.bin` files in git history | `.gitignore`, fresh export, release gates |
| L8 | An absolute path in CMake | relative `${CMAKE_CURRENT_LIST_DIR}` paths, strings gate |
| L9 | A FIFO fed blank pairing codes | pair through the API or type the code |
| L10 | WSL2's NAT hides the LAN: no mDNS, no discovery | always `--ip`; loopback-only sim |
| L11 | `TFT_eSPI` does not support the C2 | our own drawing shim |
| L12 | Fuzzing found three bugs in AnimatedGIF | guard lines, fuzz tests in the gate |
| L13 | A scenario-order bug in the simulator | shot order in `scenario.sh` |
| L15 | A new `port/patches/*.patch` was silently ignored: the build measured a stale patched tree | run `idf.py reconfigure` after adding or deleting a patch (L15 below) |
| L14 | A few smaller ones | see the end |


## L15. Adding a patch file does not re-run `apply.sh`

- **What happened.** `port/patches/0013-no-host-awake.patch` was added and `idf.py build` compiled the *previous* patched tree:
  `port/build/up/lib/model/model.h` was three days old and did not declare the new function. The build failed with
  "'modelAwakeWithoutHost' was not declared in this scope", which looked like a code error and was not.
- **Why.** `port/main/CMakeLists.txt` uses `file(GLOB PATCHES .../*.patch)` and feeds the result to `CMAKE_CONFIGURE_DEPENDS`.
  A glob is evaluated once, at configure time, so the dependency list holds the patch files that existed *then*. Editing an
  existing patch does trigger a reconfigure; **adding or deleting one does not**, so `apply.sh` never re-runs.
- **Why it matters more than it looks.** Here it failed loudly only because the patch introduced a new symbol. A patch that
  merely changes existing code -- `0012` changed only a string literal -- would have compiled clean against the stale tree and
  **passed every gate, including the size check, while containing none of the change**.
- **Not fixable with `CONFIGURE_DEPENDS`.** ESP-IDF evaluates component `CMakeLists.txt` in script mode to collect
  requirements, and CMake rejects it there: "CONFIGURE_DEPENDS is invalid for script and find package modes".
- **Now.** After adding or deleting a patch, run `idf.py reconfigure` before the release build. The simulator is unaffected:
  `sim/Makefile` runs `apply.sh` on every `make`, and its stamp covers the patch set.

## L1. Newlib "nano" printf has no 64-bit or float formats

- **What happened.** The first install of stage 0 crashed in `GET /status`. `%lld` was in a format string; nano printf does not know the `ll`
  length modifier, so it consumed the wrong number of argument words and the next `%s` read garbage and panicked. Commit `40ac20a`. A
  reviewer (second model), the external reviewer and the author all missed it.
- **Why we survived it.** The app-level crash counter (not the bootloader) took the clock back to stock.
- **Now.** `CLAUDE.md` rule 2: 32-bit values only; no `%lld %llu %f %e %g %zu`, no `PRId64`. `scripts/lint.sh` gate (d) scans firmware sources
  and the patched upstream for those formats. `port/weather/fmt2.h` prints decimals with integer maths; patch `0001` replaced upstream's
  `%.2f` in the geocode reply. The reviewer prompt in `scripts/` now says "newlib nano printf" explicitly (`6edaf79`).

## L2. Every reviewer assumed bootloader rollback

- **What happened.** Stage 0 was designed around "stays `PENDING_VERIFY`, so the stock bootloader rolls back on any restart", and a second-model
  reviewer, an external reviewer and the author all reviewed it on that assumption. The device showed that stock's updater writes both otadata
  entries as UNDEFINED (sequence 5 and 6): nothing is ever pending, so the bootloader never rolls back.
- **Now.** `SAFETY.md` and `DEVICE-FACTS.md` state it; `revert_and_restart` handles both states (it only skips the otadata write if the image *is*
  `PENDING_VERIFY`); the reviewer brief says so.
- **Stale text you will still find, on purpose or by constraint.** `port/sdkconfig.defaults` comment ("the stock bootloader's own rollback
  still applies to us"), the header comments of `stage0/main/main.c`, `stage1/main/main.c` and `backup-fw/main/main.c`, and the message of
  commit `40ac20a`. They describe the original belief. **Do not edit `sdkconfig.defaults`**: the byte-identity `cmp` with stage 1 (hard
  rule 1) would break, and the file is the proven startup path. The behaviour of the code is correct either way.

## L3. `RTC_NOINIT_ATTR` does nothing on the ESP32-C2

The C2 has no RTC memory, so the attribute expands to nothing and the variable would be re-initialised on every boot, which would reset the
crash counter every time. We use `__NOINIT_ATTR` (plain `.noinit` DRAM): it survives panic, watchdog and software resets and is lost on
power loss, which is exactly what the counter and the "power-on boot" detection need (`main.c:47-49`). The device proved it. Upstream's
`rtcUserMemory*` is emulated the same way (`platform_idf.cpp`, 192 words, each user checks its own magic number because after power loss
the memory holds garbage).

## L4. `wifi_config_t sc = {0}` does not zero a union

`wifi_config_t` is a union; `= {0}` initialises only the first member (`ap`). `sta` is larger, so its tail (`pmf_cfg`, `bssid_set`,
`listen_interval`, `scan_method`, `sae_pwe_h2e`) was indeterminate in strict C. GCC 14 zeroes it, GCC 15 changed the default. A garbage field
could stop the station from connecting. Found by cppcheck's `UnionZeroInit` (`LINT-REPORT.md` item 1), fixed in v0.5 (`473012d` F2):
`memset(&sc, 0, sizeof sc)` for both configs. Rule: **memset every ESP-IDF config union**.

## L5. httpd to firmware-task hand-off races

- v0.1 review (`cf9caae`): httpd could free the `httpd_req_t` while the firmware task still answered on it. Fixed with PENDING/RUNNING/ABANDONED,
  ownership under a mutex, a bounded 5 s wait, and 503 for new requests until the slot is free.
- v0.4 lint finding (`web_idf.cpp`, "answered but still RUNNING" branch): after 1 s it set the slot to IDLE while the firmware handler might still
  be running, so a new request could clear containers the old handler iterated, and the old handler's late `done` could release the new
  request early. Fixed in v0.5 (F1): that branch goes to ABANDONED; **only the firmware handler returning** frees the slot.
- **Now.** The transitions are pure functions (`dc_slot_*` in `dc_pure.cpp`) with host tests. Any change to `web_idf.cpp` hand-off code must
  keep every transition under `mtx` and be re-checked against `ARCHITECTURE.md` section 5.

## L6. `/safety/flash` exposure before pairing

Through v0.3, `/safety/revert` and `/safety/flash` required the token only if the clock was paired **and** settings had been saved. A fresh
or unpaired clock, or one whose settings save failed, would hand any LAN client a flash reader that contains the Wi-Fi password (and a
revert). The full review of v0.2 said "supervised install yes, share as-is no". v0.4: the token is always required (gate on "token loaded"),
the reader exists only in developer builds (`DC_DEV_BUILD`, or a `main/secrets.h`), and the release build refuses to configure if either
is present. Check: `nm build/deskclock.elf | grep -c -w flash_get` is 0. Careful with the pattern: plain `grep flash_get` also matches
ESP-IDF's `esp_flash_get_physical_size` and reports 1 (this is what CLAUDE.md's older wording does). The gate (d) symbol check uses a list
of exact forbidden names instead.

## L7. Credential-bearing binaries in git history

Stages 0 and 1 compiled the Wi-Fi name and password into the image and the images were tracked in `dist/`. `014e493` untracked them and
v0.2 reads Wi-Fi from stock (D8), but **history still holds them**. The repo has no remote and must never get one.
- `.gitignore`: `*.bin`, `*.sha256`, `clock-backup-*`, `backup/`, `secrets.h` (except the two tracked dummy ones: `sim/shim/secrets.h` has the
  fake network `sim-lan`; `port/main/rt/secrets.h` is the runtime shim and holds no values), `.env*`.
- Release build refuses `main/secrets.h` (CMake `FATAL_ERROR`, `#error`). `lint.sh` gate (d) greps the release `.bin` for `/home/` and for
  strings from a local `secrets.h`.
- Sharing is by a fresh, history-free export with a secrets scan: `RELEASE.md` and `tools/export_release.sh`.
- Also found while preparing the export: a test fixture used the owner's real LAN address and a simulator log held an absolute home path.
  Both were replaced (`3d5c9c9`). Anything generated by a run can carry a path: scan before sharing.

## L8. Absolute paths in CMake

When the Wi-Fi-from-stock branch merged, `port/main/CMakeLists.txt` had an absolute path to upstream (a home directory) in `UP`. It builds on
one machine and leaks a user name into anything that records it. It is now `${CMAKE_CURRENT_LIST_DIR}/../build/up` (and `apply.sh` finds
upstream relative to itself). Use relative paths; the release gate also greps the image for `/home/`.

## L9. Feeding blank pairing codes through a FIFO

`claude-clock setup` reads the 6-character code from stdin. Piping a FIFO into it before the code existed sent three **blank** codes. Five wrong
codes **lock pairing until the clock reboots**. Pair interactively, or call the API directly (`POST /api/pair/start`, read the code from
the screen, `POST /api/pair {"code":...}`), or wait until the code is known before writing to the pipe. `sim/sg_shots.sh` does the last one:
it polls the simulator's log for `pairing code:` and only then echoes it into `setup`. A lock is cleared by a power cycle.

## L10. WSL2's NAT: no mDNS, no discovery

From WSL2 (NAT mode) the host program cannot discover the clock on the home network, and `claude-clock.local` does not exist anyway
(the clock has no mDNS). Always pass `--ip`, and reserve the clock's address in the router. The simulator scenario runs inside a loopback-only
network namespace (`unshare -rn`), so a failed send can never scan or reach the LAN; it also drops the mDNS host (`4b0da07`).

## L11. `TFT_eSPI` does not support the ESP32-C2

Upstream draws through `TFT_eSPI` (and its smooth-font and sprite code). There is no C2 support. `sim/shim/tft_core.cpp` re-implements the
drawing maths and the VLW font layout on **four primitives** (`setWindow`, `pushBlock`, `pushPixels`, `readPixel`), identical in the
simulator and on the device, so pixels match. `THIRD_PARTY_NOTICES.md` credits TFT_eSPI for the maths.

## L12. Fuzzing found bugs in AnimatedGIF

Feeding corrupt files to the decoder under ASan/UBSan found three out-of-bounds problems in `gif.inl`; each is a guard line marked
`DeskClock:` (`port/third_party/AnimatedGIF/README.txt`): the LZW minimum code size is limited to 8 (`cGIFBits` has 9 entries), a frame must
lie inside the canvas, and `DecodeLZW` stops when the compressed data has run out. `port/test/test_slide_media` fuzzes every fixture file and the
LittleFS image in the normal gate (`TESTING.md`). Vendored code is not exempt: if you update it, re-apply the three lines and re-fuzz.

## L13. A scenario-order bug in the simulator

Setup mode (the "Wi-Fi not reachable" screen of patch 0006) blocks the slideshow for 10 minutes. `scenario.sh` took the setup-rescue shot before
the slideshow phase, so the slideshow shots (21-26) failed. Fixed in `7f4442b`: the setup-rescue shot goes **last**. Rule: scenario phases
share one running simulator, so a phase that changes global state (setup mode, a pinned message) must run last or restore it.

## L14. Smaller ones

- **lwIP's `getaddrinfo` can block 20 s or more** over its three DNS servers; the task watchdog is 15 s and three resets return to stock. DNS
  runs in the tcpip thread and is polled with the watchdog fed (`7e2fcbd`). `esp_http_client` would also have cost +129.7 KB; ours is +14.9 KB.
- **Quoted POSIX TZ names** (`<+08>-8`) are not understood by newlib; `setenv` is wrapped and rewritten (`-Wl,--wrap=setenv`, host-tested).
- **The NVS emulation of upstream's flash** went from a 512 B cap to 640 B to 800 B per sector (1664 B total) as worst-case records were measured
  (768 B, an A/B pair must fit).
- **"kept" must need a request the firmware served**, not just uptime and an IP: a dead firmware task with a live httpd would otherwise be kept.
- **A cached CMake option sticks.** `-DDC_RELEASE=ON` stays on until you pass `-DDC_RELEASE=OFF`, and a cached dev config is not a release.
  The release command passes both options every time (`TESTING.md`).
- **The app descriptor version stays "0.1"** because changing it changes sdkconfig; use `FW_VERSION`.
- **`pwr_boots` in `/safety/status` is the boot-time value**, not the cleared one (`ROADMAP.md`).
- **Stale doc risk.** Three files still describe a bootloader rollback (L2), and `THIRD_PARTY_NOTICES.md` still says the slideshow libraries are
  "not in 0.3" (`RELEASE.md` pre-release list). When you correct a fact, grep the repo for the old claim.
- **Measure, do not guess.** `esp_http_client` (+129.7 KB), the weather cost (+19.4 KB) and the cut that would save only 10.7 KB
  all came from building them; the HTTPS cost is still only an estimate.
