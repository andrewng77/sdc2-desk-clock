# Safety

The clock has no serial port and **no bootloader rollback** (otadata is UNDEFINED, `DEVICE-FACTS.md`). A broken image can only be undone by
our own code, or by hand with a USB-serial adapter. This page is the contract. Read it before touching `main.c`, `safety_core.c`,
`web_idf.cpp`, `sdkconfig.defaults`, or anything that runs before `app_main`.

"Reverting" always means the same thing (`revert_and_restart`, `port/main/main.c:102-112`): zero the crash counter, point otadata at the
**other** app slot with `esp_ota_set_boot_partition` (skipped if the running image is `PENDING_VERIFY`, which never happens on this
clock), and restart. The other slot is stock. Nothing is erased.

## 1. The four safety nets

| # | Net | Trigger | Where | Tested natively | Proven on hardware |
|---|---|---|---|---|---|
| 1 | Crash counter | 3 resets in a row that are not power-on | `safety_core.c:17-33`, `main.c:403-409` | yes | 2026-12-04 (stage 0/1) |
| 2 | Trial / kept | A new image has 10 minutes to prove itself | `safety_core.c:56-64, 98-112`, `main.c:439-454` | yes | 2026-12-04 22:28 (timer), 2026-12-05 (kept) |
| 3 | `POST /safety/revert` | Request with the device token | `main.c:241-252`, `safety_core.c:114-118` | yes | 2026-12-04 (7 s round trip), 2026-12-05 |
| 4 | Unplug hatch | 3 power-ups, each cut within 10 s | `safety_core.c:35-54`, `main.c:421-437` | yes | 2026-12-05 13:57 |
| + | Rescue AP | No Wi-Fi for 60 s | `safety_core.c:78-93`, `main.c:362-378` | yes | **2026-12-10** (v0.7, supervised): AP appeared, the screen named it, `/safety/status` answered, `/status` was refused, `kept` true |

### 1.1 Crash counter

- **Rule.** A 12-byte record (`magic`, `count`, `check = ~count`) lives in plain `.noinit` DRAM (`main.c:49`; the C2 has no RTC memory, so
  `RTC_NOINIT_ATTR` would be a no-op that re-initialises it every boot: see `LESSONS.md`). At boot: valid record + non-power-on reset
  adds 1; power-on resets it to 0; an invalid record is treated as "0 on power-on, else 1". When the count reaches `SC_RESET_LIMIT` (3),
  store 0 and revert.
- **What counts as a crash:** every reset whose reason is not `ESP_RST_POWERON`: panic, task/interrupt/hardware WDT, brownout, software
  restart (`dc_rst_class`, `dc_pure.cpp:145`). So three software restarts in a row also revert.
- **When it clears:** on power-up; in `revert_and_restart`; and once a **kept** build has run `SC_CRASH_CLEAR_S` (600 s) without a reset, so rare
  crashes weeks apart never add up. A crash loop (restarts within 10 minutes) still reaches 3.
- **First in `app_main`**, and no static constructor may do I/O or allocate, because that code runs before it.
- **Tests:** `port/test/safety/test_safety.c`. **Hardware:** the counter survived resets and switched back to stock; it recovered the
  `%lld` crash on the first install (`LESSONS.md`).

### 1.2 Trial and "kept"

- **Rule.** The running image's ELF SHA-256 (32 bytes from the app descriptor) is compared with the NVS blob `kept_sha`. A mismatch means
  the image is on **trial**: a one-shot esp_timer reverts 10 minutes (`SC_TRIAL_US`) after every boot. If the timer cannot be created or
  started, revert immediately (`main.c:448-450`).
- **Becoming kept.** The 1 Hz tick writes `kept_sha` and stops the timer when all hold (`safety_core.c:102`): NVS works, the station has an IP,
  the **firmware task** has answered an HTTP request with a 2xx (`/safety/*`, 413 and 503 do not count), and uptime is at least 60 s
  (`SC_STABLE_S`, uptime, not time since IP). At most 3 write attempts (`SC_KEPT_TRIES`), one per tick.
- A kept build never times out. Its escapes are nets 1, 3 and 4. With no working NVS an image is never kept (always on the timer).
- Every new build has a new SHA, so every reinstall starts a fresh trial.
- **Tests:** native. **Hardware:** stage 1 returned to stock by itself 10 min 7 s after boot (2026-12-04 22:28:44 -> 22:38:51); v0.5 was kept and
  survived a reinstall (the `kept_sha` persisted, the reinstalled identical build was kept at once).

### 1.3 `POST /safety/revert`

- **Rule.** `X-Clock-Token` is **always** required. The token is created by the firmware on first boot (`deviceBegin()`) and given to a
  computer that types the 6-character code shown on the screen (`/api/pair`). The token is kept twice: in the settings record and as NVS blob `token` in our own namespace (patch `0022`,
  `dc_token_save` / `dc_token_load`). If the record is lost or unreadable, `deviceBegin()` restores the token from the NVS copy instead of
  making a new one, so a paired computer and `/safety/revert` keep working; only a clock with neither makes a new token (then both copies are
  written). With NVS unavailable the clock behaves as before. `deviceBegin()` still finishes before the server sets `tokenReady`, and
  `/safety/*` waits on nothing new. Until the firmware has loaded the token the answer is 503;
  a wrong or missing token is 401. While the rescue AP is up it is reachable through the AP (that is the point), still with the token. It also
  passes the Host/Origin guard (`ARCHITECTURE.md` section 3).
- The reply is sent first, then a task waits 500 ms and reverts. If that task cannot be created (low heap), the revert happens synchronously
  (`main.c:248-250`); the answer never says `reverting` without doing it.
- **A kept clock that was never paired has no token anybody holds**: only the unplug hatch can revert it. Pair right after installing.
  This is documented for users in `README.md` and was raised by the second review (`ROADMAP.md`: pairing over the rescue AP is not offered).
- **Hardware:** a revert took about 7 s from request to stock running; a wrong token returned 401 on 2026-12-05.

### 1.4 Unplug hatch

- **Rule.** Only on a **power-on** boot with working NVS (`sc_pwr_hatch_active`): increment NVS `pwr_boots` (a stored value of 3 or more starts
  again at 1) and commit. When the new value reaches `SC_PWR_LIMIT` (3), clear it and revert. The tick clears `pwr_boots` once
  uptime reaches `SC_PWR_CLEAR_S` (10 s). So: power up, unplug within 10 s, twice; power up a third time and the clock starts stock.
  (The original design was 5 power-ups within 20 s each; the owner changed it to 3 x 10 s, commit `56b7c87`.)
- If the NVS write fails, the hatch does **not** fire and the status shows 0 (it "fails open", a pinned quirk). The clear is attempted once.
- **Needs no network and no token.** It is the only way back for a kept, never-paired clock.
- **Hardware:** power-on detection on 2026-12-05 morning (`reset_reason` `poweron`, `pwr_boots` 1); the **full 3 x 10 s sequence** started
  stock on 2026-12-05 13:57. Reinstalling the same build afterwards came back kept at once.
- **Known cosmetic bug:** `/safety/status` `pwr_boots` is the boot-time value (`s_pwr` is set once, `main.c:429`) and never shows the
  clear at 10 s. See `ROADMAP.md`.

### 1.5 Rescue AP `DeskClock-Rescue`

- **Rule.** If the station has had no IP for exactly `SC_AP_AFTER_S` (60) ticks in a row, start an **open** AP (channel 1, 4 clients), for
  trial and kept builds alike. "No IP" is `s_got_ip`, which is cleared by `WIFI_EVENT_STA_DISCONNECTED` **and**, since Dec 2026, by
  `IP_EVENT_STA_LOST_IP`: before that handler existed a station that kept its association but lost its lease latched the flag true, so the
  AP could never come up and the unplug hatch was the only way back. IDF posts that event after
  `CONFIG_ESP_NETIF_IP_LOST_TIMER_INTERVAL` (120 s), so recovery from a lost lease takes about three minutes. When the station has held an IP for 60 ticks while the AP is up, stop it. It can start again after a later
  outage. `ap_started` is never cleared (`/safety/flash` of developer builds uses it).
- **What an AP client can do:** `GET /safety/status` (reduced fields: no network, project or heap data), `POST /safety/revert` with the
  token, and `/setup` and `/setup/...` (the Wi-Fi setup page, below). Everything else: 403 (`sc_ap_allows`, `web_idf.cpp:68`; the
  `SC_ROUTE_SETUP` term is `safety_core.c:130`, the path match `dc_route`, `dc_pure.cpp:118`). A client is recognised by its peer address in 192.168.4.0/24; an
  unknown peer counts as an AP client (fail closed). lwIP accepts any interface address on any interface, so the arrival side is not trusted.
- **The setup route carries its own authorisation.** The AP is open, so arriving through it proves nothing, and `sc_ap_allows` only ever
  *restricts* AP clients: it can say "not from the AP", never "this one is allowed". Admitting `/setup` there (`SC_ROUTE_SETUP`) means only
  that the AP rule does not block it. What protects `POST /setup/save` is a 6-character code, checked **in the handler** (`dc_setup_save`,
  `web_idf.cpp:369`, constant-time `dc_setup_code_ok`), not in `sc_ap_allows`. Treating the AP rule as the protection would leave the route
  open to anyone in radio range, and to the LAN, where that rule does not apply at all.
- **The code:** made from `esp_random()` each time the AP comes up (`start_ap`, `main.c:374`), shown on the clock's screen, cleared when the AP
  goes down (`stop_ap`, `main.c:427`). `dc_setup_code()` is `s_sc.ap_up ? code : ""` (`main.c:370`) and a submission must be exactly six
  characters, so with the AP down nothing can match: the save route is dead whenever the AP is not up. A wrong code is 403. (The AP lingers
  60 s after an IP returns, and the code is live for that time.)
- **Served from httpd's own task**, beside `/safety/*` (`web_idf.cpp:387-392`, ahead of the firmware-attached check), not through the request
  slot. It is for a clock in a bad state, so it must survive an unhealthy firmware task and not inherit that task's 5 s timeout or 503 "busy".
- **Storage:** only our own NVS namespace `deskclock` (keys `wifi_ssid`, `wifi_pass`, `main.c:398-399`); stock's namespaces are untouched (hard
  rule 4). httpd's task only stores; the firmware task applies it a turn later (`dc_wifi_apply_tick`, `main.c:411`, called from
  `port_main.cpp:23`), never from `tick_cb`, the safety net's heartbeat. A network saved here is read at boot in preference to stock's
  (`main.c:474-481`). A wrong password is not a trap: no IP for 60 s brings the AP back.
- **Not yet proven on a device** (`TESTING.md` steps 16-19). The logic is host-tested; the httpd glue is not simulated.
- The rescue AP is for "I changed my router" or "I was given a clock". It cannot pair: `/api/pair` is still blocked on it.
- If Wi-Fi is the problem and the image is kept, there is no automatic revert (`ROADMAP.md`). The unplug hatch is the way out.

## 2. How the nets are tested

| Layer | What | Command | Result at `a37eddf` (observed in this work) |
|---|---|---|---|
| Native tests | `safety_core.c` only, pure C99, no IDF includes, state passed in, under ASan/UBSan | `cd port/test/safety && make` | 1371 checks, 0 failed |
| Coverage | gcov line and branch, **100 % enforced** by the Makefile (it fails below) | `make cov` | 75/75 lines, 74/74 branches, every branch taken both ways |
| Mutation | `mutate.sh` applies one mutation at a time to a scratch copy of `safety_core.c/.h` (relational flips, `&&`/`\|\|`, +-1 on constants, true/false, deleting a statement, negating a condition, dropping `!`), rebuilds and runs the tests | `sh mutate.sh` | 157 valid mutants, 157 killed, 0 survived (19 did not compile and are excluded) |
| Host tests of the glue | token compare, Host/Origin guard, AP subnet, route, reset table, NVS store, slot transitions (`dc_pure.cpp`) | `sh port/test/run.sh` (`test_pure`) | 17 tests |
| Device | the supervised checklist in `TESTING.md` | by hand | all four nets proven, see the table above |

Ten quirks are **pinned on purpose** in the tests (they document current behaviour): e.g. a hatch write failure fails open; the rescue-AP
trigger is the exact value 60 (`==`); `SC_STABLE_S` counts uptime, not time since IP. If you change a constant or a comparison in
`safety_core.c`, the mutation run tells you which test no longer defends it. Keep coverage and the kill count at 100 %.

Not covered natively: the timer-creation failure path in `app_main` (`main.c:448-454`) and the ESP-IDF reset-reason constants (the
mapping itself is `dc_rst_class` in `dc_pure.cpp`, with a `static_assert` that the enum values did not change).

## 3. Rules that keep the nets working

From `CLAUDE.md`; they are not style:

1. `port/sdkconfig.defaults` stays byte-identical to `stage1/sdkconfig.defaults` (and the generated `sdkconfig` to stage 1's). It is the
   startup path proven on hardware.
2. No 64-bit or float printf anywhere; no static constructors that do I/O or allocate (gate (d) of `scripts/lint.sh` compares the
   constructors in the ELF with `scripts/global-ctors.allow`, 10 today).
3. Never write `app0`, stock NVS namespaces (we use only `deskclock`; `nvs.net80211` is `NVS_READONLY`), or stock's LittleFS. The release ELF
   must not link `nvs_flash_erase`, `nvs_erase_all`, `esp_ota_begin`, `lfs_format`, `lfs_file_write` or `lfs_remove` (gate (d)).
4. The crash counter stays first in `app_main`.
5. `POST /safety/revert` keeps requiring the token; `/safety/flash` exists in developer builds only.

## 4. Residual risk: a crash or hang before `app_main`

Everything the safety nets do starts in `app_main`. If the image crashes or hangs **before** it (IDF startup, a static constructor,
a bad sdkconfig, linker/heap setup, a corrupted flash image), the reset never reaches the counter, there is no HTTP server, and the
stock bootloader will load the same image again. **There is no automatic way out and no network way out.** The clock is bricked until
someone reflashes it over the serial port. This has not happened, and it is why rules 1 and 2 above exist.

What reduces the risk: identical sdkconfig to the proven stage 1; stock's own bootloader (not replaced by us); no I/O constructors; every
image is first run in the simulator and the host tests; the owner installs under supervision.

### Recovery procedure (needs opening the case)

You need: a **3.3 V** USB-to-serial adapter, the ability to solder or clip onto the chip's UART pads and the boot-mode strapping pin, and a
**private full-flash backup** taken earlier (`tools/backup.py`, `README.md` section 2). Everything below is *untested by us*: the case was
never opened, and which pads are exposed is unknown (ASSUMED). Consult Espressif's ESP32-C2 datasheet for the UART0 and strapping pins.

1. Check the backup: `python3 tools/backup.py --check <backup>.bin` and compare the `.sha256` file.
2. Open the case, connect the adapter (GND, TX, RX; **no** 5 V on the chip), hold the chip in download mode (strapping pin low) while powering up.
3. Restore the whole flash (the bootloader sits at 0x0):

   ```sh
   esptool.py --chip esp32c2 --port <serial-port> write_flash 0x0 <backup>.bin
   ```

   Do not erase the whole flash first unless the write fails; the backup restores every region, including stock's NVS (your Wi-Fi settings as
   they were) and photos.
4. Power-cycle. The clock boots stock. Re-install our image through stock's page.

**Keep the backup file private**: it contains the Wi-Fi password. Never post it, e-mail it or commit it (`.gitignore` blocks `*.bin`, the
`backup/` directory and `clock-backup-*`).

## 5. Why updates always go through stock

- There is no OTA updater in our image (`/update` answers 501; `claude-clock update` fails harmlessly). The one piece of code that would
  have to rewrite the running slot is exactly the code that could brick the clock.
- Stock's updater is proven, writes the slot it is **not** running from, and leaves the stock image in `app0` untouched.
- So the update procedure is: go back to stock (net 3, 4, or wait for the trial), upload `SDC2_deskclock_vX.Y.bin` on stock's page (or
  `tools/install.py`), and the new image starts a 10-minute trial.
- The same logic keeps the backup flow safe: `backup-fw/` is a read-only reader that only ever writes otadata, never confirms itself, and
  returns to stock after 10 minutes. Its safety is its own timer, crash counter and `/revert`, not a bootloader rollback (there is none).

## 6. Hardening of the web layer (v0.4/v0.5)

- `/safety/flash` (reads any flash range, token required, off once the rescue AP has been up) is compiled **only** into developer
  builds. The release build refuses to configure if `main/secrets.h` exists or `DC_DEV_BUILD` is on (`port/main/CMakeLists.txt`, `#error` in
  `main.c:32`).
- Token compare is constant time (`dc_ct_equal`, `dc_pure.cpp:85`).
- Host/Origin guard on every method (it covers `/setup` too); AP clients are limited as in 1.5.
- The slot hand-over can no longer release a newer request (`ARCHITECTURE.md` section 5).
- Wi-Fi bring-up errors are checked and shown as `wifi_err` in `/safety/status`.
- Plain HTTP only. Anyone on your LAN can see traffic; the token protects changes, not confidentiality.
