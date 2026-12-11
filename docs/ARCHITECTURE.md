# Architecture

Line numbers cite `a37eddf` (v0.5). Measured numbers are marked **measured**; numbers from a source we did not measure are marked
*estimate*.

## 1. The big picture

```
 Claude Code on your computer
   hooks + statusline  ->  claude-clock (upstream's Go host program)
                              |  HTTP, header X-Clock-Token
                              v
 +---------------------------- the clock (ESP32-C2, 4 MB flash) ----------------------------+
 |  esp_http_server task ("httpd")                                                          |
 |    wild() guard: Host/Origin, rescue-AP rules            /safety/* answered right here   |
 |        |  hand-over slot (PENDING/RUNNING/ABANDONED)                                     |
 |        v                                                                                 |
 |  firmware task "fw" (8 KB stack, task-WDT watched)                                       |
 |    upstream setup()/loop()  <- numbered patches applied to a copy at build time         |
 |      screens, model, scenes, fetch, api, store ... (ESP8266 Arduino code, unmodified)    |
 |        |            |             |               |                |                    |
 |   TFT_eSPI shim  platform shim   web shim      HTTP-client shim   slideshow            |
 |   tft_core.cpp   platform_idf    web_idf.cpp   HttpClient.cpp     port/slide/          |
 |   + tft_idf.cpp  .cpp (NVS store)               (lwIP sockets)    (littlefs ro, tjpgd,  |
 |   (esp_lcd SPI)  SNTP, heap...                                      AnimatedGIF)        |
 |                                                                                          |
 |  main.c (app_main): crash counter, NVS, hatch, trial timer, 1 Hz tick, Wi-Fi, rescue AP  |
 |  safety_core.c: every safety DECISION as pure C (no I/O)                                 |
 +------------------------------------------------------------------------------------------+
   flash: [bootloader][partition table][nvs 0x9000][otadata 0xE000][app0 = STOCK][app1 = OURS][spiffs = stock photos, read-only]
```

Two ideas carry the whole design:

1. **Upstream stays upstream.** The ESP8266 code compiles as-is against *shim headers* that pretend to be Arduino, `TFT_eSPI`,
   `ESP8266WebServer`, `ESP8266HTTPClient` and `ESP8266WiFi`. Only the shims know about ESP-IDF.
2. **The safety net is separate and small.** `main.c` + `safety_core.c` run before and around the firmware task. They never depend on
   upstream code.

## 2. Boot order

Everything is in `app_main` (`port/main/main.c:401`). Nothing may run before step 1, which is why static constructors that do I/O are
forbidden (`CLAUDE.md` rule 3: they run before `app_main`; a crash there is never counted).

| Step | Where | What | Why this order |
|---|---|---|---|
| 0 | bootloader (stock's, IDF 5.3.2) then ours | Loads `app1`. | Not under our control. A crash up to here is the brick risk (`SAFETY.md`). |
| 1 | `main.c:403-409` | **Crash counter**: read the `.noinit` record, classify the reset, store the new count, revert to stock if it reached 3. | First, before anything that could itself crash. |
| 2 | `main.c:411-420` | **NVS** init and open namespace `deskclock`. Any error means "no persistence"; nothing ever erases NVS. Read stock's Wi-Fi blobs (`nvs.net80211`, read-only) into two RAM buffers. | Credentials are only read here; the radio starts later. |
| 3 | `main.c:421-437` | **Unplug hatch**: on a power-on boot with working NVS, bump `pwr_boots`; the third quick one reverts. | Needs NVS, must be before anything slow. |
| 4 | `main.c:439-450` | **Trial**: compare the running ELF SHA with NVS `kept_sha`. Not kept: arm a 10-minute one-shot timer that reverts. No timer means revert at once. | Armed before Wi-Fi so a Wi-Fi failure still falls back. |
| 4b | `main.c:451-454` | Create the Wi-Fi retry timer and the **1 Hz tick** (`tick_cb`: rescue AP, `kept` write, counter clears). | |
| 5 | `main.c:456-480` | **Wi-Fi**: netif, STA (hostname `claude-clock`) with the credentials from step 2, `esp_wifi_start`. First error is kept in `wifi_err`. Credentials buffers are zeroed after use. | |
| 6 | `main.c:482-484` | `dc_httpd_start()` (httpd with `/safety/*` live) then `port_start()` creates the firmware task. | `/safety/*` works even if the firmware task never comes up. |

Notes:

- The Wi-Fi credentials are loaded in step 2 but the radio starts in step 5. Do not flatten these into one step.
- `s_reason`, `s_rst`, the `.noinit` record: the ESP32-C2 has **no RTC memory**, so `RTC_NOINIT_ATTR` expands to nothing. Plain `.noinit`
  DRAM keeps its value across panic/WDT/software resets and is lost on power loss, which is exactly the intent (`main.c:47-49`).
- Upstream's `setup()` runs inside the firmware task (`port/main/port_main.cpp`), so its `deviceBegin()` loads or creates the device token
  *after* httpd is up. Until then `/safety/revert` answers 503 (`dc_token_ready()`, `web_idf.cpp:42-45`).

## 3. How upstream runs on the C2: the shims

Upstream is Arduino C++ for the ESP8266. The simulator was written first, and its shim API became the porting surface
(`sim/README.md` has the full table). The ESP-IDF build replaces only the layers marked "device".

| Upstream calls | Shim header (shared) | Sim body | ESP-IDF body |
|---|---|---|---|
| `TFT_eSPI` drawing, smooth fonts, sprites | `sim/shim/TFT_eSPI.h`, `tft_core.cpp` (draws everything on 4 primitives, reads fonts in place, 4-bit packed sprites) | `tft_sim.cpp` (framebuffer) | `port/main/tft_idf.cpp`: esp_lcd on SPI2, no framebuffer |
| `Arduino.h`: `millis`, `delay`, `String`, `ESP.*`, RTC memory, flash read/write/erase | `sim/shim/Arduino.h` | `Arduino.cpp` (files) | `port/main/platform_idf.cpp` (SNTP, heap, reset info, flash store on NVS) |
| `ESP8266WebServer` | `sim/shim/ESP8266WebServer.h` | `WebServer.cpp` (POSIX sockets) | `port/main/web_idf.cpp` (esp_http_server + hand-over) |
| `ESP8266HTTPClient`, `WiFiClient` | `sim/shim/ESP8266HTTPClient.h` | `sim/shim/HttpClient.cpp` | **the same file**, built on lwIP sockets |
| `ESP8266WiFi` (status, RSSI, IP) | `sim/shim/ESP8266WiFi.h` | stub, always connected | reads from `main.c` (`dc_sta_ip`, `dc_rssi`, `dc_ip`); radio calls are no-ops |
| mDNS, DNS server, HTTP update server | stubs | stubs | stubs (`/update` answers 501) |
| Wi-Fi setup portal, QR code | `sim/shim/setup_stubs.cpp`, `qrcode.h` | same | same: `portal.cpp`, `wifisetup.cpp` are excluded from the build |
| `fonts.h` | `sim/shim/fonts.h` shadows it with `port/main/fonts_en.h` | | |
| `secrets.h` (config.h includes it when present) | `sim/shim/secrets.h` (a dummy network) | | `port/main/rt/secrets.h`: maps `WIFI_SSID`/`WIFI_PASS` to RAM buffers filled from stock's NVS |

### Display (`tft_idf.cpp`)

The four primitives (`setWindow`, `pushBlock`, `pushPixels`, `readPixel`) go out in 4 KB DMA strips (2048 pixels) from one small buffer, one
transfer at a time, with a semaphore. There is **no framebuffer** (a 240x240 RGB565 frame is 115 KB, more than the RAM): `readPixel`
returns 0, which is safe because every anti-aliased call in upstream passes its background colour. The simulator was run with
`readPixel` forced to 0 and renders the same pixels (commit `1663e1e`). Panel: ST7789, SPI mode 3, 40 MHz, SCLK 1, MOSI 2, DC 0, RST 3,
no CS, backlight GPIO 5 active-low (LEDC). Every esp_lcd/LEDC error is caught: a dead panel leaves the clock running blind.

### Platform (`platform_idf.cpp`)

- **Time:** SNTP (`pool.ntp.org`), TZ from settings. Upstream sends POSIX TZ strings with quoted names (`<+08>-8`); newlib does not
  understand them. The linker wraps `setenv` (`-Wl,--wrap=setenv` in `port/main/CMakeLists.txt`) and `dc_tz_rewrite` converts the
  name (host-tested).
- **Reset info:** upstream's crash-loop guard reads ESP8266 reset codes; `dc_rst_code` maps ESP-IDF reasons to them.
- **The raw flash store.** Upstream stores settings in 4 flash sectors of the stock data area (0x3F6000..). We must never touch stock
  flash, so `ESP.flashRead/Write/EraseSector` are emulated on **NVS blobs in our own namespace `deskclock`**: one blob per emulated
  sector, holding only the bytes up to the last non-0xFF byte (`DcStore` in `dc_pure.cpp`, host-tested). Caps: 800 bytes per sector, 1664
  total, so two full-size (768 B) records always fit. A write over the cap fails and the settings stay in RAM only.
  Linker symbols `_FS_start` etc. only supply numbers to `store.cpp`; nothing is ever read there.
- **RTC memory:** 192 words of `.noinit` DRAM (`platform_idf.cpp`). Survives panic/WDT/software reset, not power loss.
  Upstream's "today" stats use it.

### Web (`web_idf.cpp`)

One `esp_http_server` with one wildcard handler on port 80 (`wild`, `:333`). Everything goes through the guard first (`guard`, `:67`):

1. While the rescue AP is up, a client that arrives through it (peer in 192.168.4.0/24) reaches only `GET /safety/status` and `POST /safety/revert`.
2. `Host` must be the clock (its IP, `claude-clock`, `claude-clock.local`, `deskclock`) if present; `Origin`, if present, must be `http://` plus the same.
   Applies to **every** method, GET included (DNS rebinding must not read `/status` either).

Then `/safety/*` is answered by httpd's own task (so it works when the firmware task is stuck), and everything else is handed to the
firmware task (section 5).

### HTTP client (`sim/shim/HttpClient.cpp`)

One file, shared by sim and device. Plain HTTP only, HTTP/1.0 GET, no keep-alive. 5 s connect, 5 s per wait, whole request capped at 4 s
(8 s for the forecast stream), the task watchdog fed in every wait. `getString` capped at 8 KB, streams at 32 KB, headers at 2 KB. On the
device DNS runs in the tcpip thread and is polled: lwIP's blocking `getaddrinfo` can wait 20 s or more over its 3 servers, longer than the
15 s task watchdog, and three panics in a row send the clock back to stock (commit `7e2fcbd`). `esp_http_client` was measured at
+129.7 KB; ours is +14.9 KB (**measured**).

## 4. The patch system

`port/patches/apply.sh DEST` copies `upstream/firmware/{src,include,lib/model}` to `DEST`, copies `port/sg/*` into `DEST/lib/model`,
generates `sg_table.h` from `holidays/sg/*.csv`, and applies `port/patches/*.patch` (`patch -p1`, in order). It is **shared by three
consumers**, so they always compile the same sources:

| Consumer | Destination | Trigger |
|---|---|---|
| ESP-IDF build | `port/build/up` | `execute_process` at configure time (`port/main/CMakeLists.txt`); re-run when patches, `sg/`, CSVs or `apply.sh` change |
| Simulator | `sim/build/up` | `sim/Makefile` |
| Host tests | `<OUTDIR>/up` | `port/test/run.sh` |

A stamp (SHA-1 of patches, scene files, generator, CSVs and upstream's file list/size/mtime) makes it skip when current. A failing patch
removes the destination and fails the build. Upstream is never edited on disk.

| Patch | What | Why |
|---|---|---|
| `0001-geocode-no-float-printf` | `webui.cpp`: `%.2f` becomes `fmt2()` | newlib nano printf has no `%f` |
| `0002-info-forecast-days` | `Info` keeps up to 5 forecast days and adds one rotation card each | 5-day forecast on the info line |
| `0003-info-dots-up-to-9` | Rotation dots 6 px apart above 5 cards | up to 9 cards fit the cleared 60 px |
| `0004-fetch-forecast-days` | Second request to `/data/2.5/forecast` after the first weather success, then every 3 h; retry 5 min doubling to 1 h | the forecast fetch |
| `0005-scene-pack-sg` | Adds `SCENES_SG` and page titles; table placed before the work scenes so no idle scene index moves | holiday scenes |
| `0006-setup-screen-rescue` | The "setup mode" screen tells the truth (no QR/portal here): rescue network name and the unplug hatch | the portal is gone |
| `0007-today-flash-3h` | "Today" stats to flash at most every 3 h instead of 30 min | wear on the shared NVS partition |
| `0008-slideshow-hooks` | `loop()` hands the screen to `slideshowTick`; fetch waits during a run; `Info::messageOn`; `GET/POST /api/slideshow` | idle slideshow |
| `0011-clock-12h` | New `lib/model/clock12.{h,cpp}` (mode flag, hour mapping, formatting); every face, the top bar, "resets at", the meeting and forecast-hint times follow it; `GET/POST /api/clock` | 12 h clock (default) |

Rules for a new patch: small, one concern, numbered, with a header paragraph that says what and why (follow `0006`/`0007`), and
a simulator shot or host test. Generate with `diff -ruN` against a fresh `apply.sh` copy; patch paths are relative to
`upstream/firmware`. The 0009 humidity patch is being written on another branch.

Things done **without** a patch (shims instead): English-only fonts, no setup portal/QR/wifisetup (stubs), no mDNS, `/update` -> 501,
Wi-Fi from stock, NVS-backed settings store.

## 5. The httpd to firmware-task hand-off

Upstream's handlers touch the model and the screen and are single-threaded, so httpd's task never runs them. State machine
(`web_idf.cpp:78-85, 222-262, 296-318`; pure transitions in `dc_pure.cpp:98-115`, host-tested; every transition under `mtx`):

```
                 httpd: hand over                 fw task (handleClient in loop())
      IDLE ------------------------> PENDING ------------------------> RUNNING
        ^                              |  httpd waits <= 5 s              |
        |                              |  (never claimed)                 | handler returns: dc_slot_finish
        |<-----------------------------+                                  |   signals httpd (done)
        |  timeout, PENDING -> IDLE                                       v
        |                                                              (httpd: 2xx? dc_http_seen; back to IDLE)
        |
        |   RUNNING + timeout, NOT answered ---------------------------> ABANDONED
        |   RUNNING + timeout, answered: 1 s grace; handler not back --> ABANDONED
        +<-- ABANDONED: only when the firmware handler finally returns (dc_slot_finish)
```

| Rule | Why |
|---|---|
| New requests get `503 busy` while the slot is not IDLE, and while upstream's `server.begin()` has not run | never queue |
| A request httpd gives up on becomes ABANDONED and `req_` is cleared under the mutex | the late answer is dropped, `httpd_req_t` is never used after the handler returned |
| ABANDONED returns to IDLE only from the firmware handler's return | a late finish must not release a newer request (this was a real race, LESSONS) |
| `kept` is only helped by requests the *firmware* answered with a 2xx (`dc_http_seen`) | `/safety/*`, 413, 503 do not count: a clock whose firmware task is dead must not become "kept" |
| Bodies over 4096 bytes get 413 before the hand-over; form bodies are parsed like upstream | |
| httpd: `max_open_sockets` 4, `lru_purge_enable`, stack 4608 | `LWIP_MAX_SOCKETS` is 10: httpd uses `max_open_sockets + 3`, the HTTP client 1 |

The firmware task is added to the **task watchdog** (15 s, panic) and fed once per `loop()` and inside `delay()`/`yield()` in 1 s steps
(`port_main.cpp`, `platform_idf.cpp`). A task stuck on a semaphore panics, the reset feeds the crash counter, and three in a row return to stock.

## 6. Memory and flash budgets

Flash (4 MB, stock layout, `port/partitions.csv`):

| Region | Offset | Size | Use |
|---|---|---|---|
| nvs | 0x9000 | 0x5000 | stock's NVS; we add namespace `deskclock` (our own keys only) |
| otadata | 0xE000 | 0x2000 | boot selection; we write it only to revert |
| app0 | 0x10000 | 0xC0000 | **stock firmware, never written** |
| app1 | 0xD0000 | 0xC0000 (786,432) | our image |
| spiffs | 0x190000 | 0x270000 | stock's LittleFS (photos); we read it, never write |

Image size, **measured** with `stat -c %s port/build/deskclock.bin`; hard cap **778,240 bytes (0xBE000)** to leave headroom in the
786,432-byte slot:

| Version | Bytes | Margin to cap | What was added |
|---|---|---|---|
| size probe (`e68f45b`) | 889,904 | -111,664 | everything, before trims |
| 0.1 (`cf9caae`) | 716,816 | 61,424 | fonts deduped and English-only, no portal/QR |
| 0.2 | 737,024 | 41,216 | weather +19.4 KB (HTTP client 14.9 of it), Wi-Fi from stock, safety core +0.4 KB |
| 0.3 | 743,776 | 34,464 | SG scenes |
| 0.4 | 742,896 | 35,344 | hardening |
| 0.5 | 765,728 | 12,512 | slideshow +22.5 KB (littlefs ro +3, tjpgd +5.7, AnimatedGIF +8.6 KB, plus our code) |
| 0.6 / 0.7 | 770,272 | 7,968 | humidity, SG festive overlays, 12-hour mode (+2.1 KB) |
| Dec 2026 (unreleased) | **767,200** | **11,040** | `0012` settings page English-only **-3,360**; `0013` no-host awake, `IP_EVENT_STA_LOST_IP`, SNTP rotation, together about +290 |

Trims behind these numbers: fonts 170,271 -> 51,715 bytes (ASCII + a few symbols, 4-bit glyph alpha, one copy per font as C++17
inline variables); portal/QR/wifisetup stubbed. Each is in `DECISIONS.md`.

RAM (**measured on the device by the owner, not re-verifiable from the repo**): ESP32-C2 with ~272 KB total but much less free after
Wi-Fi.

| Moment | Free heap | Source |
|---|---|---|
| stage 1, screen on | 93.5 KB | stage 1 test |
| v0.1 kept, idle | 75 KB (min 69.8 KB) | supervised test |
| v0.5 during a GIF | min **44 KB** | supervised test |
| fw task stack | 5.7-5.8 KB free at the lowest point (of 8 KB) | `/safety/status` `fw_stack_free_min` |

Component costs (**measured on host or by link size**): ArduinoJson pool 1 KB on the device; forecast stream heap high-water 1960 B of ours;
tjpgd pool 3.2-3.4 KB while decoding; AnimatedGIF state 24.2-24.7 KB only while a GIF plays (never allocated if the heap would drop
below 30 KB); sprite `184x70` 4-bit = 6,440 B; the slideshow's filesystem state ~1.3 KB for the length of a run. HTTPS on the clock is
*estimated* at 40-60 KB flash plus ~30 KB RAM and was rejected on that estimate (`DECISIONS.md`).

## 7. The slideshow pipeline (`port/slide/`, patch 0008)

```
 clock face quiet 10 min ──> slideshowTick (slide_policy: when/which) ──> slfsOpen (read-only LittleFS on the stock "spiffs" partition)
                                    |                                         |  esp_partition_read only; block device refuses prog/erase/sync
                                    |                                         v
                                    |                       /photo_config.json (which files are on) + /photo/* in directory order
                                    v                                         |
          ends on: any Claude event, say, alert, pairing, night,              v
          face change, 60 s elapsed            JPEG: tjpgd, one decode (RGB565 MCU rectangles) ──> TFT_eSPI::pushRect
                                               GIF : AnimatedGIF RAW mode, rows streamed, no canvas  (clipped to the panel)
```

- **Read-only by construction.** littlefs is compiled `LFS_READONLY` (no write/format/remove code exists), `LFS_NO_MALLOC`, and the block
  device refuses and counts any program/erase/sync (`slfsWriteAttempts()`, always 0 in a correct run). `lint.sh` gate (d) checks that
  `lfs_format lfs_file_write lfs_remove` are absent from the release ELF.
- **No framebuffer** (see section 3): JPEG is decoded in MCU rectangles and pushed straight to the panel; GIF rows are streamed.
  Disposal method 3 ("restore previous") is skipped; 240x240 only; progressive JPEG and other sizes are skipped.
- **Policy** (`slide_policy.cpp`, pure, host-tested): idle default 10 min, run 60 s total, JPEG 8 s, GIF one loop at most 15 s, up to 8
  items, 16 files scanned, names under 32 bytes. Files switched off with `false` in `/photo_config.json` do not play; unlisted files play.
- **Settings** `GET/POST /api/slideshow {"on":bool,"idle":5..86400}` are RAM only (reset at reboot).
- **Heap gate:** a run does not start an item if it would leave under 30 KB.
- **Vendored code** in `port/third_party/` (littlefs 2.11, tjpgd R0.03, AnimatedGIF `bbe834c`, with three guard lines in `gif.inl` marked
  `DeskClock:` found by fuzzing). Built with `-w`; `tjpgd` with `-fwrapv`.
- The LittleFS geometry (4096-byte blocks, partition 0x190000/0x270000) was **assumed** from the partition table and the on-host mount
  of stock's image; it was confirmed indirectly when the slideshow played on the device.

## 8. Weather and forecast

- Upstream fetches current weather from OpenWeather over plain HTTP (`fetch.cpp`); the key and place come from `claude-clock config`.
- Patch 0004 adds a second request to `/data/2.5/forecast` (no `cnt`: 40 steps, ~16 KB). `port/weather/forecast_stream.h` reads it **one
  step at a time through an ArduinoJson filter** (`dt`, `main.temp_min`, `main.temp_max`, `weather[0].id`); the body is never held in
  memory and a cut-off answer is rejected.
- `port/weather/forecast.cpp` (pure, no floats, no Arduino): steps -> the next 5 local days (clock time zone): min, max, and the most severe
  condition (thunder > snow > rain > drizzle > clouds > clear; mist/fog rank as clouds). Today counts only if 2+ steps remain. Temperatures
  are tenths of a degree in `int16_t`.
- Timing: first fetch after the first weather answer, then every 3 h; failure retries after 5 min, doubling to 1 h. Days are RAM only, shown
  while fresher than 6 h, dropped when their day has passed, cleared when the key or place changes or weather is switched off.
- Info line rotation: weather now, one card per forecast day (`Sat 31°/26°` over `rain`), then upstream's other cards. Up to 9 dots.
- Geocoding goes through `fmt2.h`, which rounds to 2 decimals with 64-bit **integer** maths on the double's bits (half away from zero, tolerant of
  the float precision ArduinoJson hands over: -0.005 reads "-0.01"). It was checked against an 80-bit oracle on ~400k values.
- The 12 h rain hint (`cnt=4`) keeps its own request and cadence.
- v0.6 (in progress) adds humidity to the weather card as patch 0009. Check the branch before touching `fetch.cpp` or `info.cpp`.

## 9. Holiday generation

```
 data.gov.sg collection 691 ──holidays/fetch_sg.py──> holidays/sg/YYYY.csv ──holidays/gen_table.py──> sg_table.h (48 bytes)
                                                                                    run by apply.sh in all three builds
```

- Moving holidays (Chinese New Year, Hari Raya Puasa, Hari Raya Haji, Vesak Day, Deepavali) come from the CSVs for years >= 2026, packed as
  one `uint32` each: `year<<12 | month<<8 | day<<3 | scene`. Labour Day (1 May) and National Day (9 Aug) are computed in firmware for any
  year; the generator only checks the CSV agrees.
- A holiday name the generator does not know **fails the build** (add it to `NAMES` in `gen_table.py`; `none` means a public holiday
  without a scene, e.g. Good Friday). Rows ending `(Observed)` are skipped: scenes show on the actual day only.
- Scenes live in `port/sg/scenes_sg.cpp` (7 pixel-art scenes, captions split over the card's two lines because 142 px do not fit the long
  greetings). Priority is upstream's: on a holiday only holiday scenes play all day; Claude work screens are never affected.
- Dates use the clock's LOCAL date (Singapore +08).
- `fetch_sg.py` is stdlib-only, validates year and date before using them in a path, writes only inside `holidays/sg`, and fails on a
  truncated answer. 2026 and 2027 were cross-checked against MOM's published list on 2026-12-05.
