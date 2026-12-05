#!/bin/bash
# Screenshots of the festive overlays: one simulator run per date (SIM_DATE, sim shim only), loopback-only network namespace like
# sg_shots.sh. Saves festive-{cny,puasa,national,deepavali,none}.png. Usage: festive_shots.sh [shots-dir]
# The idle mascot sometimes plays a scene (no season layer then): up to FEST_TRIES frames are taken 2 s apart and the first that
# differs from a "scene" frame is kept; look at every shot anyway.
set -u
if [ -z "${SIM_NETNS:-}" ]; then
    if unshare -rn true 2>/dev/null; then SIM_NETNS=1 exec unshare -rn sh -c 'ip link set lo up && exec "$0" "$@"' "$0" "$@"; fi
fi
SIM=$(cd "$(dirname "$0")" && pwd)
SHOTS=${1:-$SIM/shots}
FH=$SIM/fakehome; STATE=$SIM/state-festive; LOG=$STATE/sim.log
CC=$SIM/hostbin/claude-clock-linux-amd64
API=http://127.0.0.1:${SIM_PORT:-8080}; VIEW=http://127.0.0.1:${SIM_VIEW_PORT:-8081}
hostrun() { env -i PATH=/usr/bin:/bin HOME="$FH" XDG_CONFIG_HOME="$FH/.config" CLAUDE_CONFIG_DIR="$FH/.claude" TZ=Asia/Singapore "$@"; }
mkdir -p "$SHOTS" "$FH"
CASES="cny:2027-02-10 puasa:2027-03-12 national:2027-08-05 deepavali:2027-10-25 none:2027-06-15"
for cs in ${FEST_CASES:-$CASES}; do
    name=${cs%%:*}; date=${cs#*:}
    curl -sf $API/status >/dev/null && { echo "something already answers on $API" >&2; exit 1; }
    rm -rf "$STATE" "$FH/.config"; mkdir -p "$STATE"
    SIM_DATE="${date}T12:00" SIM_STATE=$STATE "$SIM/build/deskclock-sim" > "$LOG" 2>&1 &
    SIMPID=$!
    for i in $(seq 50); do curl -sf $API/status >/dev/null && break; sleep 0.2; done
    { for i in $(seq 40); do sleep 0.25; c=$(grep -o 'pairing code: .*' "$LOG" | tail -1 | cut -d' ' -f3); [ -n "$c" ] && { sleep 0.6; echo "$c"; break; }; done; } | hostrun "$CC" setup --ip 127.0.0.1:${SIM_PORT:-8080} --yes >/dev/null
    sleep 3
    for t in $(seq ${FEST_TRIES:-6}); do
        curl -s "$VIEW/screen.png" -o "$SHOTS/festive-$name-$t.png"; sleep ${FEST_GAP:-1.7}
    done
    echo "$name $date -> $SHOTS/festive-$name-*.png"
    kill $SIMPID 2>/dev/null; wait $SIMPID 2>/dev/null; sleep 0.5
done
