# Changelog

Firmware versions are `FW_VERSION` in `port/main/CMakeLists.txt` and `VER` in `port/main/main.c`. The app descriptor stays "0.1" on purpose (sdkconfig must equal stage 1's).

## 0.12
- **Invisible and direction-changing characters are dropped from the network list.** The list is rendered beside a password
  field, so a neighbour could broadcast a name pixel-identical to the real one -- the same text plus a zero-width space --
  have it sort first on signal, and collect the handshake when the right password was typed into the wrong network. U+00A0,
  U+200B-200F, U+202A-202E, U+2066-2069 and U+FEFF are now rejected by `ssid_ok`. This is no stronger than the protection
  against a plain same-name evil twin, which nothing can give; it closes the case where the two names are indistinguishable
  rather than merely identical. A genuine network containing one of these can still be typed into the name field by hand.

## 0.11
- **The boot screen shows the clock's address.** This port has no mDNS, so `claude-clock.local` never resolves and the IP
  address is the only handle the host tool has. When the router moved the clock, every Claude Code hook kept posting to the
  old address: the clock stayed online and kept its time, weather and scenes, and simply never showed a session again, with
  no error anywhere except `claude-clock status`. That happened on the author's own clock and went unnoticed for a day. The
  Wi-Fi row of the boot screen now reads the address instead of `joining...` once the station has one. It is drawn outside
  `drawBoot`'s draw-once block: the first frame is painted before the station has joined, so a one-shot draw showed
  `joining...` for the whole boot -- caught in review, not by the simulator, whose `WiFi.status()` is fixed per process.
  The boot screen is a short window (join to first NTP reply), so `docs/SETUP-GUIDE.md` names the router's device list as
  the dependable way and this as the quick one.
- **`docs/SETUP-GUIDE.md` section 13, "When things change"**: what the clock does and what to do when the Wi-Fi changes and
  when the clock's address changes. Review caught three false claims in the first draft: that a still-online clock shows a
  "Silent" card (it does not -- `Screen::MacSilent` needs Wi-Fi actually lost; a quiet clock just sleeps after an hour),
  that `claude-clock setup --ip` only changes the address (it is a full pairing run that re-asks for the screen code and
  drops a saved weather key), and the screen's WPA3 wording.
- **mDNS was measured and rejected.** `espressif/mdns` builds and works but costs **32,496 bytes** -- 761,808 to 794,304,
  past the 778,240 cap and past the 786,432 app slot itself. It cannot be tuned down without editing `sdkconfig`, which
  hard rule 1 forbids. The only clean 32 KB elsewhere is the photo slideshow (GIF + JPEG + LittleFS + policy), and trading
  a feature for one less manual step was not worth it.
- **An exhausted scan no longer leaves the dropdown on "Searching..."** -- after four failed fetches it says so.

## 0.10
- **The network list is a dropdown, above the name field.** v0.9 rendered it as buttons, but left the container where
  the `<datalist>` had been -- at the very bottom of the page, below the Connect button. A datalist's position does not
  matter because it is invisible; a visible list's does. It is now a native `<select>` directly above the field, which is
  the shape people expect and which every phone renders without help. Choosing a network fills the name and moves the
  cursor to the password. Entries show a lock marker and signal strength. Upstream's `portal.cpp` has had this layout all
  along -- the list above the form, a retry while the radio is busy, an explicit "none found, type it yourself" -- but it
  is excluded from this build because it needs the Arduino web server, and rather than copy its page I wrote a worse one.
- **The setup page is no longer cacheable.** Every clock serves a different page at the same address, `192.168.4.1`, so a
  phone that has set up one clock would serve its cached copy for the next. `Cache-Control: no-store`, as the scan
  endpoint already had.
- **An empty scan retries** up to four times rather than showing an empty list once.

## 0.9
- **The setup screen pointed at an address that returns 403.** The page is served at `/setup`, but the screen told people
  to open `192.168.4.1`, which `sc_ap_allows` refuses from the AP -- so a recipient's first action would have produced
  "forbidden". Found by a person on real hardware typing what the screen said; the simulator cannot catch it, because it
  does not serve that route at all. The screen now reads `192.168.4.1/setup`, which still fits the line. A redirect from
  `/` was considered and rejected: it would mean changing `sc_ap_allows`, the one function with 100% branch coverage and a
  mutation gate, days before these clocks are given away.
- **The network list was invisible on phones.** `GET /setup/scan` returned good data, but it was offered through a
  `<datalist>`, which mobile browsers do not surface on tap and barely surface on typing -- 5,536 bytes of scan that
  nobody could reach. It is now a plain list of tappable buttons under the field, built with `textContent` rather than
  HTML so an SSID (attacker-controlled text, rendered next to a password field) cannot inject anything. The free-text
  input stays, for hidden networks.

## 0.8
- **The pairing screen shows the command to run; the boot screen stops showing the network name** (patch `0023`). The pairing screen's
  bottom line said `claude-clock.local · <ip>`, but mDNS is a stub in this port so that name never resolves, and the reader is about to
  type a command they would otherwise have to construct. It now shows `claude-clock setup` / `--ip <the clock's address>`. Two lines, not
  one: a simulator screenshot at the widest possible address (15 characters) showed one line clipped at the screen edge. The boot screen
  printed `net.ssid`, i.e. a clock provisioned over a throwaway network and then given away displayed the provisioner's network name in
  someone else's house; it now says `joining...`. Seen in simulator screenshots only, not on hardware.
- **The setup page lists nearby networks** (`GET /setup/scan`; `main.c`, `web_idf.cpp`, `main_api.h`; **+5,536 B**, image 755,424 ->
  760,960, headroom 22,816 -> 17,280). The page fetches the list and offers it as a `<datalist>` on the network-name input; the
  input stays free text, so a hidden or missing network can still be typed. The scan runs in `main.c` (`dc_wifi_scan_json`; `esp_wifi.h`
  cannot be included in `web_idf.cpp`): blocking but bounded (13 channels x 60 ms active), so `/safety/revert` stays answerable.
  At most 12 networks, strongest first, one per SSID, hidden/empty dropped. SSIDs are attacker-controlled text beside a password
  field: only printable UTF-8 is kept (controls, C1, overlongs, surrogates dropped) and `"` and `\` are escaped. While a connect is in
  flight `esp_wifi_scan_start` fails with `ESP_ERR_WIFI_STATE`; the previous list (or `[]`) is returned with 200. Buffers are file-scope
  statics. No NVS writes, no upstream patch needed.
- **Default timezone is Singapore, and the device token survives a lost settings record** (patch `0022`, +544 B).
  `TZ_DEFAULT` was Europe/Kyiv, used whenever the stored `tz` is empty: a gift clock that ever lost its record ran six
  hours behind, slept 05:00-13:00 local and sat at full brightness all night. It is now `SGT-8` -- chosen over `<+08>-8`
  because it carries no quoted zone name, so it never depends on the `dc_tz_rewrite` path and reads the same on glibc (the
  simulator) and newlib (the device). **This changes any fielded clock whose `tz` is empty, deliberately.**
  Worse than the wrong time: `deviceBegin()` minted a NEW token whenever the record had none, so a lost record silently and
  permanently locked out the paired computer -- and `/safety/revert` needs that token, so the clock lost its remote escape
  at the same moment. Two optional hooks now keep a second copy of the token in our own `deskclock` NVS namespace: a record
  with no token takes the copy back if it is valid, one is minted only when neither has one, and the copy is then kept in
  step. With NVS unavailable the clock behaves exactly as before. A clock that lost its record *before* this image has
  already lost its old token; there is nothing to restore.
- **No more air-raid alerts** (patch `0020`). With a `region` set, the clock fetched `http://ubilling.net.ua/aerialalerts/` every 30 s: about
  2,880 requests a day to a Ukrainian server from a Singapore living room, for a feature the README already called not useful here.
  Removed: the fetch and its schedule, the alert parsing, the alert cards and their threat / partial levels, the `" область"` shortening, the
  `region` / `atok` handlers in `api.cpp`, and the alert section of the settings page together with its oblast array (the page's script
  still parses). `settings.cpp` / `device.cpp` keep the two fields, so an existing settings record loads unchanged; the "alert" scene rows stay
  (they can never trigger) so scene indices do not move. `test_info` 24 -> 15: nine tests covered only alerts (listed in the patch header);
  two others were reworked, not deleted. Host tests 306 -> 297, 0 failed. Gate d7's Cyrillic count 70 -> 17 (only holiday captions left).
- **Calibrated for Singapore** (patch `0021`). The clock stage always shows the summer scenery (grass, a small sun, a butterfly): upstream's
  autumn, spring and winter branches are gone, and with them the Chinese New Year lanterns no longer sit on snowdrifts. The ice-cream "hot"
  scene needs 33 °C instead of 28 °C (28 is an ordinary Singapore day). `test_info`'s Hot assertion moved from 31 to 33 °C; no test deleted.
  Together with 0020: image 762,736 -> 754,864 B (**-7,872 B**), headroom 15,504 -> 23,376.
- **Ukrainian national holidays no longer fire on Singapore clocks** (patches `0018`, `0019`; **-6,032 B**, image 768,768 ->
  762,736, headroom 15,504). Fourteen `SceneKind::Holiday` scenes were gated on date alone with no region check, and
  `i18n.cpp`'s `CAPS` rendered them in English -- so a Singapore recipient would have seen a confident, legible "Unity Day"
  on 22 January and "Independence Day" on 24 August, two weeks after the clock's own `sg-national` card for Singapore's
  National Day. Removed with their predicates, draw functions and now-orphaned sprite and palette data (including `K_UB` and
  `K_UY`, Ukrainian flag blue and yellow): unity, march8, cosmos, vyshyvanka, kyiv, constitution, flag-day, independence,
  sept1, defenders, nicholas, **easter** (it computed ORTHODOX Easter -- in 2027 it would have fired on 2 May against
  Western Easter on 28 March, and Singapore's public holiday is Good Friday), clock-birthday and programmers.
  Kept: april1, pi, may4, valentine, halloween, cat-day, birthday, mothers (second Sunday of May, which Singapore shares)
  and all seven `sg-*` scenes. The everyday idle animations were never in scope.
  **Favourites:** the `anim` setting stores favourites as a bitmask over scene table POSITION, so removing rows shifts them.
  The owner confirmed no favourites are starred on any of his four clocks, so no index stability was needed -- re-check
  before shipping to a clock that has them.
  Tests were amended, not deleted: 306 before and after. Upstream's assertions were substituted with surviving scenes
  (`sg-national` for a fixed date, `mothers` for a floating weekday rule, `sg-vesak` for the generated table, `pi`,
  `halloween`), and our own collision test was rewritten -- the 2024 Deepavali/Halloween clash cannot be used because the
  generated table starts at 2026, so it now uses a configurable birthday landing on a holiday. Gate d7's Cyrillic count
  tightened from 96 to 70.
- **The clock says why a join failed** (+368 B). A typo, a WPA3-only router and a 5 GHz-only one were all the same thing on
  screen -- silence -- so the obvious response was to retry the same wrong thing. `WIFI_EVENT_STA_DISCONNECTED` carries a
  reason that was being discarded; it is now mapped and shown on the setup screen: "Network not found",
  "That network needs WPA3", "Wrong password?", "Could not join". The password case is worded as a question because it is a
  judgement -- a weak signal produces the same codes. `WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY` is the valuable one:
  WPA3-only is the network this build genuinely cannot join (no SAE in the frozen sdkconfig, hard rule 1), and saying so
  saves someone an evening of retyping a correct password. New seam `dcJoinFail()` per target, with `SIM_JOIN_FAIL=<0..4>`
  so each message can be screenshot.
- **Setup-page fixes from an adversarial review** (+640 B). Six defects, the first a regression introduced with the route:
  - `sc_ap_allows` admits `SC_ROUTE_SETUP` for **every** method while `wild()` intercepted only GET and POST, so `PUT`/`DELETE`
    on `/setup/*` from the open AP fell through to the firmware task -- taking its single request slot and a 5 s wait, where
    before the route existed it was a 403. Anything but GET/POST is now 405, answered in httpd's own task.
  - The credentials were two NVS items, so a failure or power cut between them could leave an SSID stored with the wrong
    password, which then beat a working network at every boot. They are now **one** item (`ssid` NUL `pass`), which NVS
    replaces atomically, and a failed store no longer prevents the clock joining now.
  - **A stored network no longer wins for ever.** `retry_cb` alternates between the page's network and stock's on every
    retry, so one typo -- or an old page-set network that outlived the one its owner later put in stock -- cannot strand a
    clock whose owner cannot visit it. Stock's remains the permanent fallback.
  - The apply was one-shot: `esp_wifi_set_config` returns `ESP_ERR_WIFI_STATE` while a connect is in flight, which is exactly
    the state a clock in setup mode is in, and the pending flag had already been cleared -- the page said "Saved" and the
    clock stayed on the old network until a reboot. It now retries once a second until the radio accepts it.
  - The code could be guessed without limit and never changed while the AP stayed up (31^6, about 2^29.7). It is re-rolled
    after five wrong submissions.
  - The SSID field gains `autocapitalize="none"` / `autocorrect="off"`: phone keyboards capitalise, and SSIDs are case
    sensitive. The password wipes are documented as intent rather than guarantee -- the compiler removes them as dead stores.
- **The setup screen tells the person what to do** (patch `0006` rewritten, +608 B). It shows the rescue AP's name,
  `192.168.4.1` and the 6-character code that authorises the setup page -- without the code on screen that page cannot be
  used at all, so this is what makes the feature usable rather than decoration. Driven by `dcSetupApUp()`, the REAL AP (up
  after 60 s without an IP), not upstream's `net.apOn`, which needs five failed joins (~150 s) and would have left the access
  point advertised by nothing for a minute and a half. Two states from a per-boot flag: never online this boot = "SET UP
  WI-FI"; was online = "WI-FI LOST, trying to reconnect", so a router rebooting at 3 am does not shout setup instructions at
  someone. The address gets its own line in the larger font: at the small font the dots crowd and `192.168.4.1` reads as
  `192.168. 4.1`, which is a poor way to lose someone who has to type it. The unplug hatch stays, dim, at the bottom, and
  with its timing ("3 unplugs, 10 s apart = original") -- without the timing it is both useless as an instruction and an
  invitation to keep unplugging. New backend seam `dcSetupApUp()` / `dcSetupCode()`, per target like `WiFi.status()`, plus
  simulator knobs `SIM_OFFLINE` and `SIM_SETUP_AP` so the state can be screenshot at all (the simulator was hardwired online).
- **Wi-Fi setup page on the rescue AP.** A clock that has never had a network, or whose network changed, now puts up
  `DeskClock-Rescue` as before and serves a form at `http://192.168.4.1/setup`: network name, password, and the 6-character
  code shown on the clock's screen. `POST /setup/save` stores the credentials in our own NVS namespace and the clock joins a
  moment later. No computer, no firmware upload, no terminal. This is the whole point for a clock given to someone whose
  Wi-Fi password its owner does not have.
  - **Authorisation is the screen code, not the network.** The AP is open, so being on it proves nothing; `sc_ap_allows` only
    ever *restricts* AP clients and cannot protect a route. The code is made fresh from `esp_random()` each time the AP comes
    up, exists only while it is up, and the compare is constant time. With the AP down `dc_setup_code()` is `""`, which can
    never match, so the save route is dead whenever the clock does not need setting up.
  - **Served by httpd's own task**, beside `/safety/*`, not handed to the firmware task: this page exists for a clock in a
    bad state, which is exactly when the firmware task may be unhealthy, and routing it through the request slot would give
    it the firmware's 5 s timeout and its 503 "busy" behaviour.
  - **Stored in httpd's task, applied in the firmware task** (`dc_wifi_apply_tick`), never in `tick_cb`: that tick is the
    safety net's heartbeat and must not wait on the radio or lwIP. Applying a turn later also gets the reply onto the wire
    before the softAP follows the station to another channel and drops the phone.
  - A network set here wins over stock's at boot. A wrong one is not a trap: no IP brings the rescue AP back and the
    recipient tries again. Only our own `deskclock` namespace is written (hard rule 4).
  - New pure, host-tested helpers in `dc_pure.cpp`: `dc_setup_code_make`, `dc_setup_code_ok`, `dc_form_field`. The form
    parser is fed by an unauthenticated peer, so it allocates nothing, never truncates a credential silently, rejects a
    decoded NUL, and is covered under ASan/UBSan. +4,096 bytes; 6,880 left under the cap.
- `SC_ROUTE_SETUP`: an AP client may now also reach `/setup` and `/setup/...`. Until this, a client on the rescue AP could reach
  only `/safety/status` and `/safety/revert`, so a Wi-Fi setup page could not be served there at all -- and that AP is the only
  way to give a network to a clock that has none. The route carries its own authorisation (a code shown on the clock's screen),
  checked in the handler, not in `sc_ap_allows`: that function only ever restricts AP clients, so it cannot be used to protect
  anything. No handler answers these paths yet, so the clock's behaviour is unchanged (404 either way).
- An unreachable NTP server no longer strands a clock with no computer on the boot screen. `t.synced` is `tm_year >= 120` and
  upstream picks `Screen::Boot` ahead of everything else while it is false; without a host program SNTP is the only source of
  time, and the port's `configTime` keeps `server1` and discards `server2`, so there was exactly one server. On a network that
  blocks UDP/123 or hijacks DNS for that host the clock showed "syncing..." for ever: no time, no weather card, no scenes.
  `CONFIG_LWIP_SNTP_MAX_SERVERS` is 1 and frozen with `sdkconfig.defaults`, so a second slot is not available; instead
  `dc_ntp_tick()` rotates the one slot between `pool.ntp.org`, `time.google.com` and `time.cloudflare.com` every 120 s while
  the clock has no date, and does nothing at all once it has one. **This covers DNS failing or being hijacked for one name,
  and one provider being unreachable. It does not cover a network that blocks outbound UDP/123**: all three are NTP on that
  port, so rotation cannot help, and a non-NTP source (an HTTP `Date` header) would be needed. No hard-coded IP address. It is called from the firmware
  task, never from `main.c`'s 1 Hz tick, because that tick is the safety net's heartbeat and must not wait on lwIP; it is
  driven by elapsed time rather than a call count, since the firmware loop runs far faster than once a second. +208 bytes.
- A lost DHCP lease no longer strands the clock. `main.c` registered only `IP_EVENT_STA_GOT_IP` (while `WIFI_EVENT` used
  `ESP_EVENT_ANY_ID`), so nothing ever cleared `s_got_ip` short of a disconnect. A station that keeps its association but loses
  its address -- a router rebooting onto a different subnet, or a failed renewal -- left the flag true for good: upstream never
  retried, the "No Wi-Fi" card never appeared, the clock was unreachable on the LAN, and `sc_tick` saw an IP so **the rescue AP
  could never come up**. The only way out was the unplug hatch. `IP_EVENT` is now registered with `ESP_EVENT_ANY_ID` and
  `IP_EVENT_STA_LOST_IP` clears the flag. `safety_core.c` is untouched; only the value of an input it already reads changes.
  Recovery takes about three minutes: `CONFIG_ESP_NETIF_IP_LOST_TIMER_INTERVAL` is 120 s and `SC_AP_AFTER_S` is 60, both frozen.
- A clock with no computer attached stays awake (patch `0013`). Upstream picks `Screen::Sleep` after an hour without an
  `/api/event` and drops to night brightness, and `lastEventMs_` is only ever written by a host program: a clock nobody pairs
  therefore showed the dim sleeping mascot permanently from one hour after setup, and `Screen::Clock` -- the only screen that
  draws the weather card and the idle/holiday scenes -- became unreachable. Upstream's own test asserts that behaviour
  ("test_day_stays_awake_until_an_hour_without_mac"), so the library keeps it by default and the port turns the new behaviour
  on at boot, the same shape as patch `0011`'s 12-hour default. A clock that has ever seen an event is unchanged: it follows
  that computer and sleeps when it is quiet. Night dimming is untouched. In the same patch, the 5h/7d gauges are skipped when
  there is no host, where they would otherwise paint a dim grey "0" with an empty bar on both sides of the clock forever.
  Simulator: `SIM_UPTIME_MS=<ms>` starts `millis()` there, so the one-hour window can be screenshot in seconds.
- Settings page is English only (patch `0012`). The browser page at `/` still carried a full Ukrainian translation table and two language
  controls, while D5 had removed the Ukrainian glyphs from the clock itself: picking "Українська" in the Screen section gave a garbled
  display with no obvious way back (`SETUP-GUIDE.md` listed it under "not working in this build"). Removed the `uk` table, the page's own
  EN/УКР toggle and the clock-language "Українська" radio. The page language is now fixed to `en` (it was sniffed from
  `navigator.language`, so a Ukrainian-locale browser indexed a table that no longer exists and white-screened the page), and the Screen
  section's radio lookup falls back to English instead of dereferencing null when a clock's stored language is `uk`. English text is
  byte-identical. The page drops 18,992 -> 15,630 bytes; the image drops 770,272 -> 766,912 bytes, leaving 11,328 under the cap.

## 0.7
- Backup image 0.2 (`SDC2_deskclock_backup_v0.2.bin`): fixes it never joining Wi-Fi (the saved SSID was wiped before the asynchronous STA_START
  event; now a `s_have_wifi` flag is tested); header comment no longer claims a bootloader rollback. `tools/backup.py` creates and checks `--out` before
  downloading, writes atomically, and on a failed validation no longer reverts by itself (exit 2). `tools/install.py` caps the size at
  778,240 B, requires HTTP 200 + "OK" for the upload, reads the app descriptor, and only says "Done" when the restarted clock identifies itself
  (else "uncertain", exit 3). Docs: unpaired-clock-on-new-Wi-Fi recovery path, weather card text, rollback wording.
- 12-hour clock mode, **the default**, switchable to 24 h (patch 0011): every face shows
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
