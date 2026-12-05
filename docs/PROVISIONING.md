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

## Notes

- Several clocks can be online at once, as long as each has its own IP. Always run the `/version` or `/safety/status` check against
  the IP you are about to flash.
- Don't pair the clocks from the provisioning computer with your own `claude-clock` config: `claude-clock setup` replaces the single
  clock stored there. If you must, use a separate config dir (`CLOCK_CONFIG_DIR=/tmp/cc-<label> claude-clock …`).
