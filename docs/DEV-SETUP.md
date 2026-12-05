# Developer setup

Tested on Linux (Ubuntu under WSL2). Nothing here touches a clock.

## 1. Get the sources

```sh
git clone https://github.com/andrewng77/sdc2-desk-clock && cd sdc2-desk-clock
# upstream is a SEPARATE, gitignored checkout, pinned to the commit this repo was built against (never edit it):
git clone https://github.com/BolgarMaxym97/claude-code-desk-clock upstream
git -C upstream checkout 996b09ef1abbd5d5cf60fd3f9f56b5d2341db6a0
```

The pin is whatever `git -C upstream log -1` showed when the last release was built (above for v0.5). If upstream has moved on, expect a patch in
`port/patches/` to fail to apply: see `TESTING.md` section 2.4. A worktree can share one checkout with a symlink: `ln -s <path> upstream`.

## 2. ESP-IDF v5.5.1 for esp32c2

```sh
git clone -b v5.5.1 --recursive https://github.com/espressif/esp-idf.git ~/esp/esp-idf
cd ~/esp/esp-idf && ./install.sh esp32c2
. ~/esp/esp-idf/export.sh        # in every shell that builds
```

**If the system Python has no `venv` module** (Debian/Ubuntu without `python3-venv`), `install.sh` fails while creating its environment. The
trick that worked: install a uv-managed Python and put it first on `PATH` for the install:

```sh
curl -LsSf https://astral.sh/uv/install.sh | sh     # or: pipx install uv
uv python install 3.12
PATH="$(dirname "$(uv python find 3.12)"):$PATH" ./install.sh esp32c2
```

Use IDF **5.5.1**: the safety contract assumes the toolchain that produced the proven stage images. Stock itself runs 5.3.2 and boots our 5.5.1 build fine.

Other tools used by the gates:

| Tool | Why | Install |
|---|---|---|
| `esptool.py` | `image_info` gate | comes with IDF |
| gcc/g++, make, python3 | host tests, simulator | system packages |
| ImageMagick `convert` | slideshow test pictures | system package |
| `unshare` | loopback-only simulator namespace | util-linux (Linux only) |
| clang-tidy (esp-clang), cppcheck, pyflakes | `scripts/lint.sh` | `python $IDF_PATH/tools/idf_tools.py install esp-clang`; `uv tool install clang-tidy cppcheck pyflakes` |
| PlatformIO | **only** to run upstream's own `pio test -e native` inside the upstream checkout. `port/test/run.sh` does not need it: it builds upstream's tests with gcc and IDF's Unity | `pipx install platformio` |
| Go | only if you want to build the `claude-clock` host program from upstream | optional |

## 3. Build the firmware

```sh
cd port
# Release: no credentials, no flash reader. FAILS to configure if main/secrets.h exists.
rm -f main/secrets.h
idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build
mkdir -p dist && cp build/deskclock.bin dist/SDC2_deskclock_vX.Y.bin     # *.bin is gitignored
```

| Option | Meaning |
|---|---|
| `DC_RELEASE=ON` | Refuse `main/secrets.h` and `DC_DEV_BUILD` (CMake error, `#error`). Use for anything you will install on someone else's clock |
| `DC_DEV_BUILD=ON` | Adds `/safety/flash` (token required, off once the rescue AP has been up). A present `main/secrets.h` implies it |
| `main/secrets.h` (gitignored) | Developer fallback only. Define `WIFI_SSID` and `WIFI_PASS`; used only when stock's saved Wi-Fi cannot be read. Never use a real network name in a command that gets logged |

CMake **caches** options: a dev configuration stays a dev configuration. Always pass both options on the release command. Switch back with
`-DDC_RELEASE=OFF`. After switching, run G6-G10 of `TESTING.md` on the image you will actually install.

Do not change `port/sdkconfig.defaults` (`SAFETY.md`). `port/sdkconfig` is generated and gitignored.

## 4. The simulator

```sh
cd sim
gh release download v1.3.2 -R BolgarMaxym97/claude-code-desk-clock -p claude-clock-linux-amd64 -p checksums.txt --dir hostbin   # once; check checksums.txt
make                 # build/deskclock-sim, from the PATCHED upstream copy sim/build/up
make run             # clock API http://127.0.0.1:8080, viewer http://127.0.0.1:8081, pairing code on the screen and stdout
./scenario.sh build/deskclock-sim /tmp/shots   # scripted run with the real host program in sim/fakehome
./sg_shots.sh /tmp/shots                       # one screenshot per holiday scene
```

(Only the `gh release download` line touches the network: it downloads the host program once. Everything else is offline.)

| Knob | Effect |
|---|---|
| `SIM_PORT`, `SIM_VIEW_PORT`, `SIM_FIXTURE_PORT` | change ports (needed when two simulators run) |
| `SIM_STATE` | directory for the emulated flash and RTC; delete it for a factory-fresh clock |
| `SIM_LFS=<image>` | LittleFS image opened read-only as the photo partition (made by `port/test/slide_fixtures/mkimg.sh <outdir>`) |
| `SIM_HTTP_REDIRECT=host:port` | send `api.openweathermap.org` to a local fixture server (`sim/tools/fixture_server.py`) and refuse every other host. **Never configure a real weather key without it** |
| `SIM_HOST_TZ` | time zone of the host program in `scenario.sh` (default `Asia/Singapore`; pick a zone where it is daytime, or shots show the sleep screen) |
| `SIM_NETNS=0` | skip the loopback-only namespace (only if `unshare -rn` is unavailable) |
| `SAN=address,undefined BUILD=build-asan make` | sanitizer build |

`scenario.sh` runs the host program with `env -i` and a **fake `HOME`** (`sim/fakehome`, with its own `.claude` and `.config`), so your real Claude
Code settings and `claude-clock` config are never read or written. It hashes the real files before and after to prove it. `pkill -x
deskclock-sim` (exact name) stops a stale simulator.

## 5. Pairing the host program for development

- **Against the simulator:** `claude-clock setup --ip 127.0.0.1:8080 --yes` under a fake home, with the code from the simulator's log (see `sg_shots.sh`).
  Never feed the code before it exists: five wrong codes lock pairing (`LESSONS.md` L9).
- **Against your own clock:** only by hand, and only when you mean to. `claude-clock setup --ip <clock-ip>`, then type the code shown on the clock.
  The token lands in `claude-clock`'s `config.json` (`token`). Automation must not do this.

## 6. Platform notes

| Platform | Notes |
|---|---|
| Linux | Everything works |
| WSL2 | Works like Linux. The NAT hides your LAN: no mDNS and no discovery, so use `--ip` (`LESSONS.md` L10). Put the repo inside the Linux file system, not `/mnt/c`, or builds are slow. Delete `*:Zone.Identifier` files that Windows adds to downloads |
| macOS | ESP-IDF, the host tests and the simulator build (g++, make). `unshare` does not exist: `scenario.sh` falls back to "127.0.0.1 only" and then you must not use a real key. `sha1sum` and GNU `find -printf` in `apply.sh` may need coreutils (`brew install coreutils findutils`, put the GNU tools first on `PATH`). Not tested by us |
| Windows (native) | Use WSL2. The ESP-IDF build alone works natively but the scripts here are `sh`/`bash` |
