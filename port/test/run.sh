#!/bin/sh
# Host tests: upstream's native tests (from the PATCHED copy of upstream/firmware/test: patch 0015 amends them to English only) plus ours in port/test/test_*.
# Unity comes from ESP-IDF (IDF_PATH or ~/esp/esp-idf). Usage: [SAN=address,undefined] run.sh [OUTDIR]   (default /tmp/dc-tests)
# SAN builds our own tests (not upstream's) with that sanitizer.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$HERE/../..
OUT=${1:-/tmp/dc-tests}
UNITY=${IDF_PATH:-$HOME/esp/esp-idf}/components/unity/unity/src
mkdir -p "$OUT"
"$ROOT/port/patches/apply.sh" "$OUT/up"
UP=$OUT/up
gcc -c -O1 -I"$UNITY" "$UNITY/unity.c" -o "$OUT/unity.o"
# upstream's tests see exactly the includes they were written for (the shim would shadow fonts.h); ours get the shims FIRST (the
# port's English font subset, not upstream's fonts.h)
CXX="-std=gnu++17 -O1 -w -I$UP/lib/model -I$UP/include -I$ROOT/port/weather -I$UNITY"
# flags: extra compile flags of a test dir (test_http: ArduinoJson's pool sized like on the 32-bit device, 1 KB, for the heap measurement)
SAN_FL="${SAN:+-g -fsanitize=$SAN -fno-sanitize-recover=all -fno-omit-frame-pointer}"   # a sanitizer report aborts the test (it must not just print)
SHIM="-DARDUINO=10607 -I$ROOT/sim/shim -I$ROOT/sim/third_party/ArduinoJson $SAN_FL"
total=0; failed=0
run() {  # name, dir, flags, extra sources...
    n=$1; d=$2; fl=$3; shift 3
    rm -f "$OUT/$n"
    g++ $fl $CXX -I"$d" "$d/test_main.cpp" "$UP"/lib/model/*.cpp "$ROOT/port/weather/forecast.cpp" "$@" "$OUT/unity.o" -o "$OUT/$n" -lpthread || { echo "$n: COMPILE FAILED"; exit 1; }
    r=$("$OUT/$n" | tail -3 | sed -n 2p)
    echo "$n: $r"
    case "$r" in *" Tests "*" Failures "*) ;; *) echo "$n: NO UNITY SUMMARY (crashed or sanitizer abort)"; failed=$((failed + 1)); return 0;; esac
    t=$(echo "$r" | cut -d' ' -f1); f=$(echo "$r" | cut -d' ' -f3)
    total=$((total + t)); failed=$((failed + f))
}
echo "== upstream tests (patched sources)"
[ -n "$ONLY" ] || for d in "$UP"/test/test_*; do run "up_$(basename "$d")" "$d" ""; done   # ONLY=<substring>: just our test dirs matching it
up_total=$total
echo "upstream total: $up_total tests, $failed failed"
echo "== port tests"
# slideshow fixtures: generated pictures (ImageMagick) and a LittleFS image of them, built by a host tool that links lfs WITHOUT LFS_READONLY
if command -v convert >/dev/null; then
    sh "$HERE/slide_fixtures/mkimg.sh" "$OUT/slidefix"
    export SLIDE_FIX="$OUT/slidefix"
fi
for d in "$HERE"/test_*${ONLY:+$ONLY*}; do
    src=; for f in $(cat "$d/sources" 2>/dev/null); do src="$src $ROOT/$f"; done  # sources: repo-relative extra files to link
    fl=$(cat "$d/flags" 2>/dev/null | sed "s|@ROOT@|$ROOT|g")                      # flags: @ROOT@ = the repo root
    # csources: repo-relative C files (vendored libraries), built with gcc (not as C++) with cflags and the sanitizer
    for f in $(cat "$d/csources" 2>/dev/null); do
        o="$OUT/c_$(basename "$d")_$(basename "$f" .c).o"
        gcc -c -w -O1 $(cat "$d/cflags" 2>/dev/null | sed "s|@ROOT@|$ROOT|g") $SAN_FL "$ROOT/$f" -o "$o"; src="$src $o"
    done
    run "$(basename "$d")" "$d" "$SHIM $fl" $src
done
r=$(python3 -I "$HERE/gen_table_test.py" | tail -1); echo "$r"   # holidays/gen_table.py (stdlib python)
t=$(echo "$r" | cut -d' ' -f2); f=$(echo "$r" | cut -d' ' -f4)
total=$((total + t)); failed=$((failed + f))
echo "all: $total tests, $failed failed (upstream $up_total, ours $((total - up_total)))"
[ "$failed" = 0 ]
