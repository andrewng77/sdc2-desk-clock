# Setup guide (for users)

From the unboxed clock to a working Claude Code desk clock. No programming needed. Commands go in a terminal (macOS/Linux Terminal, or
Windows PowerShell). Replace `<clock-ip>` with your clock's address. **Never share your token, Wi-Fi name, Wi-Fi password or backup file.**

New to the project? This firmware is a port of [BolgarMaxym97/claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock)
to the ESP32-C2 revision of the clock. Use at your own risk: there are several ways back to the stock firmware (section 12).

## Your clock arrived pre-configured? (it shows a QR code)

If someone set the clock up for you and it shows stock's Wi-Fi QR code, you only need four steps:

1. Scan the QR code with your phone, choose **your Wi-Fi** and enter its password. The clock shows its IP address.
2. Download **`SDC2_deskclock_vX.Y.bin`** (the newest) from this project's [Releases](https://github.com/andrewng77/sdc2-desk-clock/releases).
3. Open `http://<clock-ip>/` in a browser, go to **Firmware Update (OTA)**, choose that file (**keep its name**) and start the update.
   After a minute it restarts into the desk clock, with the timezone and weather it was given already set.
4. Install `claude-clock` and pair (section 5): `claude-clock setup --ip <clock-ip>`, then type the code shown on the clock.

Everything else below is optional. To change the timezone or weather later, see sections 6 and 7.

## 1. Check your hardware

1. Plug the clock in with the stock firmware and let it join your Wi-Fi (section 2). Find its IP address in your router's device list.
2. Open `http://<clock-ip>/` in a browser: you should see the stock page. Then open `http://<clock-ip>/version`.
3. It must say **`SDC2 V1.2.x`** (for example `SDC2 V1.2.0`).
   - `SDP ...` means the older ESP8266 clock: use the [original project](https://github.com/BolgarMaxym97/claude-code-desk-clock) instead.
   - Anything else: stop. It has not been tested.

## 2. Set up Wi-Fi in the stock firmware first

This firmware has no Wi-Fi setup page. It **reads the network the stock firmware saved**. So do the stock setup first, while the clock still
runs stock, and make sure the clock joins your 2.4 GHz network. WPA2 works. **WPA3-only networks do not work.**

## 3. Optional but recommended: a backup

A full copy of the clock's flash lets an expert restore it. Do it once, before installing.

1. Download `SDC2_deskclock_backup_vX.bin` from the Releases page of `https://github.com/andrewng77/sdc2-desk-clock`.
2. Upload it on the stock page under **Firmware Update** (or `python3 tools/install.py --ip <clock-ip> SDC2_deskclock_backup_vX.bin`).
3. Run `python3 tools/backup.py --ip <clock-ip> --out ~/clock-backups/` (the folder is created if missing). It writes `clock-backup-....bin`
   and a `.sha256`, and checks the file.
4. If the check passes, the script sends the clock back to stock. If it fails, the clock is left on the backup image so you can retry; it
   returns to stock by itself within 10 minutes. (The bootloader does not do this: this clock has no rollback, our image's own timer does.)

The backup contains your Wi-Fi password: keep it private.

## 4. Install the firmware

1. Download `SDC2_deskclock_vX.Y.bin` from the Releases page. **Do not rename it** (stock only accepts names starting with `SDC2`).
2. On the stock page, **Firmware Update**, choose the file and upload. Or: `python3 tools/install.py --ip <clock-ip> SDC2_deskclock_vX.Y.bin`.
3. After about a minute the clock restarts with the new firmware.
4. The first 10 minutes are a trial: if it does not prove itself (an IP, a served request, 60 s of uptime) it returns to stock.
5. **Keep the `.bin` you installed** (the Releases page may change). If your clock is not yet paired and you later move it to a different
   Wi-Fi network, it cannot be reverted over the network (see section 12): you would need this same file again.

## 5. Install `claude-clock` and pair

`claude-clock` is the original project's program that sends Claude Code events to the clock. Download it from the
[original project's releases](https://github.com/BolgarMaxym97/claude-code-desk-clock/releases) (macOS, Linux, Windows).

```sh
claude-clock setup --ip <clock-ip>
```

The clock shows a 6-character code: type it in. `setup` backs up your Claude Code settings, adds hooks for 12 events and a statusline wrapper
(your own statusline keeps working), and sets the clock's timezone from your computer. Restart Claude Code. Use `--ip`: the clock has no
`claude-clock.local` name. Reserve the clock's IP in your router so it does not change.

**Pair right after installing.** A clock that was never paired has no token, and then the unplug hatch is its only way back to stock.

## 6. Time, faces and brightness

- **Timezone** is set automatically at setup. To change it: `claude-clock config --tz auto` (this computer's zone) or
  `claude-clock config --tz Asia/Singapore` (any IANA name).
- **Clock face:** `claude-clock config --face classic|minimal|pixel|segment|flip|terminal|binary`.
- **Sleep hours** (night screen): `claude-clock config --night 23-7`, or `--night off`.
- **Brightness** day/night in percent (5 to 100): `claude-clock config --brightness 80/20` (one number sets both).
- **12-hour or 24-hour clock:** the clock shows **12 hours with AM/PM by default** on every face (1-12, no leading zero; midnight is
  12:xx AM, noon 12:xx PM). The same goes for the top-bar time, the limit screen's "resets at", a meeting's start time and the rain hint
  ("rain 5pm"). Durations ("in 0:05", "5:28") are not affected. The original host program has no such setting, so use the clock's API
  (token required; the token is the `token` field in `~/.config/claude-clock/config.json`, on Windows `%APPDATA%\claude-clock\config.json`):

  ```sh
  curl -X POST -H "X-Clock-Token: <your-token>" -H "Content-Type: application/json" -d '{"h12":false}' http://<clock-ip>/api/clock   # 24 hours
  curl -X POST -H "X-Clock-Token: <your-token>" -H "Content-Type: application/json" -d '{"h12":true}' http://<clock-ip>/api/clock    # 12 hours again
  curl http://<clock-ip>/api/clock                                                               # {"h12":true}
  ```

  It applies at once and **survives a restart** (it is stored under our own key `h12` in our own NVS namespace, not in the original
  settings record, and written only when it changes). On a clock that has never stored it, or when storage is unavailable, it is 12-hour.
- Birthday animation: `claude-clock config --birthday 11-20` (`off` removes it).

(These commands were checked against the original project's `host/cmd/claude-clock` and the firmware's `/api/settings`, which this build
keeps. The English language is the only one: Ukrainian was removed.)

## 7. Weather and location

1. Get a free key at openweathermap.org. A new key can take **up to 2 hours** to start working.
2. `claude-clock config --weather-key <your-key>`
3. `claude-clock config --city "<city name>"` or `--city <lat,lon>` (for example `1.29,103.85`).

The info line then rotates: weather now (temperature and condition, then a second line with **feels-like** and **humidity**, for example
`feels +34° · 78%`; on days with a rain, snow or storm hint it reads `78% · rain 5pm`, in the clock's 12-hour or 24-hour style), then one
card per day for the next **5 days** (min/max and the worst condition), then the other cards. The weather card does not show wind.
`claude-clock config --weather-key off` turns weather off.

## 8. Photo slideshow

After **10 quiet minutes** on the clock face, the clock shows the photos and GIFs that are enabled in the **stock firmware's photo page**
for about a minute. Any Claude event, `say` message or alert ends it. It only reads; it never changes your photos.

- **Managing photos:** only the stock firmware can. Go back to stock (section 12), add or switch photos on stock's photo page, then install
  our firmware again (section 4). Only 240x240 baseline JPEG and simple GIF files play.
- **On/off and idle time** (token required; the token is the `token` field in `~/.config/claude-clock/config.json`, on Windows
  `%APPDATA%\claude-clock\config.json`):

  ```sh
  curl -H "Content-Type: application/json" -X POST -H "X-Clock-Token: <your-token>" -d '{"on":true,"idle":600}' http://<clock-ip>/api/slideshow
  curl -H "X-Clock-Token: <your-token>" http://<clock-ip>/api/slideshow
  ```

  `idle` is 5 to 86400 seconds; `"on":false` switches it off. **These settings go back to on / 10 minutes after the clock restarts.**

## 9. Holidays

Singapore public holidays show a scene on the day (Chinese New Year, Hari Raya Puasa and Haji, Vesak Day, National Day, Deepavali, Labour Day).
They are built into the firmware for 2026 and 2027, automatically. Later years need a newer firmware: a developer runs
`python3 holidays/fetch_sg.py` and rebuilds (`docs/RELEASE.md`).

## 10. The settings page and other commands

Open `http://<clock-ip>/` in a browser. Settings that the commands above control (timezone, weather key and place, night hours, brightness,
face, birthday, animations) are on that page, and a browser can pair with the code on the screen. **Not working in this build:** the Wi-Fi
setup section, the firmware update, Ukrainian, and the QR code. (Each control was not tested one by one; if something does nothing, use the
`claude-clock config` command.)

- `claude-clock say "Build done" "api · 4 min" --for 5m`: a message card on the clock (`say off` clears it).
- `claude-clock status`: address, firmware, current screen, weather, health.
- `claude-clock scene list` / `scene <name> --for 2h`: choose idle animations.

## 11. Uninstall the hooks

`claude-clock uninstall` removes the hooks and restores your own statusline.

## 12. Going back to stock (pick any one)

1. **Unplug hatch (no network, no token):** power up and unplug within 10 seconds, twice; power up a third time. Stock starts. Leave it plugged in.
2. **Over Wi-Fi:** `curl -X POST -H "X-Clock-Token: <your-token>" http://<clock-ip>/safety/revert`
3. **Rescue network:** with no Wi-Fi for 60 s the clock opens an open network `DeskClock-Rescue`. Join it and send the same request to
   `http://192.168.4.1/safety/revert` (token needed).

It also goes back by itself after 3 crash resets, or if a new image has not proven itself within 10 minutes.

**Unpaired clock moved to a different Wi-Fi:** `/safety/revert` needs the token, and an unpaired clock's token is held by no one; the
clock also cannot join the new network (it uses stock's saved Wi-Fi). Path: unplug hatch (option 1) to get to stock, set up the new
Wi-Fi in stock, then upload the same `.bin` again (section 4) and pair.

## 13. Troubleshooting

| Problem | What to do |
|---|---|
| Time is wrong | `claude-clock config --tz auto` (or `--tz <IANA name>`) |
| Weather says "waiting" or is missing | A new key can take 2 hours; check the key and the city name or `lat,lon` |
| `claude-clock setup` cannot find the clock | Use `--ip <clock-ip>`; same network, not a guest network |
| Works in Windows but not in WSL | WSL2's NAT hides your network: use `--ip`, or run `claude-clock` in Windows |
| Clock lost its address after a router restart | Reserve its IP in the router; `claude-clock setup --ip <new-ip>` |
| No Wi-Fi at all | 2.4 GHz and WPA2 only (not WPA3-only); check stock could join |
| Stock page rejects the file | Name must start with `SDC2` and end in `.bin` |
| Screen blank after the upload | Wait 2 minutes, then use the unplug hatch |
| "Too many wrong codes" | Unplug the clock, plug it in, run `claude-clock setup` again |
| `claude-clock update` fails | Expected; **never run it**. Updating = go back to stock, upload the new file |
