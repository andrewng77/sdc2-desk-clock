# DeskClock port (ESP32-C2 clock firmware wrapped in the stage-1 safety net)

Upstream's clock firmware (`../upstream`, never edited; `patches/*.patch` are applied to a copy) on ESP-IDF 5.5, with `main/main.c` +
`main/safety_core.c` as the safety net: crash counter, unplug hatch (3 power-ups, each cut within 10 s, go back to the stock firmware),
a 10-minute trial for every new image, `POST /safety/revert`, and an open rescue AP `DeskClock-Rescue` that exists only while the
clock has had no Wi-Fi for 60 s (and goes away again once Wi-Fi has been back for 60 s). `sdkconfig` must stay identical to
`../stage1/sdkconfig` (`cmp sdkconfig ../stage1/sdkconfig`).

## Build a release

A release image must carry no Wi-Fi credentials and no flash reader. The Wi-Fi comes from the stock firmware's saved config at run time.

    cd port
    rm -f main/secrets.h                       # the developer fallback (gitignored); a release build refuses to configure with it
    . ~/esp/esp-idf/export.sh
    idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build     # reconfigures; FAILS if main/secrets.h exists
    cp build/deskclock.bin dist/SDC2_deskclock_vX.Y.bin

CMake caches the options: `-DDC_RELEASE=ON` stays on until you pass `-DDC_RELEASE=OFF`. `/safety/flash` (reads any flash range;
token required, off once the rescue AP has ever been up) is compiled only into developer builds: `-DDC_DEV_BUILD=ON`, or any build
with a `main/secrets.h`. Check a release with `nm build/deskclock.elf | grep -c flash_get` (0) and that `strings` finds neither your
SSID nor `/home/`.

## /safety and the web server

* The device token (`X-Clock-Token`) is always required for `POST /safety/revert`; until the firmware has loaded it the answer is 503.
* One choke point (`wild()` in `main/web_idf.cpp`) checks every request: while the rescue AP is up, a client arriving through it
  (peer in 192.168.4.0/24) reaches only `GET /safety/status` (reduced fields) and `POST /safety/revert`. Every request, GET included
  (0.5), must also have a `Host` that is the clock (its IP, `claude-clock`, `claude-clock.local`, `deskclock`) and, if it has
  an `Origin`, one that is too (CSRF / DNS rebinding: a rebound name must not read `/status` either). The real host program sends no
  `Origin` and `Host: <the clock's IP>`; the clock's own page is opened by IP. `/api/slideshow` goes through the same guard and
  the firmware's own token check (`authorized()`).
* The token is compared in constant time (`dc_ct_equal`). The httpd to firmware-task hand-over (`dc_slot_*` in `main/dc_pure.cpp`) never
  frees its slot while the firmware handler may still run (a late finish can not release a newer request).
* `/safety/status` has `wifi_err`: 0, or the first `esp_err_t` of the Wi-Fi bring-up. If Wi-Fi cannot start, an image that is not
  kept is reverted by its 10-minute trial timer; there is no console output.
* A forecast fetch may take 8 s (the 5-day stream), every other HTTP request 4 s.
* httpd has 4 sockets (+3 of its own) + 1 for the HTTP client = 8 of `LWIP_MAX_SOCKETS` 10.

## Tests

    SAN=address,undefined sh test/run.sh       # upstream's 153 + ours, ASan/UBSan
    cd test/safety && make && make cov && sh mutate.sh    # safety_core: 100% branch coverage, every mutant killed
