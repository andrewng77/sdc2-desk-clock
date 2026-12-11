# DeskClock for the JUZIPi "SD PRO" ESP32-C2 clock

Based on [BolgarMaxym97/claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock), ported to the ESP32-C2 revision of the clock.

**[Vibe coded] Unofficial desk clock firmware for the JUZIPi SD PRO (ESP32-C2 / SDC2).**

**New here? Start with the [setup guide](docs/SETUP-GUIDE.md).** Repository name: `sdc2-desk-clock` (`https://github.com/andrewng77/sdc2-desk-clock`).

A firmware that turns the newer **JUZIPi "SD PRO" smart weather clock** (ESP32-C2) into a Claude Code status clock. It shows what
Claude Code is doing, your usage limits, a mascot, the weather with a 5-day forecast, and Singapore public-holiday scenes.

It is a port of [claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock) by BolgarMaxym97. That project
supports the older ESP8266 clock. This one adds the ESP32-C2 clock.

> Unofficial fan project. Not affiliated with, endorsed by or supported by Anthropic, JUZIPi or the upstream author (BolgarMaxym97).
> "Claude" and "Claude Code" are trademarks of Anthropic, PBC. "JUZIPi" and "SD PRO" belong to their owners and are named only to
> say which clock this fits.

**Use at your own risk. No warranty.** This software is provided "AS IS", without warranty of any kind (see `LICENSE`). In plain
words: installing unofficial firmware can **brick your clock** (leave it unable to start) and will likely void any warranty. This
project has several ways back to the stock firmware (section 8), but if they all fail, the only recovery is to open the case and
reflash the chip with a 3.3 V USB-serial adapter soldered or clipped to its pads (`docs/SAFETY.md`). That has never been tried on
this clock. If you are not prepared to lose the clock, do not install this.

## Quick start

**Given a clock that already runs this firmware?** You only need this much. Full version:
[setup guide](docs/SETUP-GUIDE.md).

1. **Plug it in and wait a minute.** With no network it can join, it puts up its own and the screen says so:
   join the Wi-Fi **`DeskClock-Rescue`**, then open **`192.168.4.1/setup`**, and it shows a 6-character code.
2. **On a phone**, join that network (turn **mobile data off**, or the page will not load), open that address
   (with the `/setup`, and `http://` not `https://`), pick your network from the dropdown, type its password
   and the code, press **Connect**. 2.4 GHz only.
3. The clock joins and shows the time, date, weather and scenes. **If you do not use Claude Code, you are done.**
4. **If you do**, install the companion program on your computer -- not on the clock:

   ```sh
   # macOS / Linux
   curl -fsSL https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.sh | sh
   ```
   ```powershell
   # Windows
   irm https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.ps1 | iex
   ```

5. Find the clock's address in your router's device list (it appears as `claude-clock`; it is **not**
   `192.168.4.1`), then:

   ```sh
   claude-clock setup --lang en --ip <clock-ip>
   ```

   Type the **pairing** code the clock then shows -- a different code from the Wi-Fi one in step 2. Restart
   Claude Code. Nothing to run after that: the clock updates itself from then on.

While you are in the router, give the clock a **fixed address** (a DHCP reservation). If its address changes
later, the clock quietly stops showing sessions -- see section 13 of the setup guide.

**Installing on a new clock instead?** Start at section 1 below.

## 1. Check that your clock is supported

1. Plug the clock in and let it join your Wi-Fi with its own instructions. Find its IP address in your router.
2. Open `http://<clock-ip>/version` in a browser.
3. It must say **`SDC2 V1.2.0`** (or another `SDC2 V1.2.x`). Its update page asks for files whose names start with `SDC2`.

| `/version` says | What to do |
|---|---|
| `SDC2 V1.2...` | You are in the right place. |
| `SDP ...` (older ESP8266 clock) | Use [upstream](https://github.com/BolgarMaxym97/claude-code-desk-clock) directly. This project is not for you. |
| anything else | Stop. This has not been tested on your clock. |

The hardware this was measured on: ESP32-C2, 26 MHz crystal, 4 MB flash, 240x240 ST7789 screen (SCLK 1, MOSI 2, DC 0, RST 3,
backlight GPIO 5 active-low). USB is power only: there is no serial port, so everything happens over Wi-Fi.

## 2. Make a backup first

Do this once, before you install anything. It saves a full copy of the clock's flash (4 MB), so the original can be restored.

1. Download `SDC2_deskclock_backup_vX.bin` (from the Releases page of wherever you got this project).
2. In the clock's own web page, open **Firmware Update** and upload it. The clock restarts into the backup image.
   (Or use `python3 tools/install.py --ip <clock-ip> SDC2_deskclock_backup_vX.bin`.)
3. On your computer, in this folder:

   ```sh
   python3 tools/backup.py --ip <clock-ip>
   ```

   It downloads 4 MB in 64 KB pieces (retrying bad ones), writes `clock-backup-YYYYMMDD-HHMM.bin` and a `.sha256` next to it, then
   checks the file offline: the partition table, the stock firmware's header, and the saved-settings pages.
4. If the file checks out, the script asks the clock to go back to its stock firmware; if not, it leaves the clock on the backup image so you can retry (exit code 2). Either way the image returns to stock by itself after 10 minutes (its own timer: this clock has no bootloader rollback).
5. Now install the real firmware (step 3).

**The backup file contains your Wi-Fi password.** Keep it private. Never post it, e-mail it or commit it.
The backup image serves your flash on your home Wi-Fi only, for at most 10 minutes, to anyone on that network. It has no access point
and no other pages. To check an old backup: `python3 tools/backup.py --check clock-backup-....bin`.

This project has no restore tool, and the clock has no USB-serial port. The backup is a safety copy for experts and for
repair, not a button. The everyday way back is "go back to stock" (section 8).

## 3. Install

1. Set up Wi-Fi in the **stock** firmware first (it is the one that is on the clock now). This firmware reads the saved network from
   the stock firmware. If it has none, the clock's own small setup page (`http://192.168.4.1/setup` on the `DeskClock-Rescue` network, `docs/SETUP-GUIDE.md`) can give it one; that page is not yet exercised on hardware. WPA2 only: a WPA3-only network does not work.
2. Download `SDC2_deskclock_vX.Y.bin` from the Releases page. **Keep the file name.** The stock page only accepts names starting with `SDC2`.
3. Upload it on the stock page under **Firmware Update**, or run `python3 tools/install.py --ip <clock-ip> SDC2_deskclock_vX.Y.bin`.
   `install.py` checks `/version` first, asks you to type `yes`, then waits for the new firmware.
4. After about a minute the clock restarts with the new firmware. The stock firmware stays on the clock, in its own slot.

The first 10 minutes are a trial. If the new firmware does not prove itself (it needs an IP address, a served request and 60 seconds
of uptime), the clock returns to stock. After that the image is kept.

**Updating always goes the same way:** go back to stock (section 8), then install the new file through the stock page. This
firmware has no updater. `claude-clock update` fails harmlessly (the clock answers 501).

## 4. Connect Claude Code

You need the `claude-clock` host program. It runs on **your computer**, not on the clock.

```sh
# macOS / Linux
curl -fsSL https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.sh | sh
```

```powershell
# Windows
irm https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.ps1 | iex
```

These install upstream's **v1.3.2** binary, re-hosted here unmodified and byte-identical, pinned by a sha256 written inside
the installer. Upstream's own one-liner follows `releases/latest`, so what it installs cannot be reviewed in advance -- which
matters for a clock given away and set up weeks later. Hashes, licence and attribution are in the release's
`NOTICE-claude-clock.md`. Then:

```sh
claude-clock setup --lang en --ip <clock-ip>
```

The clock shows a 6-character code. Type it in. `setup` then adds Claude Code hooks for 12 events and a statusline wrapper (your own
statusline keeps working). It makes a backup of your Claude Code settings first. Restart Claude Code. `claude-clock uninstall`
puts everything back.

The hooks take about 12 ms, print nothing, and cannot block Claude.

**Use `--ip`, not a name.** This clock has no mDNS, so `claude-clock.local` does not exist. In your router, reserve (fix) the clock's
IP address so it does not change.

**WSL users:** mDNS and network discovery do not reach your home network from WSL2's NAT. Use `--ip` and reserve the IP in the router.

Answer English when `setup` asks for a language (Ukrainian is removed).

## 5. Weather and 5-day forecast

```sh
claude-clock config --weather-key <your OpenWeather key> --city <name or lat,lon>
```

Get a free key at openweathermap.org (a new key can take up to 2 hours to start working). The info line then rotates: weather now,
then one card per forecast day, then the other cards. `--weather-key off` removes it.

## 6. Singapore public holidays

On a public holiday the clock shows a scene for it: Chinese New Year, Hari Raya Puasa, Hari Raya Haji, Vesak Day, National Day,
Deepavali and Labour Day. Good Friday has no scene. Dates are built into the firmware from `holidays/sg/*.csv` (2026 and 2027 are
in). They use the clock's local date. When a new year is published:

```sh
python3 holidays/fetch_sg.py     # then rebuild the firmware (see CLAUDE.md)
```

## 7. What is different from upstream

| Feature | Here |
|---|---|
| Claude status screens, gauges, mascot | Same as upstream (English only) |
| Weather + 5-day forecast | Added |
| Singapore holiday scenes | Added |
| 12-hour clock with AM/PM (default), switchable to 24 h | Added (section 6 of the setup guide): `GET/POST /api/clock`, stored in our own NVS key |
| Photo slideshow from the stock firmware's photos | Added in 0.5 (section 7a): idle slideshow, read-only |
| Ukrainian language, upstream's Wi-Fi portal, QR code | Removed (including the settings page's own language controls, 0012) |
| Wi-Fi setup | Our own, much smaller page on the `DeskClock-Rescue` network at `http://192.168.4.1/setup` (name, password and the 6-character code on the clock's screen), served when the clock has no network. Not upstream's portal. **Not yet exercised on hardware** |
| A clock with no computer attached | Stays on the clock face by day instead of sleeping after an hour, and hides the empty 5h/7d gauges (0013). A clock that has had an event from a computer since its last power-up is unchanged: it follows that computer and sleeps when it is quiet. (The test is events since boot, not pairing: a paired clock nobody has used since power-up stays awake) |
| mDNS (`claude-clock.local`) | Removed: use the IP address |
| HTTPS fetches | Removed (no TLS). Weather uses plain HTTP |
| `claude-clock update` | Does not work (501), harmless |
| Calendar (next meeting) | Done by the `claude-clock` program on your computer and sent to the clock. Not tested on this clock |
| Air-raid alerts | Removed (0020): the clock no longer contacts any alert service, and the settings page has no alert section. Singapore clocks never needed it |
| Seasons and the "hot" scene | Calibrated for Singapore (0021): the clock stage always shows the summer scenery (grass, sun, butterfly) instead of autumn / spring / winter, and the ice-cream scene needs 33 °C, not 28 °C |

### 7a. Photo slideshow (0.5)

After 10 quiet minutes on the clock face the clock plays the photos that are enabled in the stock firmware's photo list, for about
a minute (a JPEG 8 s, a GIF one loop of at most 15 s). Any Claude event, `say` message, alert, pairing code or the night hours
end it at once. The photos are read from the stock firmware's flash partition **read-only**: nothing is ever written there. Only
baseline JPEG and simple GIF of the right size play; others are skipped. `GET /api/slideshow` and `POST /api/slideshow`
(`{"on":true|false,"idle":5..86400}`) need the device token like every other API call. The on/off switch and the idle delay are
kept in RAM only (a reboot goes back to on / 10 minutes): saving them would need a new field in the settings record in flash.

## 8. Going back to stock

The stock firmware is never overwritten, so it is always one switch away. Pick any one.

**A. The unplug hatch (works with no network, no token).** Power the clock up and unplug it within 10 seconds. Do that twice.
Power it up a third time: it starts the stock firmware. Leave it plugged in.
(Three power-ups, each cut within 10 seconds of the start. A kept clock that was **never paired** has no token anybody holds, so
this hatch is the only way back for it: **pair a computer right after installing** (`claude-clock setup`), so B and C work too.)

**B. Ask it over Wi-Fi.** You need the device token, which is in `claude-clock`'s config file
(`~/.config/claude-clock/config.json`; on Windows `%APPDATA%\claude-clock\config.json`; the field is `token`). The token is required.
It is given out only when a computer pairs with the code shown on the clock. If you never paired, use A, and pair soon.

```sh
TOKEN=$(python3 -c "import json,os;print(json.load(open(os.path.expanduser('~/.config/claude-clock/config.json')))['token'])")
curl -X POST -H "X-Clock-Token: $TOKEN" http://<clock-ip>/safety/revert
```

**C. The rescue network.** If the clock has had no Wi-Fi for 60 seconds, it opens an open network called `DeskClock-Rescue` (it
closes again once Wi-Fi is back). Over that network the clock answers only `GET /safety/status` and `POST /safety/revert`; send the same request to `http://192.168.4.1/safety/revert` with your token. This is
useful when you moved house or changed the router password. Then set up Wi-Fi again in the stock firmware.

It also goes back by itself in these cases: three crash resets in a row, or a new image that has not proven itself within 10 minutes.

## 9. Troubleshooting

- **`/version` does not say `SDC2 V1.2`.** See section 1.
- **The stock page rejects the file.** The name must start with `SDC2` and end in `.bin`. Do not rename it.
- **The clock shows nothing or the old screen after the upload.** Wait 2 minutes. Then use the unplug hatch.
- **`claude-clock setup` cannot find the clock.** Use `--ip`. Check that your computer and the clock are on the same network, and
  that it is not a "guest" network.
- **The clock lost its IP after a router restart.** Reserve its IP in the router. Run `claude-clock setup --ip <new-ip>`.
- **No Wi-Fi at all.** The network must be 2.4 GHz and WPA2. The password comes from the stock firmware: check that stock could join.
- **Weather is missing.** Check the key (new keys take up to 2 hours) and the city name.
- **`backup.py` cannot reach the clock.** The backup image gives up after 10 minutes and returns to stock. Install it again and run
  the script right away. The IP must be the one the clock got on your network.
- **`claude-clock update` fails.** That is expected (see section 3).

## 10. Privacy and security

- Everything stays on your home network. There is no cloud and no account. The clock gets the time from the internet (NTP) and
  fetches weather from `api.openweathermap.org` with your key and place.
- The firmware talks **plain HTTP** on your LAN. Every request (reads too) must carry the clock's own address in `Host`, so a web page on another site cannot read it through a rebound DNS name. A per-device token protects changes: the clock makes the token itself and gives it
  only to a computer that types the code shown on its screen. Do not use the clock on a network you do not trust. There is no mDNS.
- Wi-Fi: the firmware reads your network name and password from the stock firmware's saved config, read-only, into RAM. They are
  never sent anywhere. No credentials are in the image file.
- The computer sends the clock: the event type, tool name, project folder name, git branch, and the first 22 characters of the
  current command, file or prompt. Nothing else (upstream's rules).
- Never write the safety token, your OpenWeather key, your Wi-Fi name or your backup into an issue, a screenshot or a commit.

## 11. Licences and credits

- This repository: MIT (`LICENSE`), except the third-party parts, which keep their own licences: the vendored code in
  `port/third_party/` and `sim/third_party/`, the TFT_eSPI-derived drawing code, the font data (SIL Open Font License 1.1) and the
  holiday data (Singapore Open Data Licence). Upstream firmware: MIT, by BolgarMaxym97 (keep its notice).
- Third-party parts (ArduinoJson, littlefs, AnimatedGIF, TJpgDec, TFT_eSPI maths, fonts, ESP-IDF and more) are listed in
  `THIRD_PARTY_NOTICES.md`. The notices that go with the release binaries are in `NOTICE-BINARY.md`; the checklist is
  `docs/COMPLIANCE.md`.
- Holiday dates: Contains information from Singapore Public Holidays (consolidated) accessed on 5 December 2026 from data.gov.sg
  which is made available under the terms of the Singapore Open Data Licence version 1.0 (https://data.gov.sg/open-data-licence).
- Facts about the clock (pins, flash layout) were learned from
  [yanirta/sdc2-stock-clock](https://github.com/yanirta/sdc2-stock-clock) and
  [roguecode/RaptHooker](https://github.com/roguecode/RaptHooker) (GPL). No code was copied from them. They are references only.
- Unofficial fan project. Not affiliated with, endorsed by or supported by Anthropic, JUZIPi or the upstream author. "Claude" and
  "Claude Code" are trademarks of Anthropic, PBC. "JUZIPi" and "SD PRO" belong to their owners.

Modding it with Claude Code? Read `CLAUDE.md` first.

## For developers

Start with [docs/HANDBOOK.md](docs/HANDBOOK.md). It links the rest:
[Setup guide (users)](docs/SETUP-GUIDE.md), [Architecture](docs/ARCHITECTURE.md), [Device facts](docs/DEVICE-FACTS.md), [Safety](docs/SAFETY.md),
[Decisions](docs/DECISIONS.md), [Lessons](docs/LESSONS.md), [Testing](docs/TESTING.md), [Dev setup](docs/DEV-SETUP.md),
[Release](docs/RELEASE.md), [Roadmap](docs/ROADMAP.md).
