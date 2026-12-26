#!/usr/bin/env bash
# Usage: port/tests/smoke.sh [le|be]. From the title screen: Take A Ride, Miami, by day, then
# drive. Passes when the player's car has moved. Pictures of the menus in the run directory
# (shot<frame>.ppm), log in <le|be>.log.
T="$(cd "$(dirname "$0")" && pwd)"
n="${1:-le}"
RUN="${HOST_RUN:-$T/../../../game/run}"
"$T/prepare.sh" || exit 1
export HOST_RUN="$RUN" HOST_VERBOSE=1 HOST_FRAMES=1500 HOST_SHOT="190 400 500 600"
export HOST_KEYS="200:left 260:left 320:left 420:return 540:return 660:return 780:return 1100-1500:apostrophe"
"$T/../host/run.sh" "$n" || exit 1
last="$(grep '^host: frame' "$RUN/$n.log" | tail -n 1)"
echo "$last"
awk -v l="$last" 'BEGIN { split(l, a, "player "); split(a[2], p, " "); # it starts at z 6699392
	exit !(p[3] > 0 && p[3] < 6600000) }' &&
	echo "$n: OK" || { echo "$n: FAIL, the car did not move"; exit 1; }
