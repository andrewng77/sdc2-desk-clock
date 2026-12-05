#!/bin/bash
# Screenshots of the Singapore holiday scenes: pairs with the simulator (like scenario.sh, loopback-only network namespace),
# then plays each scene through /api/preview-scene and saves the viewer's frame. Usage: sg_shots.sh [shots-dir]
# Frames: one mid-animation shot per scene (sg-<name>.png) at SG_TICKS (default 1.8 s after the start).
set -u
if [ -z "${SIM_NETNS:-}" ]; then
    if unshare -rn true 2>/dev/null; then SIM_NETNS=1 exec unshare -rn sh -c 'ip link set lo up && exec "$0" "$@"' "$0" "$@"; fi
fi
SIM=$(cd "$(dirname "$0")" && pwd)
SHOTS=${1:-$SIM/shots}
FH=$SIM/fakehome; STATE=$SIM/state-sg; LOG=$STATE/sim.log
CC=$SIM/hostbin/claude-clock-linux-amd64
API=http://127.0.0.1:${SIM_PORT:-8080}; VIEW=http://127.0.0.1:${SIM_VIEW_PORT:-8081}
hostrun() { env -i PATH=/usr/bin:/bin HOME="$FH" XDG_CONFIG_HOME="$FH/.config" CLAUDE_CONFIG_DIR="$FH/.claude" TZ=Asia/Singapore "$@"; }
curl -sf $API/status >/dev/null && { echo "something already answers on $API" >&2; exit 1; }
mkdir -p "$SHOTS" "$FH"; rm -rf "$STATE" "$FH/.config"; mkdir -p "$STATE"
SIM_STATE=$STATE "$SIM/build/deskclock-sim" > "$LOG" 2>&1 &
SIMPID=$!; trap 'kill $SIMPID 2>/dev/null' EXIT
for i in $(seq 50); do curl -sf $API/status >/dev/null && break; sleep 0.2; done
{ for i in $(seq 40); do sleep 0.25; c=$(grep -o 'pairing code: .*' "$LOG" | tail -1 | cut -d' ' -f3); [ -n "$c" ] && { sleep 0.6; echo "$c"; break; }; done; } | hostrun "$CC" setup --ip 127.0.0.1:${SIM_PORT:-8080} --yes >/dev/null
TOKEN=$(python3 -I -c 'import json,sys;print(json.load(open(sys.argv[1]))["token"])' "$FH/.config/claude-clock/config.json")
sleep 2
for n in ${SG_SCENES:-sg-cny sg-puasa sg-haji sg-vesak sg-national sg-deepavali sg-labour}; do
    curl -s -X POST -H "X-Clock-Token: $TOKEN" "$API/api/preview-scene?name=$n"; echo " $n"
    sleep ${SG_WAIT:-2.2}
    curl -s "$VIEW/screen.png" -o "$SHOTS/$n.png"
done
