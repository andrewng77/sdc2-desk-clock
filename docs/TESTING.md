# Testing

Rule zero: **automation never contacts the clock or any web API.** Everything below is host-side except the supervised device checklist
in section 4, which a human runs by hand. Counts in section 2 were observed when this handbook was written (`a37eddf` plus the privacy
scrub `3d5c9c9`); if yours differ, a change of yours or of upstream caused it.

## 1. Environment for every gate

```sh
. ~/esp/esp-idf/export.sh        # ESP-IDF v5.5.1, see DEV-SETUP.md
ln -s <path-to-upstream-checkout> upstream     # gitignored; apply.sh, CMake and the sim resolve ../../upstream
```

Run gates from the repo root unless a command says otherwise. If two worktrees run tests at once, give `run.sh` its own output
directory (its default `/tmp/dc-tests` is shared) and give the simulator its own ports (`SIM_PORT`, `SIM_VIEW_PORT`, `SIM_FIXTURE_PORT`).

## 2. The gates (all must pass before a commit that touches firmware)

| # | Gate | Exact command | Pass means |
|---|---|---|---|
| G1 | Host tests | `sh port/test/run.sh [OUTDIR]` | `all: N tests, 0 failed`. Observed: 265 (upstream 153 + ours 112): `test_forecast` 17, `test_http` 18, `test_pure` 17, `test_sg` 11, `test_slide_media` 10, `test_slide_policy` 11, `gen_table_test` 28 |
| G2 | Same under sanitizers | `SAN=address,undefined sh port/test/run.sh [OUTDIR]` | 264 observed (the sanitizer build ran one fewer `test_http` test than G1's 265); a sanitizer report aborts the test and shows as "NO UNITY SUMMARY" |
| G3 | Safety core | `cd port/test/safety && make && make cov && sh mutate.sh` | 1371 checks, 0 failed; 100 % lines (75/75) and branches (74/74); 157 mutants valid, 157 killed, 0 survived |
| G4 | Release build | `cd port && rm -f main/secrets.h && idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build` | 0 warnings in our files. IDF prints "smallest app partition is nearly full (2 % free space left)": expected at this size |
| G5 | Size cap | `stat -c %s port/build/deskclock.bin` | **at most 778,240** (observed 767,200 in Dec 2026; margin 11,040). The slot is 786,432 |
| G6 | sdkconfig identity | `cmp port/sdkconfig.defaults stage1/sdkconfig.defaults` and `cmp port/sdkconfig stage1/sdkconfig` | both silent. (`sdkconfig` is generated and gitignored; `stage1/sdkconfig` exists after building stage 1, or in the primary checkout) |
| G7 | Image header | `esptool.py image_info --version 2 port/build/deskclock.bin` | Chip ID 12 (ESP32-C2), flash DIO, 4 MB, 60m |
| G8 | Lint gate (d) | `scripts/lint.sh --no-upstream` (about a minute without a build: add `--no-build` if `port/build` is fresh) | all project checks `[PASS]` (see below). The report-only counts must not grow (`LINT-REPORT.md`) |
| G9 | Credentials and strings | `strings port/build/deskclock.bin \| grep -c -E "<your SSID>\|/home/"` | `0`. Never put your real SSID in a command that is logged or pasted |
| G10 | No flash reader, no erase | `nm port/build/deskclock.elf \| grep -c -w flash_get` | `0`. Use `-w`: a bare `grep flash_get` also matches IDF's `esp_flash_get_physical_size` and prints 1 (`LESSONS.md` L6). Gate (d) separately checks `nvs_flash_erase nvs_erase_all esp_ota_begin lfs_format lfs_file_write lfs_remove` |
| G11 | Simulator scenario | `cd sim && make && ./scenario.sh build/deskclock-sim <shots-dir>` | see section 2.2. Observed: exit 0, 24 `PASS`, 0 `FAIL` |
| G12 | Holiday shots | `sim/sg_shots.sh <shots-dir>` | 7 `sg-*.png` files look right (CNY, Puasa, Haji, Vesak, National, Deepavali, Labour) |
| G13 | Backup image | section 2.3 | as listed there |
| G14 | Tools | `python3 tools/test_tools.py` | `Ran 5 tests ... OK` |
| G15 | Whole-repo scan before sharing | `tools/export_release.sh <dir>` | all checks pass (`RELEASE.md`) |

Give `scenario.sh` and `sg_shots.sh` an explicit shots directory outside the repo: the default is `sim/shots/`, which is **tracked**, and a run
overwrites those files (and `scenario.log` embeds absolute paths: see `RELEASE.md`).

### 2.1 Lint gate (d), the checks that can fail the build

`scripts/lint.sh` runs clang-tidy (esp-clang 19 for firmware, host clang-tidy for sim and tests), cppcheck, gcc `-Wconversion` and pyflakes
as **report-only** counts, and these project checks as **gates** (any FAIL exits 1):

1. No `%ll %z %j %f %e %g` formats in firmware sources or the patched upstream.
2. `cmp port/sdkconfig stage1/sdkconfig`.
3. `port/sdkconfig.defaults` equals stage 1's.
4. No `nvs_flash_erase nvs_erase_all esp_ota_begin lfs_format lfs_file_write lfs_remove` in the release ELF.
5. No new static constructors (`_GLOBAL__sub_I_*`) compared with `scripts/global-ctors.allow` (10 today; adding one needs a reason).
6. No `/home/` and no string of a local `secrets.h` in the release `.bin`.

A missing tool is `SKIPPED`, not a failure, so install the tools (`DEV-SETUP.md`) or you test less than you think. Raw output goes to
`port/build/lint/`.

### 2.2 Reading a simulator scenario

`scenario.sh` runs the real upstream host program (`sim/hostbin`, release v1.3.2) in `sim/fakehome` against the simulator inside a
**loopback-only network namespace** (`unshare -rn`; the first lines print "unreachable" for an outside address, which is the point). It pairs,
sends events, checks weather against `sim/tools/fixture_server.py`, then runs the slideshow phase with generated pictures (never real photos).
Read the output:

- `shot NN: screen=... sessions=... busy=...` lines show what each screenshot (`NN-name.png`) should contain: open the PNGs.
- `PASS`/`FAIL` lines: the slideshow phase (shots 21-26) and the real-config check. A final FAIL about the real config means the script
  touched your real Claude settings: stop and investigate (it should hash them before and after, content only).
- "something already answers on 127.0.0.1:8080": another simulator is running; set `SIM_PORT`/`SIM_VIEW_PORT` or `pkill -x deskclock-sim`
  (exact name, not `-f`).
- Without `unshare -rn` the script falls back to "relying on 127.0.0.1-only addresses". Do not run it with a real weather key.

### 2.3 Backup image gates (`backup-fw/`)

```sh
cd backup-fw && rm -f main/secrets.h && idf.py build
esptool.py image_info --version 2 build/*.bin               # Chip ID 12, flash DIO, 4 MB, 60m
nm -u build/esp-idf/main/CMakeFiles/__idf_main.dir/main.c.obj | grep -E 'nvs_set|nvs_commit|nvs_erase|nvs_flash_erase'   # no output
cmp backup-fw/sdkconfig.defaults port/sdkconfig.defaults                                    # silent
```

Also: 0 warnings, size within the cap, credentials absent (same `strings` check). Only `esp_ota_set_boot_partition` may write (otadata).
Observed: image about 439 KB.

### 2.4 What a failure usually means

| Symptom | Likely cause |
|---|---|
| `apply.sh: ... .patch failed` | Upstream moved or a patch overlaps another. Check `git -C upstream log -1` against the pin; regenerate the patch against a fresh `apply.sh` copy |
| `gen_table: unknown holiday name` | New or renamed holiday in a CSV: add it to `NAMES` in `holidays/gen_table.py` |
| `DC_RELEASE: refusing to build ...` | `main/secrets.h` exists or a cached dev config: remove it and pass both `-DDC_RELEASE=ON -DDC_DEV_BUILD=OFF` |
| G6 fails | A change touched `sdkconfig.defaults` or a `CONFIG_` default drifted: revert it. This is not negotiable (`SAFETY.md`) |
| G5 over the cap | Measure what grew (`idf.py size-components`); see `ROADMAP.md` "flash headroom" |
| `COVERAGE < 100%` or a survived mutant | A new branch in `safety_core.c` has no test: add the check that pins it |
| `NO UNITY SUMMARY` | A test crashed or a sanitizer aborted it: run that binary directly in `<OUTDIR>` |
| Gate (d) printf check fails | A `%lld`, `%f`, `%zu`... in a format string (L1) |
| Gate (d) constructor check fails | A new static object with a constructor: make it constant-initialised or start it from `app_main` |
| Simulator shot looks wrong | Compare with the committed `sim/shots/*.png` and the shot list in `sim/README.md` |

## 3. Review practice

For every change that could affect safety (anything in section 4 of `SAFETY.md`, the web layer, a new endpoint, a new flash read), the
project used layered reviews. Repeat them:

1. **Self-checks:** the gates above. Never describe the unverified as verified.
2. **Blind review by a second reviewer** (a person or a different AI model, started with only the code and the rules, **not** the
   author's conclusions). Ask for brick paths, fail-open paths, races and secrets. A blind reviewer found the `/keep` problems (D4), the
   early `kept` state and the hand-over lifetimes. A second blind pass checks the fix.
3. **An independent external review.** Send merged findings plus three named risk areas and ask for at most five findings with
   file:line. Never send secrets, `.env*`, binaries, backups or `secrets.h`; the owner approves what is sent.
4. **Merge findings** into one list, fix with small commits (one concern each), re-run the gates, and record the rest in `ROADMAP.md`.
5. **Tell every reviewer the two facts every reviewer missed** (`LESSONS.md` L1, L2): newlib nano printf has no 64-bit/float formats, and the
   bootloader does not roll back on this clock.

## 4. The supervised on-device checklist (used for v0.5)

Done **by the owner, by hand**, with the clock on the owner's desk and a way to power-cycle it. Use placeholders: `<clock-ip>`,
`<your-token>` (the `token` field of `claude-clock`'s `config.json`). Never paste the token, the SSID or the IP into an issue.

Before: a private full-flash backup exists (`README.md` section 2). Run the host gates first. Install only a release build (G4-G10).

| # | Step | Expected |
|---|---|---|
| 1 | Revert to stock, then install `SDC2_deskclock_vX.Y.bin` on stock's page (or `tools/install.py`) | stock accepts it; about a minute later the new firmware shows its screen. (Reverting with `curl -X POST -H "X-Clock-Token: <your-token>" http://<clock-ip>/safety/revert` works if you hold the token) |
| 2 | Watch `curl http://<clock-ip>/safety/status` for the first 10 minutes | `running` is `app1`; `kept` false and `timer_ms_left` counting down; then once an IP, a served request and 60 s of uptime: `kept` true. Look at: `nvs` true, `wifi_err` 0, `sta_ip` set, `http_seen`, `reset_reason` (`poweron` after a cold start), `rtc_reset_count` 0, `free_heap`, `min_free_heap`, `fw_stack_free_min` (above about 5 KB), `paired` |
| 3 | Wrong token: `curl -X POST -H "X-Clock-Token: wrong" http://<clock-ip>/safety/revert` | HTTP **401**; the clock does not revert |
| 4 | Foreign origin: same request with `-H "Origin: http://evil.example"` | HTTP **403** |
| 5 | Rebinding host: `curl -H "Host: evil.example" http://<clock-ip>/status` | HTTP **403** (GET included) |
| 6 | Pair: `claude-clock setup --ip <clock-ip>` (type the 6-character code from the screen; never feed it blank) | token stored; hooks installed |
| 7 | `claude-clock status`, then `claude-clock say "hello" --for 30s` | status JSON; a green card appears on the clock |
| 8 | Weather: `claude-clock config --weather-key <key> --city <name>`; look at `/status` | `wx_code` and `fc_code` are 200; the info line rotates weather then up to five forecast days |
| 9 | Slideshow: `curl -X POST -H "X-Clock-Token: <your-token>" -d '{"idle":60}' http://<clock-ip>/api/slideshow`, then leave the clock alone for 60 s | after about a minute of quiet it plays the stock photos/GIFs for about a minute; a `say` message or a Claude event ends it at once; `min_free_heap` stays above about 40 KB (observed 44 KB during a GIF). The setting resets to 600 s after a reboot |
| 10 | Unplug hatch: power up and unplug within 10 s, twice; power up a third time | the clock starts **stock** and stays there |
| 11 | Reinstall the same build through stock | it comes back **kept** immediately (the `kept_sha` persisted) and pairs/weather work |
| 12 | Optional: kill the router's Wi-Fi for a minute | `DeskClock-Rescue` appears; `GET http://192.168.4.1/safety/status` answers (reduced fields) and `/status` is refused. **Exercised on hardware 2026-12-10** (v0.7, supervised): the AP appeared after the network went away, the screen named `DeskClock-Rescue`, `/safety/status` answered and `/status` was refused, with `kept` true |
| 13 | **No host:** leave a clock that no computer has paired with (or has sent no events to since boot) running for over an hour, by day | it still shows the **clock face** with the weather card and the idle/holiday scene, not the sleeping mascot, and the `5h`/`7d` gauges are **absent**. After the night hour it still sleeps and dims. (Before `0013` it slept an hour after boot and stayed there) |
| 14 | **Lost lease** (hard to force; skip unless you can): make the router expire the clock's DHCP lease or move it to another subnet without dropping the association | about three minutes later `DeskClock-Rescue` appears (120 s for IDF's IP-lost timer plus 60 s of `SC_AP_AFTER_S`). Before the `IP_EVENT_STA_LOST_IP` handler the clock latched "online" and the AP never came |
| 15 | **One NTP name unresolvable** (optional): point the router's DNS for `pool.ntp.org` at nothing (do **not** block UDP/123 -- see below), then boot a clock with no computer attached | it still reaches a time within a few minutes: the single SNTP slot rotates to `time.google.com`, then `time.cloudflare.com`, every 120 s while undated. Before this it stayed on "syncing..." for ever. **Blocking UDP/123 is NOT covered** and will still strand the clock: all three names are NTP on that port |
| 16 | **Setup screen** (**not yet exercised on hardware**): use a clock that cannot reach its network (router off, or a network name it has never seen) and wait over 60 s | the screen shows the rescue network name `DeskClock-Rescue`, the address `192.168.4.1` and a 6-character code. Check against patch `0006` that both screen states (needs setting up / lost its network) look right |
| 17 | **Form** (**not yet exercised on hardware**): join `DeskClock-Rescue` from a phone or laptop; `curl -i http://192.168.4.1/setup` | HTTP 200 with the HTML form (network name, password, code) |
| 18 | **Wrong code** (**not yet exercised on hardware**): `curl -i -d "ssid=x&pass=y&code=zzzzzz" http://192.168.4.1/setup/save` (a code that is not the one on the screen, and a throwaway network name) | HTTP **403**, `wrong code`; nothing is stored and the clock does not move |
| 19a | **Other methods** (**not yet exercised on hardware**): from the AP, `curl -i -X PUT http://192.168.4.1/setup/x` | **405**. `sc_ap_allows` admits the route for every method, so anything but GET/POST must stop in httpd's task rather than reach the firmware task's request slot |
| 19b | **Code re-roll** (**not yet exercised on hardware**): submit a wrong code five times, then look at the screen | the 6-character code has changed. It is re-rolled after five wrong submissions so it cannot be ground down while the AP is up |
| 19 | **Right code** (**not yet exercised on hardware**): submit the real network and the code from the screen (the form, or `curl` with `--data-urlencode`) | HTTP 200 "Saved"; a moment later the clock joins, `sta_ip` is set in `/safety/status`, the screen leaves setup, `DeskClock-Rescue` goes away after its 60 s. Then power-cycle: it must still join (the saved network wins over stock's at boot). Also try a **wrong password**: it should get no IP and bring `DeskClock-Rescue` back after about a minute, with a new code |

Do not paste the real network name, password or code anywhere that is logged.

Stop and revert at the first surprise. A supervised test of a new build should never be run while nobody can reach the power plug.

## 5. Where tests live

| Dir | Tests |
|---|---|
| `port/test/safety/` | `safety_core.c` (native, coverage, mutation) |
| `port/test/test_pure/` | `dc_pure.cpp`: TZ rewrite, Host/Origin, constant-time compare, slot transitions, reset table, NVS store, parse_num (built with `DC_DEV_BUILD`) |
| `port/test/test_forecast/` | forecast aggregation, info-line cards, `fmt2` against an 80-bit oracle on about 400k values |
| `port/test/test_http/` | HTTP client against a scripted local server (Content-Length, chunked in 7-byte pieces, cut-off bodies, caps, refused connections, timeouts) and the streaming loop's heap high-water mark |
| `port/test/test_sg/`, `gen_table_test.py` | holiday scenes and the table generator |
| `port/test/test_slide_policy/`, `test_slide_media/` | slideshow policy; a generated LittleFS image, the read-only block device, decoders, fuzzing of every fixture and of the image |
| upstream's `upstream/firmware/test/` | 153 tests, built from a patched copy of the checkout (apply.sh copies `test/`; `0015-tests-english-only.patch` turns the Ukrainian expectations into English ones, no test removed) against the patched sources (needs the checkout) |
| `tools/test_tools.py` | `backup.py` and `install.py` against a fake clock on localhost |

Slideshow fixtures are generated by `port/test/slide_fixtures/mkimg.sh` (ImageMagick, `gcc`); `run.sh` skips them if `convert` is missing,
so install ImageMagick or `test_slide_media` tests less. (`slide_fixtures/` and `slide_mklfs.c` are the generators; no real photos are in the repo.)
