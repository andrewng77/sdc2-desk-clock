# Releasing and sharing

The development repository must **never be pushed**. Its history holds built images with a Wi-Fi password inside (`LESSONS.md` L7). What is
shared is a fresh, history-free export of one commit, named `sdc2-desk-clock`, scanned by `tools/export_release.sh`.

## 1. Cut a release (vX.Y)

1. **Version.** Bump `FW_VERSION` in `port/main/CMakeLists.txt` (line 27) **and** `VER` in `port/main/main.c` (line 41). Leave
   `CONFIG_APP_PROJECT_VER` alone: it is in `sdkconfig.defaults` and must stay "0.1".
2. **CHANGELOG.md:** add a section for the version. Update `README.md` and `docs/SETUP-GUIDE.md` if behaviour changed.
3. **All gates** (`TESTING.md` section 2): G1-G14 (G15 is the export), from a clean `port/build`. Keep the observed numbers (image size, margin, test counts) for the
   release notes. A change in the safety constants or `safety_core.c` also needs the mutation run to stay at 100 %.
4. **Build the release image** (credentials-free, no flash reader):

   ```sh
   . ~/esp/esp-idf/export.sh
   cd port && rm -f main/secrets.h && idf.py -DDC_RELEASE=ON -DDC_DEV_BUILD=OFF build
   mkdir -p dist && cp build/deskclock.bin dist/SDC2_deskclock_vX.Y.bin
   ```

   Re-check G5-G10 **on that file**: size at most 778,240, `cmp` silent, `image_info` Chip ID 12 / DIO / 4 MB / 60m, `strings ... | grep -c "/home/"` is 0,
   `nm ... | grep -c -w flash_get` is 0. Keep the name `SDC2_deskclock_vX.Y.bin`: stock only accepts names starting with `SDC2`.
5. **Build the backup image** (only when `backup-fw/` changed, otherwise reuse the previous one): the gates in `TESTING.md` 2.3, then
   `cp backup-fw/build/deskclock_backup.bin port/dist/SDC2_deskclock_backup_vX.bin` (observed size 439,504).
6. **Checksums:** `cd port/dist && sha256sum SDC2_deskclock_*.bin > checksums.txt`.
7. **Commit** the source changes (images are ignored by `*.bin`). Tag: `git tag vX.Y`.

## 2. The pre-release checklist (known open items)

- [ ] `THIRD_PARTY_NOTICES.md` still says AnimatedGIF, littlefs and tjpgd are "Only if the planned photo slideshow lands (not in 0.3)". They are
      compiled into 0.5. Move them to "In the firmware image" (licences: AnimatedGIF Apache-2.0, littlefs BSD-3-Clause, tjpgd from esp_jpeg
      Apache-2.0: see `port/third_party/*/LICENSE*`). **Not fixed in this handbook pass** (outside its scope).
- [ ] `CLAUDE.md` says `nm ... | grep -c flash_get` is 0. On v0.5 that pattern gives 1 (it matches `esp_flash_get_physical_size`). Use
      `grep -c -w flash_get` (`TESTING.md` G10).
- [ ] The stale "stock bootloader rollback" comments (`LESSONS.md` L2) are known and left; do not edit `sdkconfig.defaults`.
- [ ] `sim/shots/scenario.log` contains absolute paths when freshly generated. Replace your home path with `<repo>` before committing a regenerated one
      (`sed -i "s#$PWD/#<repo>/#g" sim/shots/scenario.log`); the export scan refuses it otherwise.
- [ ] `README.md` and `docs/SETUP-GUIDE.md` use `https://github.com/andrewng77/sdc2-desk-clock` as a placeholder: put the real owner in the shared copy.
- [ ] Decide whether to keep `LINT-REPORT.md`'s branch-era wording ("branch `lint`"): harmless, but out of date.

## 3. Create the shared repository (history-free export)

```sh
EXPORT_ALLOW="andrewng77/sdc2-desk-clock" tools/export_release.sh ~/export-sdc2-desk-clock   # DEST must not exist or be empty; optional 2nd argument: a ref (default HEAD)
```

`EXPORT_ALLOW` is required from v0.12 on: `install/install.sh` and `install/install.ps1` carry the public repo's own
`owner/repo` path, and the owner's login is a substring of it, so the name scan refuses the export without it. Allowing the
one exact string `andrewng77/sdc2-desk-clock` covers every form that appears (bare, `github.com/...`,
`raw.githubusercontent.com/...`) and nothing else. Note also that the export archives **HEAD, not the working tree** -- commit
before exporting, or you will scan the previous commit and wonder why a fix did not take.

What it does (it never pushes and never adds a remote):

1. `git archive` of the ref into DEST: **tracked files only**, so `backup/`, `dist/`, `*.bin`, `secrets.h` (developer copy), build directories and
   `upstream/` cannot come along. It also removes `scripts/external_review.py` (development-only reviewer sender) and `.reviews`.
2. Scans every file, binaries included. It **refuses** (deletes the export, exit 1) when it finds: any `*.bin`, checksum, `clock-backup-*`, key or
   `.env*` file; a `secrets.h` other than the two allowed ones (`port/main/rt/secrets.h`, `sim/shim/secrets.h`) or one holding a Wi-Fi literal
   other than the dummy `sim-lan`; a home-directory path shape (a `home` or `Users` directory followed by a user name, or a Windows drive-letter Users path); a 192.168.x.y address other than
   the rescue AP's 192.168.4.x and the documentation example 192.168.1.50; any 10.x or 172.16-31 address; a MAC address; a Claude session link
   or trailer; a token or key pattern; an e-mail-like string outside vendored `third_party` and the Host-guard attack strings in `test_pure`; your login name, git user name or e-mail, or any
   word in `EXPORT_DENY="word1 word2"` (put your Wi-Fi name, family names and city of residence there).
3. Checks that `README.md`, `CLAUDE.md`, `LICENSE`, `docs/HANDBOOK.md` exist and `sdkconfig.defaults` equals stage 1's.
4. On success runs `git init` only: **no commit, no remote, no identity**. You commit with your own identity (check `git config user.name` first
   or the history-free repo will carry your name), create the GitHub repository yourself, and push yourself.

Manual equivalent (do not use it instead of the script, it has no scan):

```sh
mkdir ../export && git archive HEAD | tar -x -C ../export && cd ../export && git init -b main
```

**Final scan, in the export, by eye as well:** `grep -rIn -E "/home/|192\.168\.0\.|@" . | grep -v third_party`; open `docs/` and `sim/shots/` once.
Rerun the export after *every* fix; never edit the export by hand.

## 4. GitHub release assets

Create a release on the new repository for tag `vX.Y` and attach:

| Asset | From |
|---|---|
| `SDC2_deskclock_vX.Y.bin` | `port/dist/` (G4-G10 passed on this exact file) |
| `SDC2_deskclock_backup_vX.bin` | `port/dist/` |
| `checksums.txt` | `sha256sum` of both |
| `SDC2_deskclock_vX.Y-licenses.zip` | `zip -r SDC2_deskclock_vX.Y-licenses.zip LICENSE NOTICE-BINARY.md THIRD_PARTY_NOTICES.md port/third_party/licenses port/third_party/*/LICENSE* port/third_party/*/README.txt sim/third_party/ArduinoJson/LICENSE.txt` (from the tagged commit) |

**The licences zip is not optional.** MIT, BSD, the SIL OFL and Apache-2.0 require their notices to travel with binary copies;
`NOTICE-BINARY.md` lists every component linked into both images (taken from the linker maps). If the build adds or drops a library,
update `NOTICE-BINARY.md` first (`grep -oE '[A-Za-z0-9_+.-]+\.a\(' port/build/deskclock.map | sort -u`). Also paste the trademark line and
"provided AS IS, no warranty; flashing can brick the clock" into the release notes.

The release notes: the CHANGELOG section, the image size and margin, and the sentence "Install through the stock firmware's Firmware Update page;
keep the file name". Do not attach a backup of any clock, ever. The host program `claude-clock` comes from the original project's releases; do not
re-host it.

Checklist before pressing publish: `docs/COMPLIANCE.md` has no open "needs-owner-decision" item you have not decided; the export scan passed on the commit you tagged; the images were built from that same commit (rebuild from the
export if in doubt: the export builds with the same commands once `upstream/` is checked out at the pin, `DEV-SETUP.md` section 1).
