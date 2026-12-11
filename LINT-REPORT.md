# LINT-REPORT (branch `lint`, base `port` = 3012ddc)

Report only: no source was changed. Run `scripts/lint.sh` (about 2.5 min with the build, `--no-build --no-upstream` about 1 min). Raw output lands in `port/build/lint/`.

## Status (Dec 2026): this report is a snapshot, and its "Risky" section is out of date

The findings below were taken against base `port` = `3012ddc`. **All seven items ranked "Risky (worth fixing)" have since been
fixed** -- verified in the current tree:

| # | Was | Now |
|---|---|---|
| 1 | `wifi_config_t sc = { 0 }` initialises one union member | `memset(&sc, 0, sizeof sc)` / `&ac` (`main.c:365, 473, 478`) |
| 2 | httpd slot could go `IDLE` while the firmware task still ran | `ABANDONED` state in the `dc_slot_*` machine (`web_idf.cpp`, `dc_pure.cpp`) |
| 3 | token compared with `strcmp` (not constant time) | `dc_ct_equal` (`web_idf.cpp:50`) |
| 4 | `xTaskCreate(restart_task, ...)` result unchecked | falls back to `revert_and_restart()` (`main.c:248-250`) |
| 5 | Wi-Fi init return codes ignored | checked chain into `s_wifi_err`, shown in `/safety/status` (`main.c:465-480`) |
| 6 | `getString()` dropped a slice after an embedded NUL | `out.concat(t, n)` (`sim/shim/HttpClient.cpp:307`) |
| 7 | `begin()` accepted `http://host:80x/p` | port parse validates the terminator (`HttpClient.cpp:243-250`) |

**Current counts** (full `bash scripts/lint.sh`, Dec 2026): clang-tidy 96, cppcheck 24, gcc 75, pyflakes 1 -- against 69 / 2 / 75 / 1
below. The growth is in the report-only checks and predates this snapshot's successor commits; most of it arrived with the
hardening work that fixed items 1-7 (more code, and `performance-enum-size` / `concurrency-mt-unsafe` dominate). Gate (d) still
passes every check. **Regenerating this report is an open chore**; until then, read the "Risky" section as history, not as a
to-do list, and trust the gate rather than the counts.

Note for anyone re-running it: use `bash scripts/lint.sh`, not `sh` -- the script is bash and dash fails at line 101
("Bad substitution").

## Tools

| Tool | Version | Source |
|---|---|---|
| clang-tidy (firmware, cross-flags from `idf.py` compile_commands.json) | Espressif LLVM 19.1.2 | `idf_tools.py install esp-clang` |
| clang-tidy (host: sim, tests) | LLVM 23.1.6 | `uv tool install clang-tidy` (PyPI wheel) |
| cppcheck | 2.22.0 | `uv tool install cppcheck` (PyPI wheel, static build) |
| gcc (host `-Wall -Wextra -Wshadow -Wconversion ...`) and the IDF cross gcc | 13.x host, esp-14.2.0 cross | system / IDF |
| pyflakes | 4.1.0 | `uv tool install pyflakes` |

`idf.py clang-check` was tried and not used: it needs the `pyclang` plugin and rewrites `compile_commands.json` to a filtered one. `scripts/lint.sh` converts the gcc compile db to clang flags itself (riscv32 target, the gcc toolchain's newlib/libstdc++ headers, gcc-only flags dropped) and runs `idf.py reconfigure` first.

## Gate (d): all PASS

| Check | Result |
|---|---|
| no `%ll %z %j %f %e %g` format in firmware sources or patched upstream | PASS |
| `cmp port/sdkconfig stage1/sdkconfig` | PASS |
| `port/sdkconfig.defaults` == stage1's | PASS |
| no `nvs_flash_erase nvs_erase_all esp_ota_begin lfs_format lfs_file_write lfs_remove` in the release ELF | PASS |
| no new `_GLOBAL__sub_I_*` vs `scripts/global-ctors.allow` (10 present, all listed) | PASS |
| release `.bin` has no `/home/` and no string from a gitignored `secrets.h` (none exists in this checkout) | PASS |

The failing paths were exercised: removing `_GLOBAL__sub_I_tft` from the allow-list turns the gate to FAIL (exit 1); the format scanner flags `%5.2f`, `%lld`, `%zu` in literals and ignores `//` comments and `%%`/`%lu`.

## Counts (our code, unique file:line:check)

| Source | Findings |
|---|---|
| clang-tidy (firmware 30, host 39 more) | 69 (32 `performance-enum-size`, 27 `concurrency-mt-unsafe`, all in sim/tests except platform_idf.cpp:120) |
| cppcheck (after 10 justified suppressions in `scripts/cppcheck.suppress`) | 2 (both `UnionZeroInit`, main.c) |
| gcc warnings | 75 (66 `-Wconversion`: 60 are `scenes_sg.cpp`; 7 `-Wmissing-field-initializers` in a test; 1 `-Wsign-conversion` main.c:266) |
| pyflakes / compile | 1 (unused import) |
| Upstream, patched copy, summary only | 42 clang-tidy, 14 cppcheck (not triaged, not gated) |

`safety_core.c` and `tft_idf.cpp` are clean in every tool except cppcheck's cast-style notes on tft_idf.cpp (suppressed). Line numbers below are for `port` (3012ddc).

## Findings, ranked

Severity: real bug / risky / style / false positive.

### Risky (worth fixing)

1. **main.c:448 (also :349)** `wifi_config_t sc = { 0 };`, cppcheck `UnionZeroInit`, clang-tidy silent. `= {0}` initialises only the first union member (`ap`); `sta` is larger, so its tail (pmf_cfg, bssid_set, listen_interval, scan_method, sae_pwe_h2e, ...) is indeterminate in strict C. GCC 14 zeroes the whole object today; GCC 15 changed the default (`-fzero-init-padding-bits=standard`). A garbage `sta.*` field would stop the STA connecting. Fix: `memset(&sc, 0, sizeof sc);` (and `ac`).
2. **web_idf.cpp:256-262** (httpd handler, branch `st == RUNNING && answered`): after waiting up to 1 s for `done` it sets `state = IDLE; req_ = nullptr` unconditionally while the firmware task may still be inside the route handler. A new request can then clear/refill `args_`, `headers_`, `extra_` (std::map/string) while the firmware iterates them, and the old handler's late `xSemaphoreGive(done)` (line 192, state seen as RUNNING for the NEW request) can release the new request early. Narrow window, but it is a data race on heap containers; a crash there is caught by the WDT/crash counter. Fix: if `done` is not received in that 1 s, go to ABANDONED (not IDLE) and let handleClient() set IDLE, as the other branch does.
3. **web_idf.cpp:44** `!strcmp(t, deviceToken())` is not constant time. LAN-only and the token is long, so low; fix with a fixed-length XOR-accumulate compare.
4. **main.c:219** `xTaskCreate(restart_task, ...)` result unchecked: under low heap the response says `{"reverting":true}` but nothing reverts. Fix: if not `pdPASS`, call `revert_and_restart()` directly (it is what the 500 ms task does) or answer 500.
5. **main.c:435-454** `esp_netif_init`, `esp_wifi_init`, `esp_wifi_set_mode/config`, `esp_wifi_start` etc. ignore their return codes (`cert-err33-c` is switched off in `.clang-tidy`: thousands of snprintf hits). If `esp_wifi_init` fails, the rescue AP path (`start_ap`) silently cannot work. Design call: either `revert_and_restart()` on failure (3 crashes gets the stock firmware back) or log it.
6. **HttpClient.cpp:300-306** `getString()` does `out += t` on a C string: a NUL byte inside the 64-byte slice drops the rest of that slice. Not reachable with the weather JSON; fix `out.concat(t, n)` if String has it, else document.
7. **HttpClient.cpp:239-250** `begin()` accepts `http://host:80x/p` (strtol stops at `x`, path becomes `/x/p`). Harmless (wrong request) but validate `*pe` is `/`, `?`, `#` or NUL.

### Style / low

8. HttpClient.cpp:36 `Conn` owns an fd but has no deleted copy ctor/assignment (cppcheck `noCopyConstructor`): double close if ever copied. Add `Conn(const Conn&) = delete;`.
9. HttpClient.cpp:280, 287 `atoi`/`atol` (`cert-err34-c`): values are range-checked right after and newlib's atol saturates, so no bug; `strtol` would silence it.
10. HttpClient.cpp:219, 238, 279 `memcmp`/`strncmp` used as a boolean (`bugprone-suspicious-string-compare`): correct as written (`!`), but `== 0` reads better.
11. HttpClient.cpp:81 `(void *)uintptr_t(gen)` (`performance-no-int-to-ptr`): intended, passes a generation number through lwIP's `void *arg`.
12. tft_idf.cpp:123-125 CASET/RASET cache (`cx0..cy1`) is never invalidated: a second `panelInit()` (SWRESET) would skip a window command equal to the cached one. `panelInit` runs once at boot today (upstream panel.cpp:11); latent only.
13. platform_idf.cpp:218 `used[sec]` is updated before `nvs_commit`; a failed commit leaves RAM claiming a stored sector. Same pattern in flashEraseSector. Low; superseded by `DcStore` on `harden`.
14. platform_idf.cpp:120 `setenv/tzset` flagged `concurrency-mt-unsafe`: newlib takes its env lock; only the firmware task calls it. False positive in practice.
15. main.c:266 `httpd_resp_send_chunk(req, chunk, n)` size_t to ssize_t (`-Wsign-conversion`), n <= 512. Style.
16. gcc `-Wconversion`: 60 float/int narrowing in `port/sg/scenes_sg.cpp` (scene coordinates), 4 in tft_core.cpp:294, 3 more in sim files. Style; fix with explicit casts if the warning is ever promoted to a gate.
17. 32 `performance-enum-size`: shim enums (ESP8266WiFi.h, Arduino.h) and web_idf.cpp:52 `enum {IDLE..}`; the shim ones mirror Arduino types, the web_idf one could be `: uint8_t`. No RAM impact worth chasing.
18. web_idf.cpp:254, platform_idf.cpp:216 `readability-simplify-boolean-expr` (De Morgan): readability only.
19. WebServer.cpp:47, viewer.cpp:102, test_http/test_main.cpp:91: `bind()` on an unchecked `socket()` result (clang-analyzer): sim/tests only.
20. pyflakes: `port/test/gen_table_test.py:53` `re` imported but unused.

### False positives (suppressed or ignored, with reasons in the config files)

- main.c:350 `strcpy` (`clang-analyzer-security.insecureAPI.strcpy`): constant 16-byte string into a 32-byte field.
- scenes_sg.cpp:63 `bugprone-integer-division`: `sw / 2` is intended integer arithmetic.
- cppcheck `dangerousTypeCast` x8 (web_idf.cpp, tft_idf.cpp): documented ESP-IDF handle casts.
- cppcheck `uninitvar` tft_core.cpp:547 (`row[]` is filled before use), `uninitMemberVarNoCtor` Conn::buf / Route::method, `noCopyConstructor` / `noOperatorEq` on Conn and the sim WebServer, `publicAllocationError` WebServer.cpp:40.
- viewer.cpp:94 null `getenv` pass to `atoi`: guarded by the ternary.
- `cert-msc30/32` in test_forecast: a deterministic seed is what a test wants.
- clang-tidy Annex-K advice (`memcpy_s`, `snprintf_s`): newlib has none; disabled.

## What the concurrent `harden` branch already covers

`harden` (4 commits on top of `port`: 5f2fbd2 "harden /safety and the web layer (v0.4)", c86057c, bb12126, 64eae4c). Read with `git log`/`git show` only, nothing merged.

- Covered: `/safety/flash` only in developer builds and token always required (the old "paired AND settings saved" fail-open is gone); `parse_num`, TZ rewrite and the NVS sector store moved to `dc_pure.cpp` with ASan/UBSan host tests (touches items 13, 14 and the old `parse_num`); `max_open_sockets 4`; HttpClient honours `setTimeout()` (c86057c); `fetch_sg.py` input validation (64eae4c).
- Not covered (verified by grep in `harden`): item 1 (`wifi_config_t = {0}` still at main.c:361/466), item 2 (ABANDONED path unchanged, web_idf.cpp:289), item 3 (`strcmp` token compare, web_idf.cpp:49), item 4 (`xTaskCreate` unchecked, main.c:247), items 8-9 (Conn, atoi/atol).
- Unclear: item 20: `gen_table_test.py` imports differ on `harden` (no `re` in the first import line, a `importlib.util` import at line 61); re-run pyflakes after the merge.
- After merging `harden` re-run `scripts/lint.sh`: new files (`dc_pure.cpp`, the `test_pure` dir) are not in its scope lists yet; add them to `FW_SRC` / `TEST_SRC` and, for `dc_pure.cpp`, `CMakeLists` globbing.

## Gate wiring notes

- `port/sdkconfig` is gitignored: the gate needs a configured/built tree (lint.sh builds one). `stage1/sdkconfig` is also gitignored and is read from the primary checkout when absent in the worktree.
- `scripts/global-ctors.allow` records the 10 constructors present at 3012ddc; adding one needs a reason.
- The gate does NOT fail on (a)-(c); it prints the counts. Promote a check to a gate by adding a `gate FAIL` on its count once the backlog is cleared.

## Status on v0.5 (after `harden`, `slideshow`, `release-docs` and `lint` were merged and the risky items fixed)

- Items 1-7 are fixed: 1 (`memset` of both `wifi_config_t`), 2 (the answered-but-running path goes to ABANDONED; the transitions are `dc_slot_*` in `dc_pure.cpp` with host tests), 3 (`dc_ct_equal`), 4 (`xTaskCreate` checked: reverts synchronously when it fails), 5 (Wi-Fi bring-up results checked, `wifi_err` in `/safety/status`), 6 and 7 (HttpClient). Items 8-20 are untouched (style).
- `scripts/lint.sh` now also covers `dc_pure.cpp`, `slide_part_idf.cpp`, `port/slide/*.cpp`, `sim/shim/slide_part_sim.cpp`, `test_pure`, `test_slide_policy`, `test_slide_media`. Vendored `port/third_party` stays out of scope.
- Gate (d): all 7 checks PASS (the constructor allow-list is unchanged: 10 present).
- Counts with the wider scope: clang-tidy 93 (60 `performance-enum-size`, 29 `concurrency-mt-unsafe`), cppcheck 24 (23 `uninitMemberVarNoCtor`: 13 in `slideshow.cpp`, 2 `slide_policy.h`, 4 `DcStore` in `dc_pure.h` on purpose (no initialisers, so no `.init_array` entry), plus 1 `uninitdata` in `slide_fs.cpp:93` that is a false positive: `name[]`/`on[]` are read only below `n`, which is initialised), gcc 75, pyflakes 1. The two `UnionZeroInit` hits (item 1) are gone.
