#!/bin/bash
# Screenshots of the 12 h clock mode: every face at 14:05 (2:05 PM), every face and the night screen around midnight (12:30 AM), and
# four faces in 24 h for comparison (names h12-<face>[-<time>].png, h24-<face>.png). Pairs with the simulator like sg_shots.sh (loopback-only network namespace). The wall clock is steered
# with a POSIX TZ whose offset makes the clock's local time the wanted HH:MM, so no time-forcing code is needed. Usage: h12_shots.sh [shots-dir]
set -u
if [ -z "${SIM_NETNS:-}" ]; then
    if unshare -rn true 2>/dev/null; then SIM_NETNS=1 exec unshare -rn sh -c 'ip link set lo up && exec "$0" "$@"' "$0" "$@"; fi
fi
SIM=$(cd "$(dirname "$0")" && pwd)
SHOTS=${1:-$SIM/shots}
FH=$SIM/fakehome; STATE=$SIM/state-h12; LOG=$STATE/sim.log
CC=$SIM/hostbin/claude-clock-linux-amd64
API=http://127.0.0.1:${SIM_PORT:-8080}; VIEW=http://127.0.0.1:${SIM_VIEW_PORT:-8081}
hostrun() { env -i PATH=/usr/bin:/bin HOME="$FH" XDG_CONFIG_HOME="$FH/.config" CLAUDE_CONFIG_DIR="$FH/.claude" TZ=Asia/Singapore "$@"; }
curl -sf $API/status >/dev/null && { echo "something already answers on $API" >&2; exit 1; }
mkdir -p "$SHOTS" "$FH"; rm -rf "$STATE" "$FH/.config"; mkdir -p "$STATE"
SIM_STATE=$STATE "$SIM/build/deskclock-sim" > "$LOG" 2>&1 &
SIMPID=$!; trap 'kill $SIMPID 2>/dev/null; rm -rf "$STATE"' EXIT
for i in $(seq 50); do curl -sf $API/status >/dev/null && break; sleep 0.2; done
{ for i in $(seq 40); do sleep 0.25; c=$(grep -o 'pairing code: .*' "$LOG" | tail -1 | cut -d' ' -f3); [ -n "$c" ] && { sleep 0.6; echo "$c"; break; }; done; } | hostrun "$CC" setup --ip 127.0.0.1:${SIM_PORT:-8080} --yes >/dev/null
TOKEN=$(python3 -I -c 'import json,sys;print(json.load(open(sys.argv[1]))["token"])' "$FH/.config/claude-clock/config.json")
P() { curl -s -X POST -H "X-Clock-Token: $TOKEN" -H 'Content-Type: application/json' -d "$2" "$API$1"; }
fail=0
pf() { if [ "$1" = 0 ]; then echo "PASS: $2"; else echo "FAIL: $2"; fail=1; fi; }
# at HH MM: a TZ whose local time is HH:MM right now (the minute can roll over while a shot is taken: the clock redraws, the shot is of the new minute)
at() {
    local u d; u=$(date -u +%H:%M); d=$(( (10#$1 * 60 + 10#$2) - (10#${u%:*} * 60 + 10#${u#*:}) ))
    while [ $d -le -720 ]; do d=$((d + 1440)); done; while [ $d -gt 840 ]; do d=$((d - 1440)); done
    local a=${d#-}; local sgn=-; [ $d -lt 0 ] && sgn=+
    P /api/settings "$(printf '{"tz":"XXX%s%d:%02d"}' $sgn $((a / 60)) $((a % 60)))" >/dev/null
}
shot() { sleep ${DELAY:-1.6}; curl -s "$VIEW/screen.png" -o "$SHOTS/$1.png"; echo "shot $1"; }
P /api/settings '{"night":"off"}' >/dev/null
echo "== GET /api/clock: $(curl -s $API/api/clock)"
curl -s $API/api/clock | grep -q '"h12":true'; pf $? "default is 12 h"
curl -s -o /dev/null -w '%{http_code}' -X POST -H 'Content-Type: application/json' -d '{"h12":false}' $API/api/clock | grep -q 401; pf $? "POST without the token: 401"
curl -s $API/api/clock | grep -q '"h12":true'; pf $? "...and the mode is unchanged"
P /api/clock '{"h12":1}' | grep -q h12; pf $? "a non-boolean: error"
P /api/clock '{"h12":1}' | grep -q error; pf $? "...says error"
FACES=(classic minimal pixel segment flip terminal binary)   # settings "face" 0..6
face() { P /api/settings "{\"face\":\"$1\"}" >/dev/null; shot $2-${FACES[$1]}${3:-}; }
# the terminal face goes last in each mode: upstream's prompt line leaves one row of ghost pixels (y 25) behind when another face follows
at 14 5
for f in 0 1 2 3 4 6; do face $f h12; done
at 0 30
for f in 0 1 2 3 4 6; do face $f h12 -0030; done
P /api/settings '{"face":"0","night":"23-7"}' >/dev/null
at 23 40; shot h12-night-pm; at 0 30; shot h12-night-am
P /api/settings '{"night":"off"}' >/dev/null
at 11 41; face 2 h12 -1141
P /api/clock '{"h12":false}' | grep -q '"h12":false'; pf $? "POST with the token: 24 h"
curl -s $API/api/clock | grep -q '"h12":false'; pf $? "GET agrees"
at 14 5
for f in 0 2 6; do face $f h24; done
P /api/clock '{"h12":true}' | grep -q '"h12":true'; pf $? "POST with the token: back to 12 h"
at 14 5; face 5 h12
at 0 30; face 5 h12 -0030
P /api/clock '{"h12":false}' >/dev/null; at 14 5; face 5 h24
P /api/clock '{"h12":true}' >/dev/null
[ $fail = 0 ] && echo "h12 shots: all checks passed" || { echo "h12 shots: FAILED"; exit 1; }
