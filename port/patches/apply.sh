#!/bin/sh
# Usage: apply.sh DEST   - copies upstream/firmware/{src,lib/model,include,test} to DEST and applies port/patches/*.patch there
# (port/sg/*.{cpp,h} are copied in and the SG holiday table generated; patch -p1, paths relative to upstream/firmware). Upstream itself is never edited. Shared by the ESP-IDF build (CMake),
# the PC simulator (sim/Makefile) and the host tests, so all three compile the same sources. Skipped when DEST is current.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
UP=$HERE/../../upstream/firmware
DEST=$1
[ -n "$DEST" ] || { echo "usage: apply.sh DEST" >&2; exit 2; }
SG=$HERE/../sg; HOL=$HERE/../../holidays
STAMP=$( { cat "$HERE"/*.patch "$SG"/* "$HOL"/gen_table.py "$HOL"/sg/*.csv 2>/dev/null; (cd "$UP" && find src lib/model include test -type f -printf '%p %s %T@\n' | sort); } | sha1sum | cut -d' ' -f1)
[ "$(cat "$DEST/.stamp" 2>/dev/null)" = "$STAMP" ] && exit 0
rm -rf "$DEST"
mkdir -p "$DEST/lib"
cp -r "$UP/src" "$UP/include" "$DEST/"
cp -r "$UP/lib/model" "$DEST/lib/"
cp -r "$UP/test" "$DEST/"   # upstream tests too: run.sh builds them from here, so a patch can amend one without editing upstream/
# our scene pack (port/sg) and the holiday table generated from holidays/sg/*.csv join upstream's lib/model
cp "$SG"/*.cpp "$SG"/*.h "$DEST/lib/model/"
python3 -I "$HOL/gen_table.py" "$DEST/lib/model/sg_table.h" || { rm -rf "$DEST"; exit 1; }
for p in "$HERE"/*.patch; do
    [ -e "$p" ] || continue
    patch -p1 -s -d "$DEST" < "$p" || { echo "apply.sh: $p failed" >&2; rm -rf "$DEST"; exit 1; }
done
echo "$STAMP" > "$DEST/.stamp"
