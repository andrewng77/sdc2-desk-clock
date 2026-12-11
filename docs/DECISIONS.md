# Decision log

Newest rules first in `CLAUDE.md`; this log keeps the reasons. Do not reopen a decision without new evidence (a measurement, a failure,
a changed constraint). Dates are 2026-12-04 and 2026-12-05 (the whole project so far happened in those two days). "Owner" means the person
whose clock this was developed on; "review" means a blind second-model review (see `TESTING.md`).

| # | Date | Decision |
|---|---|---|
| D1 | 12-04 | Pure ESP-IDF instead of Arduino |
| D2 | 12-04 | Port upstream through shims instead of rewriting |
| D3 | 12-04 | Stage 0: probe firmware, no updater, no NVS |
| D4 | 12-04 | Remove `/keep` after review |
| D5 | 12-04 | Trims: fonts deduped, English only, 4-bit alpha, no portal/QR |
| D6 | 12-05 | Keep all animations |
| D7 | 12-05 | Forecast goes in the info-line rotation |
| D8 | 12-05 | Wi-Fi from stock's NVS |
| D9 | 12-05 | Unplug hatch is 3 x 10 s |
| D10 | 12-05 | Singapore holiday scenes from data.gov.sg CSVs |
| D11 | 12-05 | No HTTPS on the clock |
| D12 | 12-05 | The idle slideshow design |
| D13 | 12-05 | Hardening choices (v0.4) |
| D14 | 12-05 | Slideshow settings stay RAM-only |
| D15 | 12-05 | A fresh, history-free repo for sharing |
| D16 | 12-04/05 | Smaller decisions that shaped the code |

## D1. Pure ESP-IDF instead of Arduino (2026-12-04)

- **Decision.** Build with ESP-IDF v5.5.1 (`idf.py`), target `esp32c2`.
- **Alternatives.** Arduino IDE / arduino-cli; PlatformIO with arduino-esp32 and upstream's `TFT_eSPI`.
- **Why.** The ESP32-C2 is a hidden board in the Arduino core: no prebuilt libraries ship for it, and `TFT_eSPI` does not support the C2. Pure
  IDF gives `esp_lcd` for the ST7789, esp_http_server, lwIP and full control of `sdkconfig`, which has to match the proven startup
  path (D16). Upstream's *Arduino-flavoured C++* still compiles because the shims (D2) provide the Arduino API.
- **Evidence.** Planning review of the real sources (reference repos in `DEVICE-FACTS.md`).

## D2. Port upstream through shims instead of rewriting (2026-12-04)

- **Decision.** Keep `claude-code-desk-clock`'s firmware unmodified in `upstream/`; supply Arduino, `TFT_eSPI`, web, HTTP-client and Wi-Fi
  shims; carry changes as numbered patches (`ARCHITECTURE.md` sections 3-4). Build a PC simulator first on the same shims.
- **Alternatives.** Rewrite the firmware for the C2; fork upstream and edit it.
- **Why.** The host program (`claude-clock`) and its HTTP API stay unchanged, upstream's 153 native tests run against our patched sources,
  upstream improvements can be re-based by re-applying patches, and a simulator lets us prove behaviour with no hardware. A rewrite would
  fork the API and discard the tests; an edited fork would make every upstream merge a conflict.
- **Cost.** The shims must emulate ESP8266 quirks (flash store, RTC memory, reset codes, TZ strings).

## D3. Stage 0: a probe with no updater and no NVS (2026-12-04)

- **Decision.** First flash a probe (`stage0/`): Wi-Fi, `/version`, `/status`, a read-only `/flash` dump, `/revert`, a 10-minute self-revert
  and a 3-crash counter. No NVS linked, no flash writes except otadata. Stage 1 (`stage1/`) adds an ST7789 test pattern with the *same*
  sdkconfig.
- **Alternatives.** Flash the full port straight away; implement an OTA updater first.
- **Why.** With no serial port the first install is the riskiest step. The probe proves the OTA path, the revert and the startup path
  with the smallest possible code, and takes the full 4 MB backup before anything else. Its sdkconfig became the contract (D16).
- **Evidence.** Stage 0/1 ran on the device; the full flash was dumped and validated.

## D4. Remove `/keep` after review (2026-12-04, `006c8c9`)

- **Decision.** Stage 0 never confirms itself and has no `/keep` endpoint.
- **Alternatives.** A `/keep` endpoint that marks the image valid.
- **Why.** The external review's first three findings all came from `/keep`: it was unauthenticated, it would lose the bootloader's rollback
  once valid, and a restart is not a failover once valid. Stage 0 only needs under 10 minutes per boot for the backup and round trip.
  (Later we learned this clock has no bootloader rollback at all, `LESSONS.md`; removing `/keep` was right anyway because of the missing
  authentication.) The v0.x "kept" concept is different: it is our own NVS flag, not the bootloader's.

## D5. The trims: fonts deduped, English only, 4-bit alpha, no portal/QR (2026-12-04)

- **Decision.** After the size probe (889,904 bytes, 112 KB over the cap), the owner chose: dedupe fonts (inline variables, about -51 KB),
  English-only glyphs (about -61 KB), 4-bit glyph alpha, and drop the Wi-Fi setup portal, the QR code and `wifisetup`. Result: fonts
  170,271 -> 51,715 bytes; image 704,288 with stub backends. Ukrainian is gone.
- **Alternatives.** Cut animations (scene pack C); drop weather or other features. The owner picked the four trims above first and kept the rest.
- **Why.** These cost the owner nothing they use (the clock is English, Wi-Fi comes from stock, D8) and bought the room that weather,
  the forecast, the holiday scenes and the slideshow later needed. Animations were kept (D6).
- **Evidence.** Commits `e68f45b`, `a939018`.

## D6. Keep all animations (2026-12-05)

- **Decision.** Keep every idle scene.
- **Alternatives.** The owner first chose "less animated" (drop scene pack C and the Ukrainian holiday scenes, keep pack B with rain/snow/hot/wind)
  to make room for weather, forecast and photos.
- **Why reversed.** The probe showed the slideshow fits (+15.6 KB measured: littlefs +3, tjpgd +5.7, AnimatedGIF +8.6) and that the cut would
  save only 10.7 KB because pack C is 23 scenes, not 17. Not worth losing them. Favourites are index bitmasks, so a cut would also have
  reset users' favourites.

## D7. The forecast goes in the info-line rotation (2026-12-05)

- **Decision.** One card per forecast day (`Sat 31°/26°` over `rain`) after the weather card, using upstream's existing rotation, up to 9
  cards (patches 0002-0004).
- **Alternatives.** A new screen; a dedicated forecast page; replacing the weather card.
- **Why.** Upstream already rotates cards; no new screen, layout or navigation code. A one-line form ("Tue 30°/25° drizzle") truncated, so the
  card uses two lines. The 12 h rain hint keeps its own request.

## D8. Wi-Fi from stock's NVS (2026-12-05, `d722775`)

- **Decision.** Read `sta.ssid` and `sta.pswd` from stock's `nvs.net80211`, read-only, into RAM. A gitignored `main/secrets.h` is a developer
  fallback only. Release images carry no credentials.
- **Alternatives.** Compile credentials in (what stages 0/1 did); keep the setup portal; provisioning over a soft-AP.
- **Why.** Compiled credentials made every built image sensitive (they leaked into git history, D15) and unshareable. The portal and
  QR cost flash and code that D5 removed. Stock already holds the network, so the user sets Wi-Fi up once in stock. Feasibility checked
  first by reading the blobs through the backup image.
- **Costs.** WPA2 only, and no Wi-Fi at all if stock never joined (then the rescue AP, `SAFETY.md`).

## D9. Unplug hatch: 3 power-ups, each cut within 10 s (2026-12-05, `56b7c87`)

- **Decision.** `SC_PWR_LIMIT` 3, `SC_PWR_CLEAR_S` 10 (was 5 and 20 in v0.1).
- **Alternatives.** 5 x 20 s; a longer button-like gesture; a timed window.
- **Why.** Owner decision: fewer cycles are easier to perform under stress. Trade-off we accepted: a few quick power glitches at start-up are
  also easier to trigger by accident. Proven on hardware on 2026-12-05 13:57.

## D10. Singapore holiday scenes from data.gov.sg CSVs (2026-12-05)

- **Decision.** Seven custom scenes (Chinese New Year, Hari Raya Puasa, Hari Raya Haji, Vesak Day, National Day, Deepavali, Labour Day), dates
  from `holidays/sg/*.csv` generated into a 48-byte table at build time. No scene for Good Friday, Polling Day, Christmas or New Year (upstream's
  seasonal scenes cover the last two).
- **Alternatives.** Upstream's Ukrainian holiday calendar; a hand-typed table; fetching dates at runtime.
- **Why.** The owner is in Singapore. Runtime fetch needs HTTPS (D11). A generated table with a name check fails the build on any new or
  renamed holiday instead of silently dropping a scene. CSVs are the official open data and were cross-checked with MOM for 2026 and 2027.

## D11. No HTTPS on the clock (2026-12-05)

- **Decision.** Weather uses plain HTTP to OpenWeather. No TLS in the image (`CONFIG_MBEDTLS_TLS_ENABLED=n`).
- **Alternatives.** esp-tls / mbedTLS with certificates.
- **Why.** *Estimated* cost 40-60 KB flash and about 30 KB RAM, which does not fit even with the animation cut, and RAM during a GIF already
  dips to 44 KB. The estimate was not built. Consequence: a LAN attacker can read the weather key in transit (a free key, accepted and
  documented), and anything HTTPS-only (alerts.in.ua, data.gov.sg) must be fetched by the PC.

## D12. The idle slideshow design (2026-12-05, `7cd542c`)

- **Decision.** After 10 quiet minutes on the clock face, play the photos enabled in the stock firmware's photo list for about a minute; any
  Claude event, say-message, alert, pairing code or night hours end it at once. Read-only, direct LittleFS access to the stock partition.
- **Alternatives.** A permanent photo screen; a button-driven gallery; copying photos into our own storage.
- **Why.** The owner's photos already live in stock's flash; copying needs writes (forbidden) and space. Read-only littlefs
  (`LFS_READONLY`, no malloc) makes writes impossible by construction. The C2 ROM has no JPEG decoder, so tjpgd. A 240x240 frame buffer
  does not fit, so JPEG goes out in MCU rectangles and GIF rows are streamed. A heap gate skips an item rather than risk the watchdog.
  Details in `ARCHITECTURE.md` section 7. Settings are RAM-only (D14).

## D13. Hardening choices, v0.4 (2026-12-05)

Prompted by the full review of v0.2 ("supervised install: yes; share as-is: no").

| Choice | Why |
|---|---|
| The token is **always** required for `/safety/revert` (gate on "token loaded", not "paired and settings saved") | The earlier rule failed open when a settings save failed |
| `/safety/flash` only in developer builds; release build refuses `main/secrets.h` / `DC_DEV_BUILD` | A flash reader on a LAN HTTP port can leak the Wi-Fi password |
| One Host/Origin guard in the wildcard handler, for every method (GET too, in v0.5) | CSRF and DNS rebinding from a web page on another site |
| Rescue AP: stops after 60 s of steady IP; AP clients reach only `/safety/status` (reduced) and `/safety/revert` | An open network must not expose the API or leak data |
| HTTP timeouts 2.5 s per wait, 4 s total (8 s for the forecast stream) | The task watchdog is 15 s and three resets send the clock to stock |
| "kept" needs a firmware-served 2xx | A dead firmware task must not become "kept" |
| httpd sockets capped at 4 | `LWIP_MAX_SOCKETS` is 10 |
| Setup-mode screen replaced by rescue/hatch instructions (patch 0006) | The QR/portal it advertised no longer exists |
| Today stats saved every 3 h (patch 0007) | Wear on the shared NVS partition |

## D14. Slideshow settings stay RAM-only (2026-12-05, `473012d` F10)

- **Decision.** `on` and `idle` reset to on / 10 min at a reboot.
- **Alternatives.** Persist them in upstream's settings record.
- **Why.** A new field means a new key in four upstream files and a change to the A/B record format: not a small patch, and the flash margin is already thin. Left to `ROADMAP.md`.

## D15. A fresh, history-free repo for sharing (2026-12-05)

- **Decision.** Never push the development repo. Share an export of `HEAD` into a new repository with no history (`RELEASE.md`,
  `tools/export_release.sh`).
- **Alternatives.** Rewrite history (filter-repo); push as is and rotate the Wi-Fi password.
- **Why.** Early commits contained built images with the Wi-Fi password compiled in. Commit `014e493` stopped tracking them, but history still
  holds them. A fresh export is simpler and safer to verify than a rewrite, and avoids trusting a rewrite tool with a secret. Images were
  deleted (all old `dist/` binaries, including v0.1) and `*.bin`, `backup/`, `*.sha256`, `clock-backup-*` are gitignored.

## D17. No Ukrainian holiday scenes (2026-12-10, patch 0018)

- **Decision.** Fourteen Holiday scenes are removed: unity, march8, cosmos, vyshyvanka, kyiv, constitution, flag-day, independence, sept1,
  defenders, nicholas, easter, clock-birthday and programmers. Kept: april1, pi, may4, valentine, halloween, cat-day, birthday, mothers
  (second Sunday of May, Singapore's date too) and every `sg-*` scene.
- **Alternatives.** A region check on the predicates; keep them and only translate the captions; leave them (D10 chose Singapore dates but did
  not remove upstream's).
- **Why.** The clocks are gifts for homes in Singapore. A scene fires on the date alone, and `i18n.cpp` shows its caption in clean English, so
  a Singapore clock announced "Independence Day" on 24 August, two weeks after its own National Day. `easter` computed the *Orthodox* date
  (`orthodoxEaster`), which differs from Western Easter in most years and from Singapore's Good Friday. Removing is smaller than a region
  mechanism the clock has no input for. The orphaned `CAPS` and `scenetitles` rows were left for a separate cleanup.
- **Consequence.** Scenes are addressed by position and favourites are a bitmask over that position, so every scene after the first removed
  row moves: favourites stored before this image point at other scenes. Clocks with no favourites are unaffected.

## D18. No air-raid alerts (2026-12-10, patch 0020)

- **Decision.** The alert feature is removed: the fetch of `http://ubilling.net.ua/aerialalerts/`, its parsing and scheduling, the alert cards, the
  threat / partial levels and tones, the `" область"` shortening, the `region` and `atok` handlers in `api.cpp`, and the alert section of the
  settings page with its oblast array.
- **Alternatives.** Leave it (the setting is empty by default, so nothing fetches); remove only the fetch.
- **Why.** The clock polled a Ukrainian server every 30 s whenever `region` was non-empty, about 2,880 requests a day from a Singapore living
  room, for a feature the owner does not want and the README already called "not useful here and not tested". Nothing a recipient can set
  from the page now turns it on. The page's script was checked to still parse: deleting `const R=[...]` while `R.map` stayed in the fill
  routine would have thrown and left the settings page blank.
- **Left alone on purpose.** `settings.cpp` and `device.cpp` still hold `region` and `atok` (the record is `key=value` and unknown keys are
  skipped, so an old record loads either way); `i18n.cpp`, `scenetitles.cpp` and `scenes_*.cpp` keep the "alert" and "all-clear" scenes, which
  nothing can trigger now. Keeping the rows keeps every scene index (D17). Removing them is a separate cleanup.
- **Consequence.** `test_info` 24 -> 15: nine tests covered only alerts and went with the feature (listed in the patch header). A meeting test
  and a message test were reworked, not deleted. The `claude-clock` program on a computer still knows `region`; its POSTs are ignored.

## D19. Calibrated for Singapore (2026-12-10, patch 0021)

- **Decision.** `seasonLayer()` keeps only the summer branch (grass, a small sun, a butterfly), unconditionally; the autumn, spring and winter
  branches and the data used only by winter (`FIR[]`, `D[5][4]`) are removed. `weatherKind()` reports Hot from 33 °C instead of 28 °C.
- **Alternatives.** Choose the branch from a latitude or region setting the clock has no input for; keep winter off only for months 12-2.
- **Why.** Singapore has no autumn, spring or snow, and `festive.cpp` drew the Chinese New Year lanterns and oranges on top of the winter
  snowdrifts. 28 °C is an ordinary day there, so the ice-cream Event scene played about hourly all year. An unsynced clock passes month 0,
  which used to land in the winter branch; it now shows grass like every other state.
- **Consequence.** The `month` parameter is unused (kept for the signature, `(void)month`). `test_info`'s Hot assertion moved from 31 °C to
  33 °C (31 and 32 are now Clear); no test was deleted.

## D16. Smaller decisions that shaped the code

| Decision | Reason |
|---|---|
| `port/sdkconfig.defaults` byte-identical to stage 1's | It is the startup path proven on hardware; a crash before `app_main` is a brick (`SAFETY.md`) |
| App descriptor version stays "0.1"; the firmware version is `FW_VERSION` / `VER` (`port/main/CMakeLists.txt:27`, `main.c:41`) | Changing `CONFIG_APP_PROJECT_VER` would change sdkconfig |
| Safety decisions extracted into pure C (`safety_core.c`, `6b8fd35`) | So they can be mutation-tested without the IDF |
| Per-image trial by ELF SHA stored in NVS `kept_sha` | A rebuilt image is a new risk even if the old one was kept |
| Settings in our NVS namespace `deskclock`, not in stock's raw flash sectors | Never write stock flash (`DcStore`, caps 800 B / 1664 B) |
| `backup-fw/` is a separate firmware, not a feature of the main image | The main release image then has no flash reader |
| Backup firmware source lives in `backup-fw/` so `backup/` (the private dump) is ignored as a whole | An earlier docs pass had weakened the ignore to `*.bin` patterns; ignoring the whole directory leaves no gap (`7a7ee6d`) |
| Kept build clears the crash counter after 600 s | Rare crashes weeks apart must not add up |
| No OTA updater in our image | See `SAFETY.md` section 5 |
| mDNS is a stub (`claude-clock.local` does not exist) | Not ported; users address the clock by IP and reserve it in the router |
| Calendar and alerts stay on the host side | They need HTTPS; the host sends results to the clock |
| Lint is report-only except project gate (d) | A backlog of style findings must not block safety fixes (`LINT-REPORT.md`) |
