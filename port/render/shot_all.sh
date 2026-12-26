#!/usr/bin/env bash
# Usage: port/render/shot_all.sh [set...]. Pictures of the x86, PowerPC and original OpenGL builds,
# compared (shot.sh); $JOBS games at a time, 2. Sets: menu (from the title screen to Miami), day and
# night (Take A Ride in the four cities), weather, other (training, interview, motel, credits). Default: all.
B="$(cd "$(dirname "$0")" && pwd)"
[ $# = 0 ] && set -- menu day night weather other
builds="${BUILDS:-vk be gl}"
export HOST_DETAIL="${HOST_DETAIL:-3}"	# everything the game can draw
drive="5-9999:apostrophe 150-190:z 260-300:x 380-420:z 480-500:slash"
menu="200:left 260:left 320:left 420:return 540:return 660:return 780:return 1100-9999:apostrophe"
{
  for s in "$@"; do
    case $s in
      menu) echo "menu1|60 190 300 400|$menu|"; echo "menu2|500 600 720 850|$menu|"; echo "menu3|1000 1200|$menu|";;
      day) for m in 46 47 48 49; do echo "m$m|200 420 640|$drive|/mission$m"; done;;
      night) for m in 146 147 148 149; do echo "m$m|200 420 640|$drive|/mission$m"; done;;
      weather) for m in 4 9 30 57; do echo "m$m|1100 1300|$drive|/mission$m"; done;;	# dawn, dusk, storm, rain
      other) echo "training|300 500|$drive|/mission201"; echo "interview|300 600|$drive|/interview"
        echo "motel|200 400|$drive|/motel"; echo "credits|300 600||/credits";;
      m[0-9]*) echo "$s|${SHOTS:-200 420 640}|$drive|/mission${s#m}";;
    esac
  done
} | xargs -d '\n' -P "${JOBS:-2}" -n1 bash -c '
  IFS="|" read -r name shots keys arg <<<"$2"
  HOST_SHOT="$shots" HOST_KEYS="$keys" "$0/shot.sh" "$name" "$1" $arg' "$B" "$builds"
