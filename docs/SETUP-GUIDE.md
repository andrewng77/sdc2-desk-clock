# Setup guide (for users)

From the unboxed clock to a working Claude Code desk clock. No programming needed. Commands go in a terminal (macOS/Linux Terminal, or
Windows PowerShell). Replace `<clock-ip>` with your clock's address. **Never share your token, Wi-Fi name, Wi-Fi password or backup file.**

New to the project? This firmware is a port of [BolgarMaxym97/claude-code-desk-clock](https://github.com/BolgarMaxym97/claude-code-desk-clock)
to the ESP32-C2 revision of the clock. Use at your own risk: there are several ways back to the stock firmware (section 12).

## Quick start (first connection, about five minutes)

The short version. Everything after this section is detail you can come back to.

**1. Plug it in and wait a minute.** A clock with no network to join puts up its own, and the screen tells you what to do:

```
        SET UP WI-FI
 On your phone or laptop, join this Wi-Fi:
          DeskClock-Rescue
             then open
         192.168.4.1/setup
       code  k7q2mx
```

**2. On your phone, join the Wi-Fi called `DeskClock-Rescue`.** It is open, no password. Turn **mobile data off** first, or
the phone routes around a network with no internet and the next step just hangs.

**3. Open `http://192.168.4.1/setup`.** Include the `/setup`; the bare address is refused on purpose.

**4. Pick your network, type its password and the 6-character code from the clock's screen, press Connect.** The dropdown
lists what the clock can see; a hidden network can be typed by hand. The clock is 2.4 GHz only. Your phone will drop off
`DeskClock-Rescue` as the clock joins -- that is it working.

The clock now shows the time, the date, the weather and its scenes. **If you do not use Claude Code, you are finished.**

**5. If you do use Claude Code**, pair it so the clock shows your sessions -- which is what it is for. Install the small
`claude-clock` program (section 5 has the one-line installer for macOS, Linux and Windows), find the clock's address in your
router's device list (something like `192.168.1.50`, *not* `192.168.4.1`), then on your computer:

```sh
claude-clock setup --lang en --ip <clock-ip>
```

and type the **pairing code** the clock then shows. That is a different code from the Wi-Fi one in step 4: the setup code is
on screen only while the clock has no network, the pairing code appears when you run this command.

After that the clock shows a card per session -- **amber and at the top when Claude is waiting for you**, a spinner while it
works -- plus your 5-hour and weekly usage. Give the clock a fixed address in your router while you are there; if its address
ever changes, the hooks keep posting to the old one and the clock quietly stops showing sessions (section 13).

## Your clock arrived pre-configured? (it shows a QR code)

If someone set the clock up for you and it shows stock's Wi-Fi QR code, you only need four steps:

1. Scan the QR code with your phone, choose **your Wi-Fi** and enter its password. The clock shows its IP address.
2. Download **`SDC2_deskclock_vX.Y.bin`** (the newest) from this project's [Releases](https://github.com/andrewng77/sdc2-desk-clock/releases).
3. Open `http://<clock-ip>/` in a browser, go to **Firmware Update (OTA)**, choose that file (**keep its name**) and start the update.
   After a minute it restarts into the desk clock, with the timezone and weather it was given already set.
4. Install `claude-clock` and pair (section 5): `claude-clock setup --lang en --ip <clock-ip>`, then type the code shown on the clock.

Everything else below is optional. To change the timezone or weather later, see sections 6 and 7.

## Card for the box

If you are giving a clock away, this text can be printed or copied as it is. It is written for the person who opens the box. It
assumes the clock already runs this firmware and has never had your network (or its network changed). It uses the Wi-Fi setup page
(next section), which was exercised end to end on hardware on 2026-12-11: rescue AP, screen, page, network dropdown, a wrong
password correctly refused, and the corrected one joining and holding.

```text
YOUR CLAUDE CODE DESK CLOCK

1. Plug it in and wait about a minute. When it cannot find a network it shows the name
   DeskClock-Rescue, the address 192.168.4.1/setup and a 6-character SETUP CODE.
2. On your phone or laptop, join the Wi-Fi network called DeskClock-Rescue (it has no password).
3. Open a browser and go to:  http://192.168.4.1/setup
4. Choose your network name, type its password, type the SETUP CODE from the clock's screen, and press Connect.
   The clock joins your network and the DeskClock-Rescue network disappears.
5. Last step, only if you use Claude Code. First install the small program that talks to the clock.
   On a Mac or Linux, in a terminal:
      curl -fsSL https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.sh | sh
   On Windows, in PowerShell:
      irm https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.ps1 | iex
   Then find the clock's address on your router's device list (numbers like 192.168.1.50; this is
   NOT 192.168.4.1) and run:
      claude-clock setup --lang en --ip <clock-ip>
   and type the PAIRING CODE that the clock shows when you do. Careful: this is a DIFFERENT code
   from the setup code in step 4. The setup code is for Wi-Fi and is only on the clock's screen
   while it has no network; the pairing code is for your computer and appears later.

GOOD TO KNOW
- Wi-Fi must be 2.4 GHz. Networks that are WPA3-only will not work.
- If the page will not load on your phone, turn mobile data off, or use a laptop.
- If the clock does not join (wrong password), it brings the setup screen back after about a minute: do steps 2-4 again.
- Do not unplug it again and again: three quick power cuts in a row put the clock's original firmware back.
- Settings (clock face, brightness, night hours, weather city) are at the clock's own address in any browser. That page can also
  pair a browser, without the terminal.
- Stuck? Call the person who gave it to you.
```

## The Wi-Fi setup page

A clock that has no usable network (never set up, or the network or its password changed) raises its own open Wi-Fi network,
`DeskClock-Rescue`, after 60 seconds without an address. That network exists to give the clock a network; a phone on it can reach
the setup page and the clock's safety page and nothing else.

- **If it does not work, the screen says why.** After a failed attempt it shows one of: "Network not found" (the name is
  wrong, or the network is 5 GHz only), "That network needs WPA3" (this clock cannot join those at all), "Wrong
  password?" (a question, because a weak signal looks the same to the radio), or "Could not join". Fix it and try again;
  the setup network comes back about a minute after each failed attempt.
- **You type the network name**, there is no list to pick from: the scan cost more flash than the clock has left. It is
  visible in your phone's own Wi-Fi list, a row or two from `DeskClock-Rescue`, so it is a copy rather than a recall.
- **Where:** join `DeskClock-Rescue`, then open `http://192.168.4.1/setup`.
- **What to type:** the name of your network, its password (leave empty for an open network), and the **6-character setup code shown
  on the clock's screen**. Letters are not case sensitive. The code avoids look-alike characters (no `0 o 1 l i`).
- **Why a code:** the rescue network is open, so anyone in range can join it. The code on the screen proves you can see the clock. A new
  code is made each time the rescue network comes up and is forgotten when it goes down. While the rescue network is down the clock
  accepts no setup at all.
- **What happens next:** the clock stores the network in its own settings, answers with a short "Saved" page, and joins a moment later.
  Your phone will usually lose `DeskClock-Rescue` while you read that page; that is expected. A network set this way is used in
  preference to the one the stock firmware saved.
- **If the password was wrong:** nothing is broken. With no address for 60 seconds the rescue network comes back and you do it again.
- **Limits:** 2.4 GHz only, WPA3-only does not work, the name is at most 32 characters and the password at most 63. A name or password
  that does not fit is refused, never cut short.
- **Not the pairing code.** `claude-clock setup` asks for a *different* 6-character code (section 5), shown on the clock only once it is
  on your network. Setup code = Wi-Fi, from the clock's screen while it has no network. Pairing code = your computer, afterwards.

## 1. Check your hardware

1. Plug the clock in with the stock firmware and let it join your Wi-Fi (section 2). Find its IP address in your router's device list.
2. Open `http://<clock-ip>/` in a browser: you should see the stock page. Then open `http://<clock-ip>/version`.
3. It must say **`SDC2 V1.2.x`** (for example `SDC2 V1.2.0`).
   - `SDP ...` means the older ESP8266 clock: use the [original project](https://github.com/BolgarMaxym97/claude-code-desk-clock) instead.
   - Anything else: stop. It has not been tested.

## 2. Set up Wi-Fi in the stock firmware first

This firmware reads the network the stock firmware saved, unless one was given through its own setup page (see "The Wi-Fi setup page" near the top).
The usual path is to do the stock setup first, while the clock still runs stock, and make sure the clock joins your 2.4 GHz network. WPA2 works. **WPA3-only networks do not work.**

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

`claude-clock` is the original project's program that sends Claude Code events to the clock. It is the only thing you
install on your computer; the clock itself needs nothing further.

**macOS or Linux**, in a terminal:

```sh
curl -fsSL https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.sh | sh
```

**Windows**, in PowerShell:

```powershell
irm https://raw.githubusercontent.com/andrewng77/sdc2-desk-clock/main/install/install.ps1 | iex
```

Those lines run a script straight from the internet. If you would rather see what you are running first, open the same URL in
a browser and read it -- it is about 50 lines.

**Why these are not the original project's one-liners.** The program is still the original project's -- we have not forked it,
and the binaries are byte-identical to upstream's. What changed is where they come from and how they are checked.

Upstream's installer takes its script from the `main` branch and its binary from `releases/latest`, so what it installs is
whatever has been published by the time you run it. That cannot be reviewed in advance, which matters for a clock given as a
gift and set up weeks later.

Instead, upstream's **v1.3.2** binaries are re-hosted unmodified in this project's own
[`claude-clock-v1.3.2` release](https://github.com/andrewng77/sdc2-desk-clock/releases/tag/claude-clock-v1.3.2), and the sha256
of all six is written inside the installer, so a swapped or corrupted file is refused. A hash committed to git is harder to
change unnoticed than a checksum file sitting beside the file it describes. That release carries `NOTICE-claude-clock.md` with
every hash, the MIT licence and attribution, so you can confirm the files match upstream's yourself.

Moving to a newer upstream version means re-hosting its binaries and changing the tag and hashes together, in one commit.

**What that program talks to.** It comes from the original Ukrainian project and we have not forked it, so its help text
mentions things your clock does not have. Audited on 2026-12-11 against the source:

| It contacts | When |
|---|---|
| Your clock | On every Claude Code event, on your own network |
| `api.openweathermap.org` | Only to turn a city name into coordinates, when you set one |
| `calendar.google.com` | Only if you give it a calendar URL |
| `api.github.com` | Only when you type `claude-clock update` -- never on its own |
| `api.alerts.in.ua`, `ubilling.net.ua` | **Never on this firmware.** The air-raid feature asks the clock for a region and token first; this firmware has neither, so the program writes an `alerts.off` marker and stops |

No telemetry, no analytics. The installer checks a sha256 of what it downloads and refuses to install on a mismatch. The
`--lang uk` option cannot change anything either: the firmware has one choke point that renders every string in English
whatever is stored. And `claude-clock update` is answered by this firmware with **501** and a note pointing at the stock
update page, so it cannot overwrite anything.

The installer fetches the program and then offers to find the clock. If it cannot (it looks for a name this firmware does not
publish), point it at the address yourself:

```sh
claude-clock setup --lang en --ip <clock-ip>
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
face, birthday, animations) are on that page, and a browser can pair with the code on the screen. The page is English only (the
language controls were removed: the clock has no Ukrainian glyphs). **Not working in this build:** the Wi-Fi
setup section, the firmware update, and the QR code. (Each control was not tested one by one; if something does nothing, use the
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

## 13. When things change

Two things change in a normal household: the Wi-Fi and the clock's address. Here is exactly what the clock does in each case,
what you will see, and what you have to do.

### The Wi-Fi changed (new password, new router, renamed network)

**What the clock does on its own.** It keeps trying the network it knows, every few seconds at first and then once a minute.
If it has not had an address for 60 seconds it raises its own Wi-Fi network so you can reach it without any cable or app.
It does not give up and it does not need unplugging: if the old network simply comes back -- a router reboot, a power cut,
a band switched off and on -- the clock rejoins by itself with nothing for you to do.

**What you will see.** The screen says **SET UP WI-FI** (if it has not been online since it was plugged in) or **WI-FI LOST**
(if it was online and then lost it), and under that:

```
On your phone or laptop, join this Wi-Fi:
         DeskClock-Rescue
            then open
        192.168.4.1/setup
      code  k7q2mx
3 unplugs, 10 s apart = original
```

If a join was tried and failed, a line tells you why: **Wrong password?**, **Network not found**, **That network needs WPA3**
(this clock cannot join a WPA3-only network) or **Could not join**. That line is worth reading before you do anything -- "network not
found" and "wrong password" need completely different fixes.

**What to do.**

1. On a phone, join the Wi-Fi called **DeskClock-Rescue**. It is open, no password.
2. Turn **mobile data off**, or the phone will quietly route around a network that has no internet and the page will not load.
3. Open **`http://192.168.4.1/setup`** -- with the `/setup`, and with `http://`, not `https://`.
4. Pick your network from the **Nearby networks** dropdown. Choosing one fills in the name and jumps to the password.
   A hidden network, or one that is switched off while you are doing this, can be typed into the name field by hand.
5. Type the password and the **6-character code shown on the clock's screen**, then **Connect**.

The code is there so that only somebody who can see the clock can change its network. It is regenerated every time the
rescue network comes up, and after five wrong tries it is regenerated again -- so if you get "wrong code" repeatedly,
look at the screen again, the code on it has changed.

The clock joins within a few seconds and your phone drops off `DeskClock-Rescue` as it does -- the clock's own network
has to follow the station onto its channel, which disconnects you. That is the clock succeeding, not a failure. The rescue
network itself stays up until the clock has held an address for a full minute, so it is still there if the join fails.

**If it will not join**: "network not found" almost always means the band, not the password. This clock is **2.4 GHz only**.
A router switched to 5 GHz is invisible to it however correct the password is. Channels 12 and 13 are also worth ruling
out -- they are restricted in many regions and are a common cause of a band that is on but unseen -- though we have not
tested that case on this hardware.

### The clock's address changed

**Why this matters.** `claude-clock` talks to a fixed address, and every Claude Code hook posts to that address. This build
has no mDNS, so `claude-clock.local` does **not** resolve -- the IP address is the only handle there is. When your router
hands the clock a different address (a lease expiring, a router restart, the clock being re-provisioned), the hooks keep
posting into nothing.

**What you will see.** Nothing dramatic, which is what makes it confusing. The clock stays online and keeps the time, the
weather and its scenes -- it simply never shows your sessions again. After about an hour of hearing nothing (30 minutes in
the evening) it goes to its sleep screen, as it would on a quiet day. There is no error and no message. The reliable tell is
on the computer: `claude-clock status` answers `clock not reachable at http://<old address>`.

**How to find the new address.** Look in your router's device list, for a device named `claude-clock`. That is the dependable
way.

The clock also prints its address on the boot screen, on the Wi-Fi row, in place of `joining...` once it has joined:

```
CLAUDE CLOCK
Wi-Fi                    192.168.1.50
Time                              NTP
                                v0.11
```

Be warned that this is a **short window** -- the boot screen is only up between joining the network and the first time
reply, often only a second or two, so you may need to watch closely or power-cycle twice. The router list is less trouble.

**The fix.** `claude-clock setup --ip <the new address>`. Be aware this is a **full pairing run, not just an address change**:
it will ask for the 6-character code on the clock's screen, re-send your computer's timezone and language, and ask the
weather, calendar and hook questions again. It also writes a fresh config, so an OpenWeather key saved on the computer is
dropped and must be given again. The clock's token does not change, so any other computer paired with it stays paired.

**To stop it happening again**, give the clock a fixed address in your router: find its MAC address or its name in the
router's device list and set a DHCP reservation. Every router calls this something different ("address reservation",
"static lease", "bind IP to MAC"). This is the only permanent fix, and it is worth doing once.

## 14. Troubleshooting

| Problem | What to do |
|---|---|
| Time is wrong | `claude-clock config --tz auto` (or `--tz <IANA name>`) |
| Clock stopped showing my sessions (time and weather still fine) | Its address moved. Power-cycle, read the address off the boot screen, `claude-clock setup --ip <it>` (section 13) |
| Setup page says "forbidden" | You opened `192.168.4.1` without `/setup`. The page is at `192.168.4.1/setup` |
| Setup page will not load on the phone | Turn mobile data off; use `http://`, not `https://` |
| Weather says "waiting" or is missing | A new key can take 2 hours; check the key and the city name or `lat,lon` |
| `claude-clock setup` cannot find the clock | Use `--ip <clock-ip>`; same network, not a guest network |
| Works in Windows but not in WSL | WSL2's NAT hides your network: use `--ip`, or run `claude-clock` in Windows |
| Clock lost its address after a router restart | Power-cycle it and read the address off the boot screen, then `claude-clock setup --ip <new-ip>`; reserve it in the router to stop it recurring (section 13) |
| No Wi-Fi at all | 2.4 GHz and WPA2 only (not WPA3-only); check stock could join. The screen names the reason -- read it (section 13) |
| Stock page rejects the file | Name must start with `SDC2` and end in `.bin` |
| Screen blank after the upload | Wait 2 minutes, then use the unplug hatch |
| "Too many wrong codes" | Unplug the clock, plug it in, run `claude-clock setup` again |
| `claude-clock update` fails | Expected; **never run it**. Updating = go back to stock, upload the new file |
