#!/bin/bash
# End-to-end check: real upstream claude-clock host program (sim/hostbin, release v1.3.2) against the simulator,
# isolated in sim/fakehome. Usage: scenario.sh [simulator-binary] [shots-dir]
set -u
# Run inside a network namespace that has only a loopback (unprivileged user namespace): nothing the simulator, the fixture server
# or the real claude-clock host program do can leave this machine. SIM_NETNS=0 to skip (then only 127.0.0.1 is used by design).
if [ -z "${SIM_NETNS:-}" ]; then
    if unshare -rn true 2>/dev/null; then SIM_NETNS=1 exec unshare -rn sh -c 'ip link set lo up && exec "$0" "$@"' "$0" "$@"; fi
    SIM_NETNS=0
fi
SIM=$(cd "$(dirname "$0")" && pwd)
BIN=${1:-$SIM/build/deskclock-sim}
SHOTS=${2:-$SIM/shots}
FH=$SIM/fakehome
CC=$SIM/hostbin/claude-clock-linux-amd64
API=http://127.0.0.1:${SIM_PORT:-8080}
VIEW=http://127.0.0.1:${SIM_VIEW_PORT:-8081}
STATE=$SIM/state
LOG=$SIM/state/sim.log
FIXPORT=${SIM_FIXTURE_PORT:-8090}

# The host program sees ONLY the fake home: nothing is inherited from the real environment.
# SIM_HOST_TZ (default Asia/Singapore) sets the host program's timezone, which it hands to the clock: outside the clock's night
# hours (23-7 local) the shots show the clock face instead of the sleep screen, so pick a zone where it is daytime now.
hostrun() { env -i PATH=/usr/bin:/bin HOME="$FH" XDG_CONFIG_HOME="$FH/.config" CLAUDE_CONFIG_DIR="$FH/.claude" TZ=${SIM_HOST_TZ:-Asia/Singapore} "$@"; }
shot() { sleep ${DELAY:-1.3}; curl -s "$VIEW/screen.png" -o "$SHOTS/$1.png" && echo "shot $1: $(curl -s $API/status | python3 -c 'import sys,json;d=json.load(sys.stdin);print("screen=%s sessions=%d busy=%d h5=%d d7=%d" % (d["screen"],d["sessions"],d["busy"],d["h5"],d["d7"]))')"; }
event() { printf '%s' "$1" | hostrun "$CC" hook; }

FIXPID=
if [ "$SIM_NETNS" = 1 ]; then
    echo "network namespace: loopback only; an outside address answers: $(python3 -I -c 'import socket;s=socket.socket();s.settimeout(2)
try: s.connect(("1.1.1.1",80)); print("CONNECTED")
except OSError as e: print("unreachable (errno %d)" % e.errno)')"
else echo "no network namespace (unshare -rn unavailable): relying on 127.0.0.1-only addresses"; fi
curl -sf $API/status >/dev/null && { echo "something already answers on $API (a stale simulator?): stop it first" >&2; exit 1; }
mkdir -p "$SHOTS" "$STATE"
rm -rf "$FH" "$STATE/flash.bin" "$STATE/rtc.bin"
mkdir -p "$FH/proj/demo"
realcfg() { { find ~/.claude -maxdepth 1 -name 'settings.json*' -exec sha256sum {} +; find ~/.config/claude-clock -name 'config.json' -exec sha256sum {} +; } 2>/dev/null | sort | sha256sum; }  # content only: a real claude-clock hook of a live Claude Code session rewrites its *.stamp files
before=$(realcfg)

# the stock photo partition of the slideshow phase: generated test pictures (never real photos) in a LittleFS image, opened read-only
sh "$SIM/../port/test/slide_fixtures/mkimg.sh" "$STATE/slidefix" >/dev/null 2>&1 || echo "!! could not build the slideshow test image (ImageMagick/gcc?)"
IMG0=$(sha256sum "$STATE/slidefix/photos.img" 2>/dev/null | cut -d' ' -f1)

# api.openweathermap.org goes to the local fixture server below; every other host is refused by the simulator's HTTP client.
SIM_LFS=$STATE/slidefix/photos.img SIM_HTTP_REDIRECT=127.0.0.1:$FIXPORT SIM_STATE=$STATE "$BIN" > "$LOG" 2>&1 &
SIMPID=$!
trap 'kill $SIMPID $FIXPID 2>/dev/null' EXIT
for i in $(seq 50); do curl -sf $API/status >/dev/null && break; sleep 0.2; done
echo "== GET /status"; curl -s $API/status; echo
shot 00-boot

echo "== setup (pairing, answers the code prompt from the simulator's stdout)"
{ for i in $(seq 40); do sleep 0.25; c=$(grep -o 'pairing code: .*' "$LOG" | tail -1 | cut -d' ' -f3); [ -n "$c" ] && { sleep 0.6; echo "$c"; break; }; done; } | hostrun "$CC" setup --ip 127.0.0.1:${SIM_PORT:-8080} --yes &
SETUP=$!
for i in $(seq 40); do grep -q 'pairing code' "$LOG" && break; sleep 0.25; done
sleep 0.4; curl -s "$VIEW/screen.png" -o "$SHOTS/01-pairing-code.png"; echo "shot 01-pairing-code (code in log: $(grep -o 'pairing code: .*' "$LOG" | tail -1))"
wait $SETUP
# Never let a failed send fall back to the host program's LAN discovery (mDNS name + /24 scan): drop the mDNS name.
python3 -I -c 'import json,sys;p=sys.argv[1];d=json.load(open(p));d.pop("host",None);json.dump(d,open(p,"w"),indent=2)' "$FH/.config/claude-clock/config.json"
echo "== config written under fakehome:"; find "$FH" -type f | sed "s|$FH/||"
shot 02-paired-clock

echo "== claude-clock say"
hostrun "$CC" say "Build done" "all 153 tests pass"; echo "say exit=$?"
shot 03-say-build-done
hostrun "$CC" say off; echo "say off exit=$?"
SID=11111111-aaaa-bbbb-cccc-000000000001
J() { printf '{"session_id":"%s","cwd":"%s/proj/demo",%s}' "$SID" "$FH" "$1"; }
echo "== hook events"
event "$(J '"hook_event_name":"SessionStart"')"
event "$(J '"hook_event_name":"UserPromptSubmit","prompt":"fix the flaky parser test"')"
shot 04-prompt-submit
event "$(J '"hook_event_name":"PreToolUse","tool_name":"Bash","tool_input":{"command":"npm test -- --watch=false"}')"
shot 05-pretooluse-bash
event "$(J '"hook_event_name":"PostToolUse","tool_name":"Bash","tool_input":{"command":"npm test -- --watch=false"}')"
event "$(J '"hook_event_name":"PreToolUse","tool_name":"Edit","tool_input":{"file_path":"/src/parser.ts"}')"
shot 06-pretooluse-edit
event "$(J '"hook_event_name":"Notification","notification_type":"permission_prompt"')"
shot 07-notification-permission
event "$(J '"hook_event_name":"PreToolUse","tool_name":"Bash","tool_input":{"command":"git push origin main"}}')"
event "$(J '"hook_event_name":"Stop"')"
shot 08-stop
echo "== statusline with rate limits"
NOW=$(date +%s)
printf '{"session_id":"%s","rate_limits":{"five_hour":{"used_percentage":42,"resets_at":%d},"seven_day":{"used_percentage":71,"resets_at":%d}},"context_window":{"used_percentage":35}}' \
  "$SID" $((NOW+10800)) $((NOW+259200)) | hostrun "$CC" statusline
shot 09-statusline-limits
echo "== claude-clock status"; hostrun "$CC" status
event "$(J '"hook_event_name":"StopFailure","error":"rate_limit"')"
DELAY=6 shot 10-stopfailure-limit
event "$(J '"hook_event_name":"SessionEnd"')"
shot 11-session-end

# ---- weather: now + 5 days on the info line, from the fixture server (no real call is ever made) ----
card() { curl -s $API/status | python3 -I -c 'import sys,json;print(json.load(sys.stdin)["card"])'; }
# shotcard NAME REGEX: the info card rotates every 5 s; wait for the item whose first line matches, then shoot it
shotcard() {
    for i in $(seq 160); do c=$(card); echo "$c" | grep -Eq "$2" && break; sleep 0.25; done
    sleep 0.5; curl -s "$VIEW/screen.png" -o "$SHOTS/$1.png"; echo "shot $1: card=[$(card)]"
}
DAYRE="^(Sun|Mon|Tue|Wed|Thu|Fri|Sat) -?[0-9]+.*/"
# cardsfor SECONDS: every different card seen in that time
cardsfor() { last=; for i in $(seq $(($1 * 4))); do c=$(card); [ "$c" != "$last" ] && { echo "  card: $c"; last=$c; }; sleep 0.25; done; }
fixture() { python3 -I "$SIM/tools/fixture_server.py" --port $FIXPORT ${1:-} > "$SIM/state/fixture.log" 2>&1 & FIXPID=$!; for i in $(seq 30); do curl -s -o /dev/null "http://127.0.0.1:$FIXPORT/x" && break; sleep 0.2; done; }
echo "== weather phase (fixture server on 127.0.0.1:$FIXPORT)"
# the limit screen of the StopFailure above would hide the info card: the usage window "resets", the clock face is back
# (another session: the host program sends one statusline per session every 30 s at most)
printf '{"session_id":"%s","rate_limits":{"five_hour":{"used_percentage":3,"resets_at":%d},"seven_day":{"used_percentage":71,"resets_at":%d}}}' \
  22222222-aaaa-bbbb-cccc-000000000001 $((NOW+18000)) $((NOW+259200)) | hostrun "$CC" statusline
shot 12a-clock-face-back
fixture
hostrun "$CC" config --weather-key 0123456789abcdef0123456789abcdef; echo "config key exit=$?"
hostrun "$CC" config --city 1.29,103.85; echo "config city exit=$?"
for i in $(seq 60); do curl -s $API/status | grep -q '"weather":"[+0-9-]' && grep -q 'forecast?units=metric&lat=1.29&lon=103.85&appid=\*\*\* 200' "$SIM/state/fixture.log" && break; sleep 0.5; done
echo "== requests the fixture saw:"; cat "$SIM/state/fixture.log"
shotcard 12-weather-now '^\+?[0-9-]+. [a-z]'
# the days come in order after the weather card: shoot each one when it shows, the next is 5 s behind
prev=
for d in 1 2 3 4 5; do
    for i in $(seq 160); do c=$(card); echo "$c" | grep -Eq "$DAYRE" && [ "$c" != "$prev" ] && break; sleep 0.25; done
    prev=$c; sleep 0.5; curl -s "$VIEW/screen.png" -o "$SHOTS/1$((2+d))-forecast-day$d.png"; echo "shot 1$((2+d))-forecast-day$d: card=[$(card)]"
done
echo "== a dry forecast: line 2 of the weather card is the humidity (fixture 78 %)"
kill $FIXPID; wait $FIXPID 2>/dev/null; fixture --dry
hostrun "$CC" config --city 1.30,103.85
for i in $(seq 40); do grep -q 'forecast?units=metric&lat=1.3&lon=103.85&appid=\*\*\* 200' "$SIM/state/fixture.log" && break; sleep 0.5; done
shotcard 12b-weather-humidity ' / feels \+34° · 78%$'
echo "== a rain forecast: the humidity takes the place of \"feels\" next to the hint"
kill $FIXPID; wait $FIXPID 2>/dev/null; fixture --wet
hostrun "$CC" config --city 1.31,103.85
for i in $(seq 40); do grep -q 'forecast?units=metric&lat=1.31&lon=103.85&appid=\*\*\* 200' "$SIM/state/fixture.log" && break; sleep 0.5; done
shotcard 12c-weather-humidity-rain ' / 78% · rain [0-9]+h$'
kill $FIXPID; wait $FIXPID 2>/dev/null; fixture
echo "== a cold place (snow, negative temperatures)"
hostrun "$CC" config --city 60.17,24.94
for i in $(seq 40); do card | grep -q '^+\?-[0-9]' && break; sleep 0.5; done
shotcard 18-cold-now '^-?[0-9]+. '
shotcard 19-cold-forecast "$DAYRE"
echo "== geocode through the clock (the settings page's call): -0.005,0.125 must read -0.01,0.13"
TOKEN=$(python3 -I -c 'import json,sys;print(json.load(open(sys.argv[1]))["token"])' "$FH/.config/claude-clock/config.json")
curl -s -X POST -H "X-Clock-Token: $TOKEN" "$API/api/geocode?q=edge"; echo
curl -s -X POST -H "X-Clock-Token: $TOKEN" "$API/api/geocode?q=singapore"; echo
echo "== chunked answers (a server that ignores HTTP/1.0)"
kill $FIXPID; wait $FIXPID 2>/dev/null; fixture --chunked
hostrun "$CC" config --city 1.29,103.85
for i in $(seq 40); do grep -q 'forecast?units=metric&lat=1.29&lon=103.85&appid=\*\*\* 200 .*chunked' "$SIM/state/fixture.log" && break; sleep 0.5; done
sleep 1; shotcard 20-forecast-chunked "$DAYRE"
echo "== weather off: the days go away at once"
hostrun "$CC" config --weather-key off
echo "cards over the next 12 s (no day may be among them):"; cardsfor 12 | tee "$SIM/state/cards-off.log"
grep -Eq "$DAYRE" "$SIM/state/cards-off.log" && echo "!! forecast days still shown after weather off" || echo "no forecast day shown after weather off"
echo "== requests the fixture saw (appid masked):"; cat "$SIM/state/fixture.log"
kill $FIXPID; FIXPID=

# ---- slideshow (stage 2c): after the clock face has been quiet, the enabled stock photos play read-only; any event ends it ----
echo "== slideshow phase (test pictures in $STATE/slidefix, SIM_LFS)"
SLP() { curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d "$1" $API/api/slideshow >/dev/null; }
SLG() { curl -s -H "X-Clock-Token: $TOKEN" $API/api/slideshow; }
slitem() { SLG | sed -n 's/.*"item":"\([^"]*\)".*/\1/p'; }
slactive() { SLG | grep -q '"active":true'; }
# waitfor SECONDS CMD...: polls every 0.1 s
waitfor() { n=$(($1 * 10)); shift; for i in $(seq $n); do "$@" && return 0; sleep 0.1; done; return 1; }
pf() { if [ "$1" = 0 ]; then echo "PASS: $2"; else echo "FAIL: $2"; fi; }
curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d '{"night":"off"}' $API/api/settings >/dev/null   # sleep hours off: the shots do not depend on the wall clock
echo "== 12 / 24 h clock mode (the shots of every face: h12_shots.sh)"
curl -s $API/api/clock | grep -q '"h12":true'; pf $? "12 h is the default"
curl -s -o /dev/null -w '%{http_code}' -X POST -H 'Content-Type: application/json' -d '{"h12":false}' $API/api/clock | grep -q 401; pf $? "POST /api/clock without the token: 401"
curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d '{"h12":false}' $API/api/clock | grep -q '"h12":false'; pf $? "POST with the token: 24 h"
curl -s $API/api/clock | grep -q '"h12":false'; pf $? "GET agrees"
curl -s -X POST -H "X-Clock-Token: $TOKEN" -d '{"h12":true}' $API/api/clock | grep -q '"error":"json"'; pf $? "a POST without Content-Type: application/json is a form body (400), so the guide's curl lines carry that header"
curl -s $API/api/clock | grep -q '"h12":false'; pf $? "...and changed nothing"
curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d '{"h12":true}' $API/api/clock | grep -q '"h12":true'; pf $? "back to 12 h"
curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d '{"bad":1}' $API/api/slideshow | grep -q ok; pf $? "an empty slideshow request is accepted"
curl -s -o /dev/null -w '%{http_code}' -X POST -H 'Content-Type: application/json' -d '{"on":true}' $API/api/slideshow | grep -q 401; pf $? "no token: 401"
curl -s -o /dev/null -w '%{http_code}' -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d '{"idle":1}' $API/api/slideshow | grep -q 400; pf $? "idle of 1 s: 400"
echo "state: $(SLG)"
SLP '{"on":true,"idle":5}'
SEEN=
T0=$(date +%s)
waitfor 25 slactive; pf $? "a run starts after 5 s of quiet clock face (took $(( $(date +%s) - T0 )) s)"
curl -s "$VIEW/screen.png" -o "$SHOTS/21-slideshow-first.png"
seen_jpg=0; seen_gif=0; seen_like=0; end=$(( $(date +%s) + 24 ))
while [ "$(date +%s)" -lt $end ]; do
    it=$(slitem)
    case " $SEEN " in *" $it "*) ;; *) [ -n "$it" ] && SEEN="$SEEN $it" ;; esac
    if [ "$it" = a_pattern.jpg ] && [ $seen_jpg = 0 ]; then seen_jpg=1; sleep 0.3; curl -s "$VIEW/screen.png" -o "$SHOTS/21-slideshow-jpeg.png"; echo "shot 21-slideshow-jpeg ($it)"; fi
    if [ "$it" = b_spaceman.gif ] && [ $seen_gif = 0 ]; then seen_gif=1; sleep 0.7; curl -s "$VIEW/screen.png" -o "$SHOTS/22-slideshow-gif-mid.png"; echo "shot 22-slideshow-gif-mid ($(slitem))"; fi
    if [ "$it" = c_like.gif ] && [ $seen_like = 0 ]; then seen_like=1; sleep 0.8; curl -s "$VIEW/screen.png" -o "$SHOTS/23-slideshow-like-gif.png"; echo "shot 23-slideshow-like-gif ($(slitem))"; fi
    sleep 0.1
done
echo "items seen:$SEEN"
for want in a_pattern.jpg b_spaceman.gif c_like.gif f_unlisted.jpg; do case " $SEEN " in *" $want "*) pf 0 "$want played";; *) pf 1 "$want played";; esac; done
for no in e_disabled.jpg d_progressive.jpg g_wrongsize.jpg h_dispose3.gif i_small.gif; do case " $SEEN " in *" $no "*) pf 1 "$no must not play";; *) pf 0 "$no skipped (disabled in photo_config.json, or unsupported)";; esac; done
slactive; pf $? "the run is still on (about a minute long)"
echo "== a Claude event interrupts at once"
event "$(J '"hook_event_name":"SessionStart"')"
event "$(J '"hook_event_name":"UserPromptSubmit","prompt":"fix the flaky parser test"')"
sleep 0.3
slactive; [ $? != 0 ]; pf $? "inactive 0.3 s after a Claude event"
sleep 1.2; curl -s "$VIEW/screen.png" -o "$SHOTS/24-slideshow-interrupted-by-event.png"
echo "shot 24-slideshow-interrupted-by-event: $(curl -s $API/status | python3 -I -c 'import sys,json;print(json.load(sys.stdin)["screen"])')"
event "$(J '"hook_event_name":"PreToolUse","tool_name":"Bash","tool_input":{"command":"ls"}}')"
sleep 7; slactive; [ $? != 0 ]; pf $? "no run while a session is working (7 s, idle delay is 5 s)"
event "$(J '"hook_event_name":"SessionEnd"')"
echo "== a say message interrupts too"
waitfor 25 slactive; pf $? "a new run starts once the face has been quiet again"
hostrun "$CC" say "Hello from the desk" "slideshow interrupt"; sleep 0.4
slactive; [ $? != 0 ]; pf $? "inactive 0.4 s after a say message"
sleep 1.3; curl -s "$VIEW/screen.png" -o "$SHOTS/25-slideshow-interrupted-by-say.png"; echo "shot 25-slideshow-interrupted-by-say"
sleep 7; slactive; [ $? != 0 ]; pf $? "no run while the message is pinned"
hostrun "$CC" say off
echo "== a run ends by itself after about a minute and the clock face is back"
waitfor 25 slactive; pf $? "a run starts again"
T1=$(date +%s)
waitfor 90 sh -c "! curl -s -H 'X-Clock-Token: $TOKEN' $API/api/slideshow | grep -q '\"active\":true'"; pf $? "the run ended by itself after $(( $(date +%s) - T1 )) s (expected 60..76)"
D=$(( $(date +%s) - T1 )); [ $D -ge 58 ] && [ $D -le 78 ]; pf $? "run length $D s is about a minute"
sleep 1.5; curl -s "$VIEW/screen.png" -o "$SHOTS/26-slideshow-ended-clock.png"; echo "shot 26-slideshow-ended-clock: $(curl -s $API/status | python3 -I -c 'import sys,json;print(json.load(sys.stdin)["screen"])')"
echo "== switched off: never"
SLP '{"on":false}'; sleep 9; slactive; [ $? != 0 ]; pf $? "no run with the slideshow switched off (9 s)"
SLP '{"on":true,"idle":600}'
echo "state: $(SLG)"
IMG1=$(sha256sum "$STATE/slidefix/photos.img" | cut -d' ' -f1); [ "$IMG0" = "$IMG1" ]; pf $? "the photo image is byte for byte what it was (read only)"
event "$(J '"hook_event_name":"SessionEnd"')"

echo "== (last: it leaves the clock in setup mode for 10 min, where the slideshow must not run) Wi-Fi setup mode (POST /api/wifi-setup): the rescue message, not upstream's QR for a Claude-Clock AP that does not exist on this port"
curl -s -X POST -H "X-Clock-Token: $TOKEN" "$API/api/wifi-setup"; echo
sleep 2; curl -s "$VIEW/screen.png" -o "$SHOTS/setup-rescue.png"; echo "shot setup-rescue: setup=$(curl -s $API/status | python3 -I -c 'import sys,json;print(json.load(sys.stdin)["setup"])')"

[ -e "$FH/.config/claude-clock/down.stamp" ] && echo "!! a send failed (down.stamp exists)" || echo "no failed sends (no down.stamp): host program never left 127.0.0.1"
after=$(realcfg)
[ "$before" = "$after" ] && echo "real ~/.claude and ~/.config/claude-clock untouched" || echo "!! REAL CONFIG CHANGED"
echo "== sim log"; cat "$LOG"
