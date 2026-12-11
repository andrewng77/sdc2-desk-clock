# Provisioning more clocks (batch runbook)

Flash several SDC2 clocks in a row, from one computer, with the **same verified release**. This takes about 15 minutes per clock and
needs no pairing and no unplug test. The new owner pairs later from their own computer (see [SETUP-GUIDE.md](SETUP-GUIDE.md)).

All commands are run from the repo root. `<ip>` is the clock's address and `<label>` is a short name you choose, e.g. `clock2`.

## 0. Once, before the batch

- Build or download the release images and check their checksums: `SDC2_deskclock_vX.Y.bin` and `SDC2_deskclock_backup_vX.Y.bin`
  (see [RELEASE.md](RELEASE.md)).
- Create a private folder outside any git repo for the backups, e.g. `mkdir -p ~/clock-backups/` (`tools/backup.py` also creates the
  per-clock `--out` folder, e.g. `~/clock-backups/<label>/`, and refuses to start if it cannot write there). **The backups contain each
  clock's Wi-Fi password: never commit or share them.**

## 1. Per clock: the owner's part

1. Plug the clock in. Set up Wi-Fi **in the stock firmware**, using its own setup screen or QR code. Our firmware reads that saved Wi-Fi.
2. Note the IP address the stock screen shows (or find it in the router).

## 2. Per clock: checks and backup

1. **Is it the right model?**
   ```sh
   curl -s http://<ip>/version          # must print: SDC2 V1.2.x
   ```
   - No `/version` page, or the stock update page wants `SDP…` files: it is the **ESP8266** model. Use the original project's
     firmware instead and stop here.
   - Anything other than `SDC2 V1.2.x`: stop. It is untested.
2. **Back it up** (recommended; it is the only full copy of that clock's stock firmware):
   ```sh
   python3 tools/install.py --ip <ip> path/to/SDC2_deskclock_backup_vX.Y.bin      # installs the one-shot backup image
   python3 tools/backup.py --ip <ip> --out ~/clock-backups/<label>/              # downloads 4 MB, checks it, then reverts to stock
   ```
   Wait until `curl -s http://<ip>/version` prints `SDC2 V1.2.x` again. The backup image also returns to stock on its own after 10 minutes.

## 3. Per clock: install and verify

1. **Install the release:**
   ```sh
   python3 tools/install.py --ip <ip> path/to/SDC2_deskclock_vX.Y.bin
   ```
2. **Verify** (within the 10-minute trial):
   ```sh
   curl -s http://<ip>/safety/status    # expect: ver X.Y, running app1, other_valid true, wifi_err 0, kept false at first
   curl -s http://<ip>/status           # any served page counts towards "kept"
   ```
   After about 60 s, `/safety/status` must show `"kept":true`. If it doesn't within 10 minutes, the clock goes back to stock on its
   own. Don't retry blindly: read `wifi_err` and the Troubleshooting section in the README.
3. Check the screen: the clock face shows the time. It shows **Singapore time** (the default zone, patch `0022`) until the new owner pairs and sets theirs.
4. Optionally, a quick security check, which must print `401`:
   ```sh
   curl -s -o /dev/null -w '%{http_code}\n' -X POST -H 'X-Clock-Token: wrong' http://<ip>/safety/revert
   ```
5. Write down `<label>` → firmware version, date and backup file, and hand the clock over.

## 4. What the new owner does

Follow [SETUP-GUIDE.md](SETUP-GUIDE.md) from "Pair": `claude-clock setup --ip <their clock's ip>` sets their timezone, and their own
OpenWeather key enables weather. **Pair soon after receiving it:** until it is paired, the only way back to stock is the unplug hatch
(power it up 3 times, unplugging each time within 10 s).

Tell the new owner to **keep the `.bin`** they were given. An unpaired clock that is moved to a different Wi-Fi network cannot be
reverted over the network (the token is held by no one, and the clock cannot join the new network). The path is: unplug hatch, which
brings up stock; set up the new Wi-Fi in stock; upload the same `.bin` again (`tools/install.py` or stock's page); pair.

## 5. Optional: pre-configure, then hand over without your Wi-Fi password

This is what was done for the first batch of clocks. The new owner gets a clock that is already set to the right timezone and
weather, and your Wi-Fi password never leaves your house.

1. **Save the clock's factory weather key while it still runs stock** (before step 2). Every new clock seen so far ships with its own
   OpenWeather key in stock's settings, so nobody has to share theirs:
   ```sh
   curl -s http://<ip>/config | python3 -c 'import json,sys; print(json.load(sys.stdin)["weatherkey"])' > ~/clock-backups/<label>/owm.key
   ```
2. Do sections 2 and 3 (backup, install, verify).
3. **Pair it once, from a script, not from your own `claude-clock`.** Run `curl -X POST http://<ip>/api/pair/start`, read the 6-character
   code from the clock, then:
   ```sh
   curl -s -H 'Content-Type: application/json' -d '{"code":"<CODE>"}' http://<ip>/api/pair    # → {"token":"..."}; keep it private
   ```
4. **Set timezone and weather** with that token (example: Singapore):
   ```sh
   curl -s -H "X-Clock-Token: <token>" -H 'Content-Type: application/json' \
        -d '{"tz":"<+08>-8","owm":"<factory key>","loc":"1.29,103.85"}' http://<ip>/api/settings
   ```
   Check `curl -s http://<ip>/status`: `tz` is set, and `wx_code`/`fc_code` become 200 within a minute. 12-hour time is the default.
   Singapore holidays are built in.
5. **Hand over without your password.** Switch it to stock and give stock a fake Wi-Fi:
   ```sh
   curl -s -X POST -H "X-Clock-Token: <token>" http://<ip>/safety/revert         # wait until /version says SDC2 V1.2.x
   curl -s "http://<ip>/api/set?key=ssid&value=SETUP-YOUR-WIFI"
   curl -s "http://<ip>/api/set?key=password&value=not-your-password"
   ```
   Stock applies it at once, drops off your network and shows its Wi-Fi QR code. Your password in stock's settings is replaced. Our
   firmware, the timezone/weather settings and the token stay stored on the clock.
6. **The new owner** scans the QR code and sets up their Wi-Fi, uploads `SDC2_deskclock_vX.Y.bin` on stock's Firmware Update page (it
   comes back already "kept", with the timezone and weather set), and runs `claude-clock setup --ip <their ip>` (a new code appears).
   See "Your clock arrived pre-configured" at the top of [SETUP-GUIDE.md](SETUP-GUIDE.md).

Caveats: flash memory can physically keep old, deleted copies of data until that area is reused. They are not readable through any
page, only with the case open and a serial adapter. Change your Wi-Fi password afterwards if that matters to you. The backups you took
in section 2 still contain your password: keep them private.

## 6. Before you wrap it

For a clock that goes to someone else's house and that you cannot visit. Each item says what goes wrong if it is skipped.

- [ ] **Provision over a throwaway network** (a phone hotspot, or a guest SSID you rename afterwards). Installing needs the clock on a
  LAN (section 1), and our firmware reads stock's saved Wi-Fi at every boot (`port/main/main.c:317`). Otherwise your home SSID **and
  password** ship inside the gift, and if the recipient trips the unplug hatch, stock boots and shows them its web UI with those
  credentials in it. Section 5 step 5 is the other way to remove them.
  `python3 tools/set_wifi.py --ip <clock-ip>` does the move for you: it sends the clock back to stock, gives stock the new
  network, and leaves it ready for `install.py`. It prompts for the network name and password rather than taking them as
  arguments, so neither ends up in your shell history.
- [ ] **Pin the hotspot to 2.4 GHz** if the phone offers the choice. The clock has no 5 GHz radio, and a hotspot that quietly
  runs 5 GHz reports "network not found" on screen -- correct, and indistinguishable at a glance from a problem with the clock.
- [ ] **Clear our own stored network too, not just stock's.** The checklist item above removes stock's copy; a network saved
  through the setup page is written to our NVS (`deskclock`/`wifi`) and is tried *first* at every boot. If you ever used the
  setup page on this clock while testing, that network is still in it. Saving the throwaway network through the page overwrites it.
- [ ] **Check the rescue path on this unit before wrapping.** Switch the hotspot off for a minute: the screen should name
  `DeskClock-Rescue`, give `192.168.4.1/setup` and a code, and that page should load and list networks. This is the one path the
  recipient will actually need, it is the only one nobody can walk them through, and it is per-unit -- a clock whose AP does not
  come up is a brick in someone else's house.
- [ ] **Save the clock's factory OpenWeather key before installing** (the `/config` endpoint's `weatherkey`, section 5 step 1). Stock's
  `/config` is only served by the stock firmware, so it is easy to forget once ours is running. Without the key there is no weather at all.
- [ ] **Set their timezone and city.** If the settings record is ever lost, the default zone is Singapore (`SGT-8`, patch `0022`),
  so a clock outside Singapore shows odd local time until its zone is set again.
- [ ] **Set night hours and brightness before wrapping.** A bedroom clock at full brightness at 03:00 is the most likely reason it
  gets unplugged. Unplugging it repeatedly also trips the hatch.
- [ ] **Confirm the image is "kept"** (`"kept":true` in `/safety/status`, section 3 step 2). Otherwise the 10-minute trial timer reverts
  it to stock at their house.
- [ ] **Pair it once and keep the token.** An unpaired clock can only be reverted with the unplug hatch ([SAFETY.md](SAFETY.md)
  sections 1.2 and 1.4).
- [ ] **Ask the recipient for their router's make and band.** WPA3-only networks cannot work (`CONFIG_ESP_WIFI_ENABLE_WPA3_SAE=n` in
  the frozen `sdkconfig.defaults`, CLAUDE.md hard rule 1) and the clock is 2.4 GHz only. Better to know now than on Christmas Day.
- [ ] **Power-cycle after provisioning** and confirm the time, city and night hours survived. That shows the settings record really
  persisted. If it did not, they come back as the defaults at their house.
- [ ] **Ship it with a known-good power supply.** Every reset that is not a power-on reset counts towards the three-crash revert
  (`port/main/dc_pure.cpp:145`), so a weak adaptor's brownouts are a hazard. **Unverified:** whether this chip reports a brownout as a
  power-on reset has not been tested.

## Notes

- Several clocks can be online at once, as long as each has its own IP. Always run the `/version` or `/safety/status` check against
  the IP you are about to flash.
- Don't pair the clocks from the provisioning computer with your own `claude-clock` config: `claude-clock setup` replaces the single
  clock stored there. If you must, use a separate config dir (`CLOCK_CONFIG_DIR=/tmp/cc-<label> claude-clock …`).
