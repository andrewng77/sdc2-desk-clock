# Singapore public-holiday scenes

Seven pixel-art holiday scenes (our own pack, not upstream's) shown on the holiday itself, with an English caption on the info card:

| scene | when | card text (line 1 / line 2) |
|---|---|---|
| `sg-cny` red packets + mandarin oranges | both Chinese New Year days | Happy Chinese / New Year! |
| `sg-puasa` ketupat + pelita + crescent | Hari Raya Puasa | Selamat Hari Raya / Aidilfitri! |
| `sg-haji` crescent and star + pelita (modest) | Hari Raya Haji | Selamat Hari Raya / Aidiladha! |
| `sg-vesak` lanterns + lotus | Vesak Day | Happy Vesak Day! |
| `sg-national` flag + fireworks | 9 Aug | Happy Birthday, / Singapore! |
| `sg-deepavali` diyas + rangoli | Deepavali | Happy Deepavali! |
| `sg-labour` mascot with a hard hat, coffee break | 1 May | Happy Labour Day! |

Good Friday gets no scene (the normal clock); Christmas / New Year stay upstream's Santa-hat season (25 Dec - 7 Jan).
The two lines are the scene's `caption` and `date` fields: the long greetings do not fit the card's 142 px line.

## How it is wired

`port/patches/apply.sh` copies `port/sg/*.{cpp,h}` into the patched copy of `lib/model`, generates `sg_table.h` there, and
`0005-scene-pack-sg.patch` puts the scene table (`SCENES_SG`, between boards C and the work scenes, so no idle scene's index moves)
and the page titles into upstream's files. The ESP-IDF build, the simulator and the host tests all go through `apply.sh`.
Priority is upstream's: a holiday today means only holiday scenes all day; only the air-raid alert / meeting events interrupt;
work screens (permission, Claude status) are not idle scenes and are never affected. Two holidays on one day (e.g. Vesak Day and Kyiv Day,
31 May 2026) both stay in the pool and alternate. Dates are the clock's LOCAL date (Singapore +08).

## Festive overlays (v0.7)

Besides the holiday-day scenes, `festive.cpp` (patch `0010`) decorates the idle *season scenery* around the festivals: CNY lanterns + mandarin oranges
(day 1 - 7 .. day 1 + 14), Puasa pelita + ketupat (-7 .. +14), Deepavali diyas (-7 .. +3), and in all of August red-and-white **bunting**. The windows
use the same generated table (a year not in it gets none; National Day needs no table); with overlapping windows only the nearest festival is drawn.
They animate only while the season layer is moving. Christmas and New Year are upstream's hat season, untouched.
**No flag in the overlay:** the National Symbols Act 2022 forbids a distorted or modified flag (2:3, canton with crescent and five stars), which a tiny pixel
flag cannot respect, so the August decoration is bunting in the national colours. The 9 Aug scene's flag is drawn to the official geometry
(27 x 18 cells = 2:3, red above white, crescent and five stars inside the top-left quarter).

## The dates come from data

`holidays/sg/YYYY.csv` (official data.gov.sg list, cross-checked against MOM for 2026/2027) -> `holidays/gen_table.py` -> `sg_table.h`
(12 moving dates, 48 bytes). Labour Day (1 May) and National Day (9 Aug) are computed for any year; the moving ones (CNY, Hari Raya
Puasa/Haji, Vesak, Deepavali) exist only for years present in the CSVs (years before 2026 are not emitted). Observed Mondays get no scene.

**New year published: `python3 holidays/fetch_sg.py`, then rebuild.** A holiday name the generator does not know fails the build
(add it to `NAMES` in `holidays/gen_table.py`).

## Preview

`sim/sg_shots.sh [dir]` plays each scene through `/api/preview-scene` in the simulator and saves `sg-<name>.png` (shots in `sim/shots/`).
