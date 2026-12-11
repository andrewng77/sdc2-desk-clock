#!/bin/bash
# Repeatable lint gate for OUR code (port/main, port/weather, port/sg, port/slide, sim/shim, sim/*.cpp, port/test, python helpers).
# Upstream (upstream/ and the patched copy port/build/up) is linted for a summary count only, never gated.
#
#   (a) clang-tidy (esp-clang 19, firmware cross-flags from the idf compile_commands.json) + host clang-tidy for sim/tests
#   (b) cppcheck --enable=warning,performance,portability
#   (c) host builds (-fsyntax-only) with gcc -Wall -Wextra -Wshadow -Wconversion      -> report-only
#   (d) project checks, EACH FAILS THE GATE (exit 1): printf formats, sdkconfig equality, forbidden flash-writing symbols in the
#       release ELF, no new static constructors, no /home/ or secret strings in the release .bin, sdkconfig.defaults == stage1's
#   (a)-(c) and python are report-only: the counts are printed and LINT-REPORT.md ranks them by hand.
#
# Usage: scripts/lint.sh [--no-build] [--no-upstream]       Output: $LINT_OUT (default port/build/lint)
# Needs: ESP-IDF v5.5.1 (~/esp/esp-idf), esp-clang (idf_tools.py install esp-clang), `uv tool install clang-tidy cppcheck pyflakes`.
# A missing tool is reported SKIPPED and does not fail the gate; a failed (d) check does. Never touches a device.
set -u
export LC_ALL=C
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
cd "$ROOT"
MAIN=$(cd "$(git rev-parse --git-common-dir)/.." && pwd)        # primary checkout (stage1/sdkconfig and upstream/ live there)
OUT=${LINT_OUT:-$ROOT/port/build/lint}
BUILD=$ROOT/port/build
NOBUILD=0; NOUP=0
for a in "$@"; do case $a in --no-build) NOBUILD=1;; --no-upstream) NOUP=1;; *) echo "unknown arg $a" >&2; exit 2;; esac; done
export PATH="$HOME/.local/bin:$PATH"
HOSTCT=$HOME/.local/bin/clang-tidy   # the PyPI clang-tidy; ESP-IDF's export.sh puts esp-clang's (older) one first on PATH
mkdir -p "$OUT"; rm -f "$OUT"/*.txt
FAIL=0; SKIP=""
gate() { printf '  [%s] %s\n' "$1" "$2"; [ "$1" = FAIL ] && FAIL=$((FAIL + 1)); return 0; }
skip() { SKIP="$SKIP $1"; echo "  SKIPPED $1: $2"; }

# ---------------------------------------------------------------- environment / build
command -v idf.py >/dev/null 2>&1 || . "${IDF_PATH:-$HOME/esp/esp-idf}/export.sh" >/dev/null 2>&1
[ -e "$ROOT/upstream" ] || ln -s "$MAIN/upstream" "$ROOT/upstream"
if [ $NOBUILD = 0 ]; then
    echo "== build (idf.py build: gives compile_commands.json, the release ELF/.bin and the patched upstream copy)"
    (cd port && idf.py build >"$OUT/build.log" 2>&1) || { echo "idf.py build FAILED, see $OUT/build.log"; exit 3; }
fi
# always regenerate the full compile db (a previous `idf.py clang-check` leaves a filtered one behind)
(cd port && idf.py reconfigure >"$OUT/reconfigure.log" 2>&1) || { echo "idf.py reconfigure FAILED, see $OUT/reconfigure.log"; exit 3; }
ELF=$BUILD/deskclock.elf; BIN=$BUILD/deskclock.bin; UP=$BUILD/up
[ -f "$ELF" ] && [ -f "$BIN" ] && [ -f "$BUILD/compile_commands.json" ] || { echo "no build in $BUILD (run without --no-build)"; exit 3; }
ESPCLANG=$(ls -d "$HOME"/.espressif/tools/esp-clang/*/esp-clang/bin 2>/dev/null | tail -1)
NPROC=$(nproc)

# our firmware-compiled sources, and the full scope lists
FW_SRC="port/main/main.c port/main/safety_core.c port/main/dc_pure.cpp port/main/slide_part_idf.cpp port/main/port_main.cpp port/main/platform_idf.cpp port/main/tft_idf.cpp port/main/web_idf.cpp
 sim/shim/tft_core.cpp sim/shim/setup_stubs.cpp sim/shim/HttpClient.cpp port/weather/forecast.cpp port/sg/scenes_sg.cpp $(ls port/slide/*.cpp)"
HOST_SRC="sim/shim/slide_part_sim.cpp sim/shim/Arduino.cpp sim/shim/WebServer.cpp sim/shim/tft_sim.cpp sim/main.cpp sim/viewer.cpp"
TEST_SRC="port/test/test_forecast/test_main.cpp port/test/test_http/test_main.cpp port/test/test_sg/test_main.cpp port/test/safety/test_safety.c port/test/test_pure/test_main.cpp port/test/test_slide_policy/test_main.cpp port/test/test_slide_media/test_main.cpp"
HDRS=$(ls port/main/*.h port/weather/*.h port/sg/*.h port/slide/*.h sim/shim/*.h sim/*.h 2>/dev/null)

count() {  # file -> "N findings (M unique)" from clang-tidy/gcc style "path:line:col: warning: ... [check]" lines
    grep -E '^/.*:[0-9]+:[0-9]+: (warning|error):' "$1" 2>/dev/null | sed -E 's/: (warning|error):.*\[([^]]+)\]$/ \2/' | sort -u | wc -l
}
inscope() { grep -E "^$ROOT/(port/(main|weather|sg|slide|test)|sim/(shim|[^/]*\.cpp|[^/]*\.h))" ; }

# ---------------------------------------------------------------- (a) clang-tidy
echo "== (a) clang-tidy"
if [ -x "$ESPCLANG/clang-tidy" ]; then
    echo "  $("$ESPCLANG/clang-tidy" --version | sed -n 1p) (firmware), $([ -x "$HOSTCT" ] && "$HOSTCT" --version | sed -n 2p) (host)"
    # gcc compile db -> clang db: clang driver, riscv32 target, newlib/libstdc++ headers of the gcc toolchain, gcc-only flags dropped
    python3 - "$BUILD/compile_commands.json" "$OUT/cdb/compile_commands.json" "$ROOT" <<'PY'
import json, shlex, sys, os, glob
src, dst, root = sys.argv[1:4]
os.makedirs(os.path.dirname(dst), exist_ok=True)
drop = {'-freorder-blocks', '-fstrict-volatile-bitfields', '-fno-shrink-wrap', '-mdisable-hardware-div', '-nostartfiles', '-c'}
T = glob.glob(os.path.expanduser('~/.espressif/tools/riscv32-esp-elf/*/riscv32-esp-elf/riscv32-esp-elf'))[0]
cx = glob.glob(T + '/include/c++/*')[0]
SYS = ['-isystem', cx, '-isystem', cx + '/riscv32-esp-elf', '-isystem', T + '/include']
ours, ups = [], []
for e in json.load(open(src)):
    f = e['file']
    if f.endswith('/lib/model/scenes_sg.cpp'):          # our scene pack: lint the real source, not the copy under build/up
        f = root + '/port/sg/scenes_sg.cpp'
    a = shlex.split(e['command']); o = []; i = 1
    while i < len(a):
        x = a[i]
        if x == '-o': i += 2; continue
        if x in drop or x.startswith('-fdiagnostics-color') or x == e['file']: i += 1; continue
        o.append(x); i += 1
    cc = 'clang++' if f.endswith('.cpp') else 'clang'
    cmd = [cc, '--target=riscv32-esp-elf', '-mabi=ilp32'] + SYS + o + ['-Wno-unknown-warning-option', '-c', f]
    ent = {'directory': e['directory'], 'file': f, 'command': ' '.join(shlex.quote(x) for x in cmd)}
    rel = os.path.relpath(f, root)
    if rel.startswith(('port/main/', 'port/weather/', 'port/sg/', 'port/slide/', 'sim/shim/')): ours.append(ent)
    elif rel.startswith('port/build/up/'): ups.append(ent)
json.dump(ours, open(dst, 'w'), indent=1)
json.dump(ups, open(dst.replace('compile_commands', 'upstream_compile_commands'), 'w'), indent=1)
PY
    mkdir -p "$OUT/cdb-up"; cp "$OUT/cdb/upstream_compile_commands.json" "$OUT/cdb-up/compile_commands.json"
    ls "$OUT"/cdb/compile_commands.json >/dev/null && : > "$OUT/tidy-fw.txt"
    for f in $FW_SRC; do echo "$ROOT/$f"; done | xargs -P "$NPROC" -I{} sh -c '"$0"/clang-tidy -p "$1" --quiet "$2" 2>/dev/null' "$ESPCLANG" "$OUT/cdb" {} >> "$OUT/tidy-fw.txt"
    # host-side files (simulator shims, sim, tests): host clang-tidy 23 against the patched upstream includes (as -isystem so their warnings stay out)
    if [ -x "$HOSTCT" ]; then
        UNITY=${IDF_PATH:-$HOME/esp/esp-idf}/components/unity/unity/src
        H="-D_GNU_SOURCE -isystem /usr/include/x86_64-linux-gnu -DARDUINO=10607 -DSMOOTH_FONT=1 -DFW_VERSION=\"lint\" -DDC_DEV_BUILD -Isim/shim -Iport/weather -Iport/main -Iport/slide -Iport/third_party/littlefs -Iport/third_party/tjpgd -Iport/third_party/AnimatedGIF -Isim/third_party/ArduinoJson -isystem $UP/src -isystem $UP/lib/model -isystem $UP/include -isystem $UNITY"
        : > "$OUT/tidy-host.txt"
        # viewer.cpp is plain POSIX (upstream's include dir shadows system headers for it): minimal flags
        "$HOSTCT" --quiet sim/viewer.cpp -- -std=gnu++17 -D_GNU_SOURCE -isystem /usr/include/x86_64-linux-gnu -Isim/shim >> "$OUT/tidy-host.txt" 2>/dev/null
        for f in ${HOST_SRC/sim\/viewer.cpp/} port/weather/forecast.cpp port/test/test_forecast/test_main.cpp port/test/test_http/test_main.cpp port/test/test_sg/test_main.cpp port/test/test_pure/test_main.cpp port/test/test_slide_policy/test_main.cpp port/test/test_slide_media/test_main.cpp $(ls port/slide/*.cpp) port/main/dc_pure.cpp; do
            "$HOSTCT" --quiet "$f" -- -std=gnu++17 $H -DARDUINOJSON_SLOT_ID_SIZE=2 -DARDUINOJSON_POOL_CAPACITY=64 >> "$OUT/tidy-host.txt" 2>/dev/null
        done
        "$HOSTCT" --quiet port/test/safety/test_safety.c -- -std=c99 -Iport/main >> "$OUT/tidy-host.txt" 2>/dev/null
    else skip "clang-tidy(host)" "not installed (uv tool install clang-tidy)"; fi
    cat "$OUT/tidy-fw.txt" "$OUT/tidy-host.txt" 2>/dev/null | inscope > "$OUT/clang-tidy.txt"
    echo "  clang-tidy findings (our code, unique): $(count "$OUT/clang-tidy.txt")  [firmware $(count "$OUT/tidy-fw.txt" | tr -d '\n'), see $OUT/clang-tidy.txt]"
    grep -E ': (warning|error):' "$OUT/clang-tidy.txt" | grep -oE '\[[a-z0-9.,-]+\]$' | sort | uniq -c | sort -rn | head -12 | sed 's/^/    /'
    if [ $NOUP = 0 ]; then
        : > "$OUT/tidy-upstream.txt"
        python3 -c "import json;[print(e['file']) for e in json.load(open('$OUT/cdb-up/compile_commands.json'))]" | xargs -P "$NPROC" -I{} sh -c '"$0"/clang-tidy -p "$1" --quiet "$2" 2>/dev/null' "$ESPCLANG" "$OUT/cdb-up" {} >> "$OUT/tidy-upstream.txt"
        echo "  UPSTREAM (patched copy, summary only): $(grep -E "^$UP/.*: (warning|error):" "$OUT/tidy-upstream.txt" | sed -E 's/: (warning|error):.*\[([^]]+)\]$/ \2/' | sort -u | wc -l) clang-tidy findings"
    fi
else skip "clang-tidy(firmware)" "esp-clang missing (python \$IDF_PATH/tools/idf_tools.py install esp-clang)"; fi

# ---------------------------------------------------------------- (b) cppcheck
echo "== (b) cppcheck"
if command -v cppcheck >/dev/null; then
    echo "  $(cppcheck --version)"
    CPPC="cppcheck --enable=warning,performance,portability --inline-suppr --suppressions-list=$HERE/cppcheck.suppress -q --template={file}:{line}:{severity}:{id}:{message} --library=posix"
    # firmware sources, project mode (same -D/-I as the build; system headers not needed)
    $CPPC --suppress=missingIncludeSystem --project="$OUT/cdb/compile_commands.json" -j "$NPROC" 2> "$OUT/cppcheck-fw.txt"
    # host-only files and tests
    $CPPC --suppress=missingIncludeSystem -DARDUINO=10607 -DSMOOTH_FONT=1 -Isim/shim -Iport/weather -Iport/main -Isim/third_party/ArduinoJson -I"$UP/src" -I"$UP/lib/model" -I"$UP/include" \
        $HOST_SRC $TEST_SRC port/main/safety_core.c 2> "$OUT/cppcheck-host.txt"
    cat "$OUT/cppcheck-fw.txt" "$OUT/cppcheck-host.txt" | grep -vE "third_party" | grep -E "^(port/(main|weather|sg|slide|test)|sim/|$ROOT/(port/(main|weather|sg|slide|test)|sim/))" | sort -u > "$OUT/cppcheck.txt"
    echo "  cppcheck findings (our code, unique): $(wc -l < "$OUT/cppcheck.txt")  [see $OUT/cppcheck.txt]"
    cut -d: -f3-4 "$OUT/cppcheck.txt" | sort | uniq -c | sort -rn | head -10 | sed 's/^/    /'
    if [ $NOUP = 0 ]; then
        cppcheck --enable=warning,performance,portability -q --template='{file}:{line}:{severity}:{id}' --suppress=missingIncludeSystem -DARDUINO=10607 -DSMOOTH_FONT=1 \
            -Isim/shim -I"$UP/src" -I"$UP/lib/model" -I"$UP/include" -Isim/third_party/ArduinoJson "$UP/src" "$UP/lib/model" 2> "$OUT/cppcheck-upstream.txt"
        echo "  UPSTREAM (patched copy, summary only): $(grep -c "^$UP\|^port/build/up" "$OUT/cppcheck-upstream.txt") cppcheck findings"
    fi
else skip cppcheck "not installed (uv tool install cppcheck)"; fi

# ---------------------------------------------------------------- (c) host warnings (report-only)
echo "== (c) host compile warnings: gcc -Wall -Wextra -Wshadow -Wconversion -fsyntax-only (upstream headers are -isystem)"
UNITY=${IDF_PATH:-$HOME/esp/esp-idf}/components/unity/unity/src
W="-Wall -Wextra -Wshadow -Wconversion -Wformat=2 -Wundef -Wcast-align -Wnull-dereference -fsyntax-only"
HI="-DARDUINO=10607 -DSMOOTH_FONT=1 -DFW_VERSION=\"lint\" -DDC_DEV_BUILD -Isim/shim -Iport/weather -Iport/main -Iport/slide -Iport/third_party/littlefs -Iport/third_party/tjpgd -Iport/third_party/AnimatedGIF -isystem sim/third_party/ArduinoJson -isystem $UP/src -isystem $UP/lib/model -isystem $UP/include -isystem $UNITY"
: > "$OUT/gcc.txt"
for f in $HOST_SRC port/weather/forecast.cpp sim/shim/tft_core.cpp sim/shim/setup_stubs.cpp sim/shim/HttpClient.cpp port/main/port_main.cpp port/main/dc_pure.cpp port/sg/scenes_sg.cpp $(ls port/slide/*.cpp) port/test/test_forecast/test_main.cpp port/test/test_sg/test_main.cpp port/test/test_pure/test_main.cpp port/test/test_slide_policy/test_main.cpp port/test/test_slide_media/test_main.cpp; do
    g++ -std=gnu++17 $W $HI "$f" 2>&1 | sed "s#^\(sim\|port\)/#$ROOT/\1/#" >> "$OUT/gcc.txt"
done
g++ -std=gnu++17 $W $HI -DARDUINOJSON_SLOT_ID_SIZE=2 -DARDUINOJSON_POOL_CAPACITY=64 port/test/test_http/test_main.cpp 2>&1 | sed "s#^\(sim\|port\)/#$ROOT/\1/#" >> "$OUT/gcc.txt"
for f in port/main/safety_core.c port/test/safety/test_safety.c; do gcc -std=c99 -pedantic $W -Iport/main "$f" 2>&1 | sed "s#^\(sim\|port\)/#$ROOT/\1/#" >> "$OUT/gcc.txt"; done
# firmware files that need the IDF headers: the real cross-compile command from compile_commands.json, plus the extra warnings
python3 - "$BUILD/compile_commands.json" "$ROOT" >> "$OUT/gcc.txt" <<'PY'
import json, shlex, subprocess, sys, os
db, root = sys.argv[1:3]
want = ('port/main/main.c', 'port/main/safety_core.c', 'port/main/dc_pure.cpp', 'port/main/slide_part_idf.cpp', 'port/slide/slideshow.cpp', 'port/slide/slide_dec.cpp', 'port/slide/slide_fs.cpp', 'port/slide/slide_policy.cpp', 'port/main/port_main.cpp', 'port/main/platform_idf.cpp', 'port/main/tft_idf.cpp', 'port/main/web_idf.cpp',
        'sim/shim/tft_core.cpp', 'sim/shim/setup_stubs.cpp', 'sim/shim/HttpClient.cpp', 'port/weather/forecast.cpp')
for e in json.load(open(db)):
    if os.path.relpath(e['file'], root) not in want: continue
    a = shlex.split(e['command']); o = []; i = 0
    while i < len(a):
        if a[i] == '-o': i += 2; continue
        if a[i] in ('-c', '-fdiagnostics-color=always'): i += 1; continue
        o.append(a[i]); i += 1
    o += ['-Wshadow', '-Wconversion', '-Wformat=2', '-Wundef', '-Wnull-dereference', '-fsyntax-only', '-fdiagnostics-color=never', '-c', e['file']]
    r = subprocess.run(o, cwd=e['directory'], capture_output=True, text=True)
    sys.stdout.write(r.stderr)
PY
# safety_core.c is also built by the firmware; main.c / *_idf.cpp need IDF headers (covered by (a)).
inscope < "$OUT/gcc.txt" | grep -E ': warning:' | sort -u > "$OUT/gcc-ours.txt"
echo "  gcc warnings (our code, unique): $(wc -l < "$OUT/gcc-ours.txt")  [see $OUT/gcc-ours.txt]"
grep -oE '\[-W[a-z0-9=-]+\]$' "$OUT/gcc-ours.txt" | sort | uniq -c | sort -rn | head -10 | sed 's/^/    /'

# ---------------------------------------------------------------- python helpers
echo "== python: py_compile + pyflakes"
PY=$(ls holidays/*.py port/tools/*.py sim/tools/*.py port/test/*.py scripts/*.py 2>/dev/null)
python3 -B -c 'import sys; [compile(open(f).read(), f, "exec") for f in sys.argv[1:]]' $PY 2>"$OUT/pyflakes.txt" && echo "  py_compile OK ($(echo $PY | wc -w) files)" || { echo "  py_compile ERRORS"; }
if command -v pyflakes >/dev/null; then pyflakes $PY >> "$OUT/pyflakes.txt" 2>&1; echo "  pyflakes findings: $(wc -l < "$OUT/pyflakes.txt")"; else skip pyflakes "not installed (uv tool install pyflakes)"; fi

# ---------------------------------------------------------------- (d) project checks: each failing the gate
echo "== (d) project checks (gate)"
# d1: no %ll %z %j %f %e %g printf conversions in string literals of the firmware-compiled sources or the patched upstream
# (newlib-nano without float/long-long printf: those print nothing or the conversion text). Host-only sources are not checked.
python3 - $FW_SRC $(ls port/main/*.h port/weather/*.h port/sg/*.h port/slide/*.h sim/shim/*.h) $(find "$UP/src" "$UP/lib/model" "$UP/include" -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.h' \)) <<'PY' >"$OUT/formats.txt"
import re, sys
lit = re.compile(r'"(?:[^"\\\n]|\\.)*"')
conv = re.compile(r'%[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:ll|z|j|L?[feEgG]|l[feEgG])')
def strip_comment(line):
    q = False; i = 0
    while i < len(line):
        c = line[i]
        if c == '\\' and q: i += 2; continue
        if c == '"': q = not q
        elif c == '/' and not q and line[i:i+2] == '//': return line[:i]
        i += 1
    return line
for p in sys.argv[1:]:
    for n, line in enumerate(open(p, errors='replace'), 1):
        for m in lit.finditer(strip_comment(line)):
            if conv.search(m.group(0)):
                print(f"{p}:{n}: {line.strip()[:140]}")
                break
PY
n=$(wc -l < "$OUT/formats.txt"); [ "$n" = 0 ] && gate PASS "no %ll/%z/%j/%f/%e/%g format in firmware sources or patched upstream" || { gate FAIL "$n line(s) use a forbidden printf conversion (see $OUT/formats.txt)"; sed 's/^/        /' "$OUT/formats.txt" | head -20; }

# d2: sdkconfig identical to stage1's
S1=$ROOT/stage1; [ -f "$S1/sdkconfig" ] || S1=$MAIN/stage1
if [ -f "$ROOT/port/sdkconfig" ] && [ -f "$S1/sdkconfig" ]; then
    cmp -s "$ROOT/port/sdkconfig" "$S1/sdkconfig" && gate PASS "port/sdkconfig == stage1/sdkconfig" || gate FAIL "port/sdkconfig differs from $S1/sdkconfig"
else gate FAIL "sdkconfig missing (port: $([ -f port/sdkconfig ] && echo yes || echo no), stage1: $([ -f "$S1/sdkconfig" ] && echo yes || echo no))"; fi
# d6: sdkconfig.defaults unchanged vs stage1's
S1D=$ROOT/stage1/sdkconfig.defaults; [ -f "$S1D" ] || S1D=$MAIN/stage1/sdkconfig.defaults
cmp -s port/sdkconfig.defaults "$S1D" && gate PASS "port/sdkconfig.defaults == stage1/sdkconfig.defaults" || gate FAIL "port/sdkconfig.defaults differs from stage1's"

# d3/d4: symbols in the release ELF
NM=$(command -v riscv32-esp-elf-nm || ls "$HOME"/.espressif/tools/riscv32-esp-elf/*/riscv32-esp-elf/bin/riscv32-esp-elf-nm | tail -1)
"$NM" "$ELF" > "$OUT/nm.txt" 2>/dev/null
bad=$(grep -wE 'nvs_flash_erase|nvs_erase_all|esp_ota_begin|lfs_format|lfs_file_write|lfs_remove' "$OUT/nm.txt" || true)
[ -z "$bad" ] && gate PASS "no flash-erasing/writing symbols (nvs_flash_erase, nvs_erase_all, esp_ota_begin, lfs_format, lfs_file_write, lfs_remove) in the release ELF" || { gate FAIL "forbidden symbols in ELF"; echo "$bad" | sed 's/^/        /'; }
ALLOW=$HERE/global-ctors.allow
grep -oE '_GLOBAL__sub_I_.*' "$OUT/nm.txt" | sort -u > "$OUT/ctors.txt"
new=$(comm -13 <(grep -vE '^\s*(#|$)' "$ALLOW" | sort -u) "$OUT/ctors.txt")
[ -z "$new" ] && gate PASS "no new _GLOBAL__sub_I_* static constructors vs scripts/global-ctors.allow ($(wc -l < "$OUT/ctors.txt") present)" || { gate FAIL "new static constructor(s) not in $ALLOW:"; echo "$new" | sed 's/^/        /'; }

# d5: release .bin: no /home/, no value from a gitignored secrets.h
strings -n 4 "$BIN" > "$OUT/bin-strings.txt"
h=$(grep -c '/home/' "$OUT/bin-strings.txt" || true)
[ "$h" = 0 ] && gate PASS "release .bin has no '/home/' string" || { gate FAIL "$h '/home/' string(s) in $BIN"; grep -m5 '/home/' "$OUT/bin-strings.txt" | sed 's/^/        /'; }
sec=0; seen=0
for s in $(git ls-files -oi --exclude-standard 2>/dev/null | grep -E '(^|/)secrets\.h$') $(git status --ignored --short | sed -n 's/^!! //p' | grep -E 'secrets\.h$') "$MAIN/port/main/secrets.h"; do
    [ -f "$s" ] || [ -f "$ROOT/$s" ] || continue; f=$s; [ -f "$f" ] || f=$ROOT/$s; seen=1
    while IFS= read -r v; do
        [ ${#v} -ge 4 ] || continue
        grep -qF -- "$v" "$OUT/bin-strings.txt" && { gate FAIL "a string from $f appears in the .bin"; sec=1; }
    done < <(grep -oE '"[^"]+"' "$f" | tr -d '"')
done
[ $sec = 0 ] && gate PASS "release .bin carries no string from a gitignored secrets.h ($([ $seen = 1 ] && echo checked || echo 'none present'))"

# d7: Ukrainian text stays out of the release .bin (patch 0014). What remains is the holiday-card captions in scenes_a/b/c.cpp (the oblast list and
# " область" went with the air-raid alerts, patch 0020). COUNT of multi-letter Cyrillic UTF-8 runs. Non-zero proves the scan works; a different number means
# either a stale patched tree (L15: a new patch needs `idf.py reconfigure`) or a change to that data. Update EXPECT with the change.
CYR_EXPECT=17
cyr=$(python3 -I -c 'import re,sys; print(len(re.findall(rb"(?:[\xd0\xd1][\x80-\xbf]){2,}", open(sys.argv[1], "rb").read())))' "$BIN")
[ "$cyr" = "$CYR_EXPECT" ] && gate PASS "release .bin has $cyr multi-letter Cyrillic runs (holiday captions only)" || gate FAIL "release .bin has $cyr Cyrillic runs, expected $CYR_EXPECT (stale patched tree? run idf.py reconfigure)"

# ---------------------------------------------------------------- summary
echo "== summary"
printf '  clang-tidy %s | cppcheck %s | gcc %s | pyflakes %s | gate failures %s | skipped:%s\n' \
    "$([ -f "$OUT/clang-tidy.txt" ] && count "$OUT/clang-tidy.txt" || echo -)" "$([ -f "$OUT/cppcheck.txt" ] && wc -l < "$OUT/cppcheck.txt" || echo -)" \
    "$(wc -l < "$OUT/gcc-ours.txt")" "$(wc -l < "$OUT/pyflakes.txt")" "$FAIL" "${SKIP:- none}"
[ "$FAIL" = 0 ] && echo "GATE PASS" || echo "GATE FAIL"
[ "$FAIL" = 0 ]
