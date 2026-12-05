#!/bin/bash
# Export a HISTORY-FREE copy of this repo for sharing, then scan it. Never pushes, never adds a remote.
#
#   tools/export_release.sh DEST [REF]        REF defaults to HEAD
#
# - DEST must not exist or must be an empty directory.
# - The export is `git archive REF` (tracked files only): no history, no ignored files (backup/, dist/, *.bin, secrets.h, build dirs).
# - A few tracked files are dropped on purpose (scripts/external_review.py: dev-only, stale scope).
# - Then the scan runs over EVERY file (binary ones too). On any hit the export is deleted and the script exits 1.
# - On success it runs `git init` (no commit, no remote, no identity). The sharer reviews, commits with their own identity and pushes.
# Extra words to refuse (case-insensitive), e.g. your Wi-Fi name or a family name:  EXPORT_DENY="word1 word2" tools/export_release.sh ...
# Exact strings allowed to contain a denied word (e.g. the public repo URL):  EXPORT_ALLOW="github.com/<owner>/sdc2-desk-clock"
# Your own login name and git user name/e-mail are refused automatically.
set -u
export LC_ALL=C
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
DEST=${1:-}; REF=${2:-HEAD}
[ -n "$DEST" ] || { echo "usage: $0 DEST [REF]" >&2; exit 2; }
if [ -e "$DEST" ]; then
    [ -d "$DEST" ] && [ -z "$(ls -A "$DEST")" ] || { echo "export: $DEST exists and is not an empty directory: refusing" >&2; exit 2; }
fi
mkdir -p "$DEST" || exit 2
DEST=$(cd "$DEST" && pwd)
case "$DEST/" in "$ROOT/"*) echo "export: DEST must be outside the repo" >&2; exit 2;; esac

cd "$ROOT" || exit 2
git rev-parse --verify -q "$REF^{commit}" >/dev/null || { echo "export: unknown ref $REF" >&2; exit 2; }
git archive "$REF" | tar -x -C "$DEST" || { echo "export: git archive failed" >&2; rm -rf "$DEST"; exit 1; }
rm -f "$DEST/scripts/external_review.py"        # dev-only sender: provider settings and scope belong to the development setup
rm -rf "$DEST/.reviews"

FAIL=0
fail() { echo "  FAIL: $*"; FAIL=$((FAIL + 1)); }
ok() { echo "  ok:   $*"; }
echo "export of $REF -> $DEST"

# 1. forbidden file names, anywhere in the tree
bad=$(cd "$DEST" && find . \( -name '*.bin' -o -name '*.sha256' -o -name 'clock-backup-*' -o -name '*.pem' -o -name '*.key' -o -name '.env*' \
      -o -name 'sdkconfig' -o -name 'sdkconfig.old' -o -type d \( -name backup -o -name dist -o -name build -o -name build-asan -o -name state -o -name hostbin -o -name fakehome -o -name .git \) \) -print)
[ -z "$bad" ] && ok "no *.bin, checksum, backup, dist, build, .env or key files" || fail "forbidden files: $(echo $bad | tr '\n' ' ')"

# 2. secrets.h: only the two tracked, harmless ones; their content is checked
sh=$(cd "$DEST" && find . -name 'secrets.h' -print | sort | tr '\n' ' ')
[ "$sh" = "./port/main/rt/secrets.h ./sim/shim/secrets.h " ] && ok "secrets.h: only the two allowed files" || fail "unexpected secrets.h set: $sh"
if grep -E 'define +WIFI_(SSID|PASS) +"' "$DEST/port/main/rt/secrets.h" >/dev/null 2>&1; then fail "port/main/rt/secrets.h defines a literal Wi-Fi value"; fi
if grep -E 'define +WIFI_(SSID|PASS) +"' "$DEST/sim/shim/secrets.h" | grep -v -E 'define +WIFI_SSID +"sim-lan"|define +WIFI_PASS +""' >/dev/null; then fail "sim/shim/secrets.h holds a value other than the dummy sim-lan"; else ok "secrets.h content is dummy/runtime only"; fi

# 3. content patterns over every file (grep -a: PNGs and other binaries too). Vendored third-party dirs are skipped for the e-mail check only.
scan() {  # label, regex [, extra grep args]
    local label=$1 re=$2; shift 2
    local hits
    hits=$(cd "$DEST" && grep -r -a -l -i -E --exclude=export_release.sh -e "$re" . 2>/dev/null)
    hits=$(echo "$hits" | sort -u | grep -v '^$' | tr '\n' ' ')
    [ -z "$hits" ] && ok "none: $label" || fail "$label in: $hits"
}
scan "home-directory paths"        '/home/[A-Za-z0-9_.-]+/|/Users/[A-Za-z0-9_.-]+/|[A-Za-z]:\\Users\\'
lan=$(cd "$DEST" && grep -r -a -o -h -E '192\.168\.[0-9]+\.[0-9]+' . 2>/dev/null | sort -u | grep -v -E '^192\.168\.4\.[0-9]+$|^192\.168\.(1\.(49|50|500)|001\.50)$' | tr '\n' ' ')
[ -z "$lan" ] && ok "LAN addresses: only the rescue AP (192.168.4.x) and the documentation example 192.168.1.50" || fail "other 192.168.x.y addresses present: $lan"
scan "10.x / 172.16-31 addresses"  '(^|[^0-9.])10\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}|172\.(1[6-9]|2[0-9]|3[01])\.[0-9]{1,3}\.[0-9]{1,3}'
scan "MAC addresses"               '([0-9a-f]{2}:){5}[0-9a-f]{2}'
scan "Claude session links"        'claude\.ai/code/session|session_[0-9A-Za-z]{20,}|Claude-Session'
scan "tokens and keys"             'ghp_[0-9A-Za-z]{20,}|github_pat_|sk-[A-Za-z0-9]{20,}|AKIA[0-9A-Z]{16}|-----BEGIN [A-Z ]*PRIVATE KEY|apikey *[:=] *[0-9a-f]{16,}|X-Clock-Token: *[0-9a-f]{16,}'
mails=$(cd "$DEST" && grep -r -a -I -l -E '[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+\.[A-Za-z]{2,}' . 2>/dev/null | grep -v -E '^\./(port|sim)/third_party/|^\./port/test/test_pure/' | grep -v '^$' | tr '\n' ' ')
[ -z "$mails" ] && ok "none: e-mail addresses (outside vendored third_party and the Host-guard attack strings in test_pure)" || fail "e-mail-like text in: $mails"

# 4. the person running this: login name, git user name and e-mail, plus EXPORT_DENY words
words="$USER $(git config user.name 2>/dev/null) $(git config user.email 2>/dev/null) ${EXPORT_DENY:-}"
for w in $words; do
    [ ${#w} -ge 4 ] || continue
    esc=$(printf '%s' "$w" | sed 's/[][\.*^$/+?(){}|]/\\&/g')
    # EXPORT_ALLOW: exact strings that may contain a denied word on purpose (e.g. the public repo URL github.com/<owner>/sdc2-desk-clock);
    # they are blanked out before the check, so the word anywhere else still fails.
    h=$(cd "$DEST" && grep -r -a -l -i -E -e "$esc" . 2>/dev/null | while read -r f; do
            t=$(cat "$f"); for a in ${EXPORT_ALLOW:-}; do t=${t//"$a"/}; done
            printf '%s' "$t" | grep -a -q -i -E -e "$esc" && printf '%s ' "$f"; done)
    [ -z "$h" ] && ok "name/denied word not present (${#w} chars)" || fail "a name or denied word (${#w} chars) appears in: $h"
done
for must in README.md CLAUDE.md LICENSE docs/HANDBOOK.md port/sdkconfig.defaults stage1/sdkconfig.defaults; do
    [ -e "$DEST/$must" ] || fail "missing $must"
done
cmp -s "$DEST/port/sdkconfig.defaults" "$DEST/stage1/sdkconfig.defaults" && ok "sdkconfig.defaults identical to stage 1" || fail "sdkconfig.defaults differs from stage 1"

if [ $FAIL -ne 0 ]; then
    echo "export REFUSED: $FAIL check(s) failed. $DEST was deleted."
    rm -rf "$DEST"
    exit 1
fi
git -C "$DEST" init -q -b main && echo "git init done (no commit, no remote, no identity)."
echo "export OK: $(cd "$DEST" && find . -path ./.git -prune -o -type f -print | wc -l) files."
echo "Next: review $DEST, commit with your own identity, create the GitHub repo yourself and push. This script never does."
