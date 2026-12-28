#!/usr/bin/env bash
# Usage: port/tests/details.sh [levels] [builds] [missions]. Take A Ride in the four cities by day and by night at the
# graphics levels 1 2 3: pictures (build-host/shots/d<level>_m<mission>.*), then what a frame takes. $JOBS games at a
# time, 3. HOST_DENSITY="32 16": the same cars and pedestrians at every level.
B="$(cd "$(dirname "$0")" && pwd)"; S="$B/../../build-host/shots"
levels="${1:-1 2 3}"; builds="${2:-vk be}"; missions="${3:-46 47 48 49 146 147 148 149}"
export HOST_WATCH=1 HOST_SHOT="${HOST_SHOT:-200 420 640}" HOST_KEYS="${HOST_KEYS:-5-9999:apostrophe 150-190:z 260-300:x 380-420:z 480-500:slash}"
for m in $missions; do for l in $levels; do echo "$l $m"; done; done |
  xargs -P "${JOBS:-3}" -L1 bash -c 'HOST_DETAIL=$2 "$0/../render/shot.sh" d$2_m$3 "$1" /mission$3' "$B" "$builds"
first="${builds%% *}"
printf '%-9s %6s %9s %8s %6s   (means of the frames drawn; at most)\n' game draws triangles textures sent
for m in $missions; do for l in $levels; do
  sed -n 's/^\[frame\] [0-9]*: \([0-9]*\) draws, \([0-9]*\) triangles, \([0-9]*\) textures used, \([0-9]*\) sent.*/\1 \2 \3 \4/p' "$S/d${l}_m$m.$first.log" |
    awk -v n="d${l}_m$m" '$2 > 200 { k++; for (i = 1; i <= 4; i++) { s[i] += $i; if ($i > x[i]) x[i] = $i } }
      END { if (k) printf "%-9s %6d %9d %8d %6d   %d %d %d %d\n", n, s[1]/k, s[2]/k, s[3]/k, s[4]/k, x[1], x[2], x[3], x[4] }'
done; done
