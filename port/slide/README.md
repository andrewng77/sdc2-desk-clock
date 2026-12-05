# Idle photo / GIF slideshow (stage 2c)

After the clock face has been quiet for 10 minutes (no session working or waiting, not at night, no say-message, no alert, no pairing
code) the clock plays the photos that the **stock firmware** left in its flash, full screen, for about a minute: each JPEG 8 s, each GIF one
loop (at most 15 s), the playlist repeated until 60 s have passed (the item that started before that finishes). Any Claude event, a
say-message, an alert or the face leaving the clock ends it within one frame / one decode (a JPEG is decoded in one go, a few hundred ms)
and the normal screen is redrawn. Then another 10 quiet minutes. Weather/alert fetches wait while a run is on (a GIF holds 24 KB).

* **Read only, always.** The "spiffs" partition (0x190000, 0x270000, LittleFS v2, 4096-byte blocks) is read through `esp_partition_read`
  only; littlefs is compiled `LFS_READONLY` (no write, format, remove, rename or truncate code exists in the image) with no malloc, and
  its block device refuses (and counts) any program/erase/sync.
* **Which files:** `/photo/*.jpg|jpeg|gif` in directory order, except those that `/photo_config.json` (`{"name": true|false}`) switches off
  with a `false`. A file the config does not mention plays (stock's own handling of an unlisted `image.jpg` is not known: open question).
  A config that is present but unparsable plays nothing. No partition, no LittleFS, no photo, or an unreadable file: silently nothing.
* **Decoders:** JPEG baseline 240x240 only (tjpgd, RGB565, MCU rectangles, 3.2 KB pool from the heap while it decodes); GIF 240x240 only
  (AnimatedGIF in RAW mode, rows streamed, no canvas: disposal 1/2 and transparency work, disposal 3 "restore previous" is skipped; the
  24.7 KB state is heap that exists only while a GIF plays and is never allocated when the heap would drop below 30 KB). Progressive
  JPEG, other sizes, corrupt or truncated files are skipped. `TFT_eSPI::pushRect` (both backends) clips everything to the panel.
* **Settings (RAM only, back to on / 10 min at a reboot):** `GET /api/slideshow`, `POST /api/slideshow {"on":true|false,"idle":5..86400}`
  (token required). Persisting it would mean a new field in upstream's settings record; left out to keep the patch small.
* **Code:** this directory (policy, decoders, read-only fs, run loop), hooks in `../patches/0008-slideshow-hooks.patch`, vendored
  `../third_party/` (littlefs 2.11 from joltwallet/littlefs 1.23.4; tjpgd R0.03 from esp_jpeg 1.3.2 with our own `tjpgdcnf.h`, so no
  `CONFIG_JD_*` in sdkconfig; AnimatedGIF bbe834c with three guard lines found by fuzzing, see its README.txt),
  `../main/slide_part_idf.cpp` and `../../sim/shim/slide_part_sim.cpp` (the partition; the simulator reads the file `$SIM_LFS`).
* **Tests:** `ONLY=slide SAN=address,undefined sh ../test/run.sh` (policy: idle timer / interrupt decisions, config parse, playlist; media: a
  generated LittleFS image, the read-only block device, decoders, fuzzing of every fixture file and of the image). `../../sim/scenario.sh`
  ends with a slideshow phase (shots 21-26).
