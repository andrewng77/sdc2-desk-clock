# CLAUDE.md: modding DeskClock (SDC2 / ESP32-C2) with Claude Code

Read `docs/HANDBOOK.md` first (orientation, repo map, reading order), then `README.md`. This is a checklist of rules learned on real hardware. A broken image can leave a clock needing the unplug
hatch, and there is no serial port. When in doubt, stop and ask the owner.

## Layout
- `upstream/`: gitignored checkout of claude-code-desk-clock (pin: the commit this repo was built against, `git -C upstream log -1`). **Never edit it.**
- `port/`: ESP-IDF 5.5 firmware. `main/main.c` + `safety_core.c` are the safety net; `patches/*.patch` are applied to a copy of upstream by `patches/apply.sh` (shared by the build, the simulator and the host tests).
- `stage0/`, `stage1/`: the proven probes. Stage 1's `sdkconfig.defaults` is the reference for the startup path.
- `backup-fw/`: the one-shot backup image (stage 0's code, read-only Wi-Fi from stock NVS). `tools/`: `backup.py`, `install.py`.
- `sim/`: PC simulator. `holidays/`: Singapore CSVs and generator. `port/sg/`: our holiday scenes.

## HARD RULES
1. `port/sdkconfig.defaults` stays **byte-identical** to `stage1/sdkconfig.defaults` (and the generated `sdkconfig` too). It is the startup path proven on hardware. `backup-fw/` must match as well. Check: `cmp port/sdkconfig.defaults stage1/sdkconfig.defaults`.
2. **No 64-bit or float printf** (`%lld`, `%llu`, `%f`, `PRId64`...). Newlib nano has none: the arguments shift and a `%s` reads garbage. This crashed the device once. Print 32-bit values only. Use `port/weather/fmt2.h` for decimals.
3. **No C++ static constructors that do I/O or allocate.** They run before the crash counter in `app_main`, so a crash there is never counted and the clock loops. Start things from `app_main` or later.
4. **Never write** app0 (stock), otadata (except through the revert path), stock NVS namespaces (we use only our own `deskclock`; `nvs.net80211` is opened `NVS_READONLY`), or stock's LittleFS. No flash erase of anything but our own slot.
5. **Updates only via stock's page.** No OTA updater, no writing app0 from our code. The bootloader does NOT roll back on this device, so our own safety code is the only net.
6. **Prove changes in the simulator first** (below), then on hardware only with the owner's say-so. Never contact the device in automated work.
7. **Upstream is never edited.** Changes go into `port/patches/*.patch` (small, one concern each, numbered) or into our own files.
8. Secrets never enter git or an image: no Wi-Fi names or passwords, tokens, API keys, `*.bin`, backups, home paths, names or e-mails. `secrets.h` is a developer-only, gitignored fallback.
9. Keep the safety features working: crash counter (3 crash resets: stock), 10-minute per-image trial, `POST /safety/revert` with `X-Clock-Token` (always required), unplug hatch (3 power-ups, each cut within 10 s), rescue AP `DeskClock-Rescue` after 60 s without Wi-Fi. `/safety/flash` exists in developer builds only. The Host/Origin guard covers every method.
10. `backup/` (git-ignored as a whole) is the owner's private full-flash dump: never read, copy, print or commit anything in it. The backup image's source is `backup-fw/`.

## Prove it in the simulator
```sh
cd sim && make && make run          # clock API :8080, viewer :8081, pairing code on stdout
./scenario.sh                       # host program drives it, shots in sim/shots/
./sg_shots.sh                       # one screenshot per holiday scene
```
`SAN=address,undefined BUILD=build-asan make` for sanitizers. Never put a real weather key into a sim run without `SIM_HTTP_REDIRECT`.
See `sim/README.md`.

## The gates (all must pass before a commit that touches firmware)
```sh
. ~/esp/esp-idf/export.sh
sh port/test/run.sh                                  # upstream's tests (amended to English only by patch 0015, built from the patched copy) + ours; also SAN=address,undefined
cd port/test/safety && make && make cov && sh mutate.sh   # 100% line+branch coverage, every mutant killed
cd ../../ && rm -f main/secrets.h && idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build   # release build (hardening branch on; CMake caches these options, so a cached dev config is not a release); 0 warnings in our files
```
- `scripts/lint.sh`: gate (d) must pass (see `LINT-REPORT.md`; counts of the report-only checks should not grow).
- **Size cap: `port/build/deskclock.bin` <= 778,240 bytes** (the app slot is 786,432; leave headroom). `stat -c %s`.
- `cmp port/sdkconfig.defaults ../stage1/sdkconfig.defaults` is silent.
- `esptool.py image_info --version 2 <bin>`: Chip ID 12, flash DIO, 4MB, 60m.
- **Credentials absent:** build WITHOUT `main/secrets.h`; `strings <bin> | grep -c -E "<your SSID>|/home/"` is 0; the release image has no flash reader (`nm build/deskclock.elf | grep -c -w flash_get` is 0 from the hardening branch on; use -w, a bare grep also matches IDF's esp_flash_get_physical_size). Never use your real SSID in a command that gets logged or pasted.
- Name release images `SDC2_deskclock_vX.Y.bin`. Do not commit them (`*.bin` is ignored).
- Backup image (`backup-fw/`): same gates as stage 0: 0 warnings, image_info as above, size, and no NVS write/erase calls in `main.c` (check `nm -u build/esp-idf/main/CMakeFiles/__idf_main.dir/main.c.obj`: no `nvs_set*`, `nvs_commit`, `nvs_erase*`, `nvs_flash_erase`; only `esp_ota_set_boot_partition` may write, to otadata), credentials absent.
- Tools: `python3 tools/test_tools.py`.

## Add a holiday year
1. `python3 holidays/fetch_sg.py` (data.gov.sg, collection 691) writes `holidays/sg/<year>.csv`. Check the dates against MOM's published list.
2. A holiday name the generator does not know fails the build: add it to `NAMES` in `holidays/gen_table.py` (a new scene also needs `port/sg/` code and an `SgHol` entry).
3. `sh port/test/run.sh` (includes `gen_table_test.py` and `test_sg`), rebuild, `sim/sg_shots.sh`.
No code edit is needed for an ordinary new year. Labour Day and National Day are computed for every year.

## Style
Small, reversible commits; one concern each. Plain C/C++ and plain Python (stdlib only for tools). No new dependencies. Update the README and CHANGELOG when behaviour changes. Never describe the unverified as verified.
