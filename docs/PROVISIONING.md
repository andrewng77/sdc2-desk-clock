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
3. Check the screen: the clock face shows the time. It will be **Kyiv time** until the new owner pairs; that is expected.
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

## Notes

- Several clocks can be online at once, as long as each has its own IP. Always run the `/version` or `/safety/status` check against
  the IP you are about to flash.
- Don't pair the clocks from the provisioning computer with your own `claude-clock` config: `claude-clock setup` replaces the single
  clock stored there. If you must, use a separate config dir (`CLOCK_CONFIG_DIR=/tmp/cc-<label> claude-clock …`).
