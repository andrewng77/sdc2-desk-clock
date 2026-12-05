# Compliance checklist (public release)

Audit of what the public repository (the history-free export from `tools/export_release.sh`) and the two release binaries ship, done
on 5 December 2026 against `port` @ b695fcc plus the fixes on branch `compliance`. Every row cites the primary source it was checked
against. Status: **OK** (complied already), **fixed** (fixed in this pass), **needs-owner-decision**. Re-check the rows marked
"re-check on change" whenever the build, the vendored code or the data changes.

This is an engineering checklist, not legal advice.

## Licences

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 1 | Our licence (MIT) | Keep the notice with every copy, source and binary | `LICENSE` | fixed | Preamble said the whole repo is MIT. It now carves out the third-party parts (OFL font data, Apache/BSD/ChaN vendored code, BSD TFT_eSPI-derived code, open data). MIT is compatible with all of them: each is permissive and none requires the combined work to take its licence. |
| 2 | Upstream claude-code-desk-clock (MIT, BolgarMaxym97) | Notice in all copies, including binaries | upstream `LICENSE` (`git -C upstream log -1`: 996b09e); our `LICENSE` second notice | fixed | Notice was already in `LICENSE` (source). Now also in `NOTICE-BINARY.md`, shipped with the binaries via the licences zip (`docs/RELEASE.md` section 4). `port/patches/*.patch` contain upstream lines: covered by the same notice. |
| 3 | AnimatedGIF @ bbe834c (Apache-2.0) | 4(a) give the licence; 4(b) prominent notice in modified files; 4(d) pass on NOTICE | `port/third_party/AnimatedGIF/LICENSE`; github.com/bitbank2/AnimatedGIF tree at bbe834c (no NOTICE file, checked via `gh api`) | fixed | Diff against bbe834c (fetched via `gh api`): only `gif.inl` changed, the three `DeskClock:` lines. Added a "MODIFIED FILE" header to `gif.inl` (4(b)) and the provenance/NOTICE note to its `README.txt`. No NOTICE to pass on. |
| 4 | littlefs 2.11 (BSD-3-Clause) | Notice + conditions + disclaimer in source and in binary documentation | `port/third_party/littlefs/LICENSE.md`; littlefs-project/littlefs @ 6cb4e86 (submodule of joltwallet/esp_littlefs v1.23.4) | fixed | Files byte-identical to 6cb4e86 (unmodified). Licence was in source; binary notice added (`NOTICE-BINARY.md`). Provenance `README.txt` added. |
| 5 | TJpgDec R0.03 (ChaN) | Keep the copyright notice in source redistributions; no binary obligation | header of `port/third_party/tjpgd/tjpgd.c` lines 1-14; esp_jpeg 1.3.2 at idf-extra-components d9d4f733b893 | OK | `tjpgd.c`/`tjpgd.h` byte-identical to esp_jpeg 1.3.2's copy. Notice kept. Listed in `NOTICE-BINARY.md` anyway. Provenance `README.txt` added. |
| 6 | ArduinoJson 7.4.3 (MIT) | Notice in all copies | `sim/third_party/ArduinoJson/LICENSE.txt`, header of `ArduinoJson-v7.4.3.h` | fixed | Compiled into the firmware (`port/main/CMakeLists.txt` include path). Source notice was present; binary notice added. |
| 7 | TFT_eSPI-derived drawing code (FreeBSD + Adafruit BSD) | Notice + conditions + disclaimer in source and binary documentation | Bodmer/TFT_eSPI `license.txt` at tag V2.5.43 (via `gh api`); `sim/shim/tft_core.cpp` lines 1-4 | fixed | `tft_core.cpp` (compiled into the firmware) adapts TFT_eSPI code but shipped no licence text. Added `port/third_party/licenses/TFT_eSPI-license.txt`, a pointer and copyright lines in the file header, and the binary notice. |
| 8 | QRCode (MIT) | Notice in copies | `sim/third_party/QRCode/LICENSE.txt` | OK | Shipped as source only; not compiled anywhere (`sim/shim/qrcode.h` stub; `port/build/deskclock.map` has only the stub's `qrcode_initText`). |
| 9 | ESP-IDF v5.5.1 and Espressif Wi-Fi/PHY blobs (Apache-2.0) | Give the licence with binaries; keep notices | `~/esp/esp-idf/LICENSE`; `components/esp_wifi/lib/LICENSE`, `components/esp_phy/lib/LICENSE`, `components/esp_coex/lib/LICENSE` (all Apache-2.0); `docs/en/COPYRIGHT.rst` | fixed | No NOTICE file in IDF. Apache text added (`port/third_party/licenses/Apache-2.0.txt`); components listed in `NOTICE-BINARY.md`. Linked archives taken from `port/build/deskclock.map` and `backup-fw/build/deskclock_backup.map` (re-check on change). |
| 10 | BSD/MIT parts linked from IDF: lwIP, wpa_supplicant, net80211 (in `libnet80211`), TLSF (inline in `esp_rom_tlsf.c`), FreeRTOS, http_parser, newlib nano | BSD: notice + conditions + disclaimer in binary documentation; MIT: notice in copies | IDF `components/lwip/lwip/COPYING`, `wpa_supplicant/COPYING`+`README`, `freertos/FreeRTOS-Kernel/LICENSE.md`, `http_parser/LICENSE.txt`, `newlib/COPYING.NEWLIB`, `heap/tlsf/tlsf_block_functions.h` (SPDX BSD-3, Matthew Conte) + github.com/mattconte/tlsf `tlsf.h`; FreeBSD `sys/net80211/ieee80211.c` header | fixed | Full texts in `port/third_party/licenses/`. fast-pbkdf2 (CC0) is not linked (no `fastpbkdf2` in the map). The TLSF allocator itself runs from ROM (`CONFIG_HEAP_TLSF_USE_ROM_IMPL=y`); its inline helpers are compiled in, so it is listed. |
| 11 | Mbed TLS (`libmbedcrypto`) | Dual Apache-2.0 OR GPL-2.0-or-later: choose one | IDF `components/mbedtls/mbedtls/LICENSE`, `README.md` "License" | fixed | Elected Apache-2.0, stated in `NOTICE-BINARY.md`. No NOTICE file in mbedtls. |
| 12 | GCC runtime (`libgcc`, `libstdc++`) | GPL-3.0 with GCC Runtime Library Exception: no obligation for compiled programs | GCC Runtime Library Exception 3.1 | OK | Listed for completeness. |
| 13 | Notices actually travel with the binaries | BSD/MIT/OFL/Apache need the texts with binary copies | as above | fixed | `docs/RELEASE.md` section 4 now requires the `SDC2_deskclock_vX.Y-licenses.zip` asset (LICENSE, NOTICE-BINARY.md, THIRD_PARTY_NOTICES.md, licence texts). **Owner must actually attach it.** |
| 14 | ESP8266 Arduino core (LGPL-2.1, listed by upstream) | LGPL relinking duties if any code were in our static image | github.com/esp8266/Arduino (`cores/esp8266/Arduino.h`, `ESP8266WebServer`, `ESP8266WiFi`, `ESP8266HTTPClient`, `DNSServer`, `ESP8266mDNS`, `ESP8266HTTPUpdateServer`, `pgmspace.h`) | OK | Our `sim/shim/*` re-implement only the API that upstream calls. 12-token shingle comparison: one shared run, the `configTime(tz, server1, server2)` declaration (an interface, not code). No LGPL code shipped. |

## Fonts

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 15 | Inter (OFL 1.1) | OFL 2: ship copyright + licence with the font software (stand-alone text file allowed); 3: no Reserved Font Name on Modified Versions; 5: stays OFL only | github.com/rsms/inter `LICENSE.txt` (current: "Copyright (c) 2016 The Inter Project Authors", no RFN); its history: an RFN line existed only 2020-08-17..25 (d94b865), then "Inter is trademark of Rasmus Andersson" until 2023-04-08 (3ac1bd3) | fixed | Upstream's `tools/mkvlw.py` reads an "Optical size" axis, which only Inter 4.x has, and Inter 4.x's licence has no RFN (inferred: upstream does not ship the TTFs). Our bitmap subset is a Modified Version; no font name is in the data or the image (`fonts_en.h` VLW4 header has no name field). OFL text added (`OFL-1.1-Inter.txt`), `LICENSE` carve-out says the font data is OFL only. No renaming needed. |
| 16 | JetBrains Mono (OFL 1.1) | as above | github.com/JetBrains/JetBrainsMono `OFL.txt`, every revision since 2020-09-14: no RFN | fixed | OFL text added (`OFL-1.1-JetBrainsMono.txt`). No renaming needed. |

## Data

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 17 | Singapore public holidays (data.gov.sg collection 691, dataset `d_8ef23381f9417e4d4254ee8b4dcdb176`, "Singapore Public Holidays (consolidated)", Ministry of Manpower) | Conspicuous notice: "[Contains information from {name of dataset} accessed on {date of access of dataset} from {source of data} which is made available under the terms of the Singapore Open Data Licence version 1.0 {URL link to licence}]"; must not suggest official status or Agency endorsement | https://data.gov.sg/open-data-licence (version 1.0); dataset metadata via api-production.data.gov.sg v2 | fixed | Attribution added to `holidays/README.md` (new), `THIRD_PARTY_NOTICES.md`, `NOTICE-BINARY.md` and README section 11, with a no-endorsement line. Access date = date the CSVs were committed (5 Dec 2026); update it after `fetch_sg.py`. |

## Trademarks and names

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 18 | "Claude", "Claude Code" (Anthropic) | No implied sponsorship/endorsement; no altered marks/logos; "Do not use a trademark symbol with the trademarks"; the page also says use is only "as specifically permitted by us and only in materials we approve beforehand" | https://www.anthropic.com/legal/trademark-guidelines (effective 1 Aug 2024) | fixed (wording) / needs-owner-decision (risk acceptance) | We use the names only to say what the clock works with (nominative use), no logo, no ™. Disclaimer present in README (top and section 11), THIRD_PARTY_NOTICES, NOTICE-BINARY; now also names the upstream author. Repo name `sdc2-desk-clock` and the tagline do not contain the marks. The guidelines do not address nominative use and ask for prior approval of any use; the owner accepts that residual risk or asks Anthropic (address on that page). |
| 19 | Mascot sprites (upstream's) | Upstream's MIT covers upstream's code, not third-party brand elements | upstream `firmware/lib/model/sprites.h` ("Source of truth: design/Mascot.dc.html"); Anthropic guidelines cover "names, logos, brand elements" | needs-owner-decision | The orange pixel mascot is upstream's (MIT), shipped publicly by upstream. It resembles Claude Code's own pixel mascot. Not verified either way; low risk for a non-commercial fan project that disclaims affiliation. Decide whether to keep it. |
| 20 | "JUZIPi", "SD PRO" | Nominative use only, no implied endorsement | README, DEVICE-FACTS | fixed | Disclaimer extended in README top block and section 11. |
| 21 | Upstream project name "claude-code-desk-clock" | Credit, don't imply endorsement | upstream README | fixed | "Not ... endorsed by ... the upstream author" added. Our name is different. |

## Singapore National Flag (`sg-national` scene, `port/sg/scenes_sg.cpp` lines 104-140, shot `sim/shots/sg-national.png`)

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 22 | Use of the flag's image | See below | National Symbols Act 2022 (in force 1 Aug 2023; replaced the Singapore Arms and Flag and National Anthem Act and Rules): Bill No. 21/2022 text, First Schedule Part 1 and s 14 (parliament.gov.sg PDF); MCCY press release "Rules Governing Usage of National Symbols Eased With Clearer Guidelines on Respectful Use" (Jul 2023) and its Annexes A, B, C (28 Jul 2023) | needs-owner-decision | The statute text on sso.agc.gov.sg could not be fetched (HTTP 403 to automated clients); the rules below are quoted from the Bill and MCCY's official annexes, not from the Regulations themselves. |

Rule text found (verbatim):

- Design (Act, First Schedule Part 1, para 1): "The National Flag of Singapore consists of 2 equal horizontal sections, red above white.
  In the canton is a white crescent moon beside 5 white stars arranged in a circle. The ratio of the width to the length is 2:3."
  "'canton', in relation to a flag, means the top left quarter of the obverse of the flag" (s 2).
- Annex C, (4) Creative Designs: "The National Flag image or elements can be incorporated into other creative illustrations, but the
  depiction of the National Flag should not deviate greatly from the original design of the National Flag. (e.g., Changing the colour of
  the National Flag or depicting images of torn, broken or tattered National Flags.)"
- Annex C, Design 1: "Words or graphics used together with the image of the National Flag should be placed below or beside the image
  rather than above or on the image itself. In particular, any graphics or text should not cover the key elements of the image (i.e.
  the crescent and five stars)."
- Annex B: "Use of the National Flag (and its image) for commercial purpose is prohibited unless permission is given by Minister."
  "During the National Day period, use of the National Flag (and its image) for commercial purpose will not require Minister's approval
  as long as the use does not give rise to disrespect of the National Flag." Decoration: "Use of the National Flag (and its image) for
  any decoration, furnishing, covering, or receptacles is not allowed unless permission is given by Minister", with the same National
  Day period exemption. "A person must not produce or display a flag where elements of the National Flag are distorted or modified".
  "A new stop order power will be instituted for disrespectful use of the National Flag, including images of the National Flag, and
  distorted or modified but still recognisable elements".
- Annex A penalties: disrespectful use up to $30,000 / 6 months; "Commercial misuse ... distortion or modification of National Flag
  design" up to $10,000 / 6 months.

Assessment:

- For: non-commercial free software; Annex C expressly allows the flag in creative illustrations; the caption is on a card below the
  flag and the fireworks are drawn behind it (nothing covers the crescent and stars); red over white, white crescent and five white
  stars, correct orientation; a gentle wave like Annex C's own "correct" example; scheduled only on 9 August, inside the National Day period (1 July
  to 30 September) in which even decorative use needs no approval if respectful; a user can also play it on demand through
  upstream's `/api/preview-scene` (still non-commercial, so the Annex C "creative illustrations" point is what carries it).
- Against: the geometry deviates from the statutory design. The flag is 28 x 18 cells (ratio 1.56, not 1.5). The crescent is centred at
  cell 6 but the star circle at cell 17 of 28, so the stars sit at roughly 50-80 % of the width, well outside the canton (the left half of
  the red section), and the emblem spans about three quarters of the flag. At 2 px per cell the five stars are 2 x 2 blocks. A reviewer
  could call that "deviating greatly", or a "modified" flag design.
- Recommendation (not applied; the scene was left unchanged): either (a) redraw to the statutory design before release: 27 x 18 cells
  (2:3), crescent and all five stars inside the canton (left 13 cells of the top 9 rows), stars in a circle to the right of the crescent;
  or (b) drop the flag and keep fireworks plus "Happy Birthday, Singapore!". Option (b) removes the question entirely; (a) is very
  likely fine. The screenshot in `sim/shots/sg-national.png` follows whichever is chosen.

## Assets, provenance and copying

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 23 | Upstream README media (`docs/media/cover.png`, video) | Not licensed for reuse beyond the repo's MIT code | upstream `docs/media/` | OK | sha256 of every tracked image compared with upstream's media: no match. No video in the tree. All PNGs are simulator shots. |
| 24 | Slideshow screenshots (shots 21-26) | No third-party or personal photos | `port/test/slide_fixtures/make.sh` | OK | Test pictures are generated ImageMagick shapes; nothing from the stock flash or a backup. |
| 25 | No copying from roguecode/RaptHooker (GPL-3.0) or yanirta/sdc2-stock-clock (no licence) | A copy would need GPL compliance / permission | both repos fetched via `gh api` (tarballs, Dec 2026) | OK | Exact-line and 10-word-shingle comparison over all text and code: shared lines are only the device's partition table, common `sdkconfig` keys (flash DIO/60m/4MB, log level, Wi-Fi feature switches), ESP-IDF API idioms and includes, ESP-IDF reset-reason strings, and third-party code both projects vendor (TJpgDec; TFT_eSPI-style clipping). No distinctive comments, identifiers or prose shared. Credited as references only. |

## Privacy, secrets, internal tooling

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 26 | Secrets / personal data in the export | None may ship | `tools/export_release.sh` scan (files, secrets.h, home paths, LANs, MACs, session links, tokens, e-mails, login/git names); manual grep of the export | OK | Export scan passes. Coordinates in `sim/tools/fixture_server.py` are the OpenWeather geocode of "Singapore" (city centre), not a home. Fixture IP 127.0.0.1, docs example 192.168.1.50, rescue AP 192.168.4.1 only. |
| 27 | Internal model/agent names and dev-only tooling in docs | Keep out of the public docs | manual grep for model, agent and reviewer names | fixed | Removed an internal model name (`docs/LESSONS.md` L2), a note about parallel automated work (`docs/ROADMAP.md`), and the stale description of the dev-only review sender (`docs/TESTING.md`, `docs/HANDBOOK.md`). `docs/RELEASE.md` still says the export drops that script (true, harmless). |

## Platform and safety

| # | Item | Obligation | Source | Status | Notes |
|---|---|---|---|---|---|
| 28 | GitHub Acceptable Use Policies | No malware, no credentials, no harmful content | https://docs.github.com/en/site-policy/acceptable-use-policies/github-acceptable-use-policies | OK | The policy bars content that "directly supports unlawful active attack or malware campaigns" (section 5), unlawful content (section 2), IP infringement and posting others' personal information (section 3). This is user-installed firmware for the user's own device, installed through the vendor's own update page, with documented ways back to stock. No credentials in the tree or the images (export scan; `CLAUDE.md` gates). The backup tool reads the user's own clock. |
| 29 | Warranty / risk disclaimer ("[Vibe coded]" label kept) | MIT "AS IS" + plain-English risk | `LICENSE`; `docs/SAFETY.md` "Recovery procedure (needs opening the case)" | fixed | README top block now says: AS IS, no warranty; can brick the clock and void its warranty; last-resort recovery needs opening the case and a 3.3 V USB-serial adapter (never tried on this clock). `docs/RELEASE.md` asks for the same line in the release notes. |

## Owner decisions

1. **Flag scene** (row 22): redraw to the statutory geometry, or drop the flag (fireworks + greeting). Not changed here.
2. **Mascot** (row 19): keep upstream's mascot, or replace it.
3. **Anthropic trademark** (row 18): accept nominative use with the disclaimer, or ask Anthropic first.
4. **Attach the licences zip** to every GitHub release (row 13).

## Owner decisions recorded (2026-12-05)

| Row | Decision |
|---|---|
| 13 Licences zip | Accepted: every GitHub release attaches `SDC2_deskclock_vX.Y-licenses.zip` next to the `.bin` files (docs/RELEASE.md section 4). |
| 18 Anthropic marks | Publish with nominative use only (no logo, no ™) and the "unofficial, not affiliated with or endorsed by Anthropic" disclaimer. Residual risk accepted. |
| 19 Mascot | Keep upstream's mascot (public, MIT-licensed code by the upstream author) with the disclaimer. Revisit if anyone objects. |
| 22 Singapore flag | Redraw the National Day scene's flag to the official geometry (2:3; red over white; crescent + 5 stars inside the canton) and show it only on National Day. The August festive overlay uses red-and-white bunting (national colours), not the flag. |
