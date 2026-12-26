#!/usr/bin/env bash
# Usage: port/tests/trace_all.sh [frames] [set...]
# Compares the x86 and PowerPC traces (trace.sh), $JOBS games at a time (each game is two
# processes). Sets: cities (Take A Ride: 46 day, 146 night, 246 from the motel, by city), story (missions),
# games (driving games), other (training, interview, motel, credits), menu (from the title screen),
# demos, saves (HOST_SAVES).
# Default: all. m<n>: mission n alone.
B="$(cd "$(dirname "$0")" && pwd)"
frames="${1:-600}"; shift
[ $# = 0 ] && set -- cities story games other menu demos saves
export HOST_TIMEOUT="${HOST_TIMEOUT:-150}" LINES_MAX=4
drive="5-9999:apostrophe 150-190:z 260-300:x 380-420:z 480-500:slash"
rc=0
run() { # lines: name arguments
  HOST_KEYS="$keys" xargs -P "${JOBS:-2}" -L1 bash -c 'n=$2; shift 2; "$0/trace.sh" $n $FRAMES "$@"' "$B" - | cut -c1-200
  [ "${PIPESTATUS[0]}" = 0 ] || rc=1
}
export FRAMES="$frames"
for s in "$@"; do
  case $s in m[0-9]*) set_list="${s#m}"; s=one;; esac
  keys="$drive"
  case $s in
    cities) list="46 47 48 49 146 147 148 149 246 247 248 249";;
    story) list="1 2 5 7 10 14 18 21 25 28 30 34 38 41 42 50 53 57 62 67 73 78 80 83 85 90 94 97";;
    games) list="101 104 107 110 113 116 121 151 161 221 223 251 254 257 260 301 341 346 401 446 546 991 993 1250 2250";;
    other) printf '%s\n' "training /mission201" "interview /interview" "motel /motel" "credits /credits" | run; continue;;
    menu) keys="200:left 260:left 320:left 420:return 540:return 660:return 780:return 1100-9999:apostrophe"
      echo "miami" | FRAMES=1500 run; continue;;
    demos) # the title screen's replays, which start after 45 s
      for d in 0 1 2 3; do
        export HOST_SETUP="cd ReplayData/User; for e in cfg PADS CAMS; do [ $d = 0 ] || cp demo$d.\$e demo0.\$e; done"
        keys="99990-99999:up"; echo "demo$d" | FRAMES=2900 run
      done; unset HOST_SETUP; continue;;
    saves) # drive, quick replay, then every kind of save; then a start with the other build's saves
      keys="5-300:apostrophe 150-190:z 260-300:x 420:escape 460:up 480:up 500:up 520:return 560:left 600:return"
      echo "saves /mission46" | HOST_SAVES=1100 FRAMES=1120 run
      export HOST_SETUP='o=$(case $run in *.le) echo be;; *) echo le;; esac); cp ../saves.$o/config.dat .; cp ../saves.$o/SAVES/* SAVES/'
      keys="5-300:apostrophe"; echo "reload /mission47" | HOST_SAVES=200 FRAMES=300 run
      unset HOST_SETUP; continue;;
    one) list="$set_list";;
    *) echo "unknown set $s"; exit 2;;
  esac
  for m in $list; do echo "m$m /mission$m"; done | run
done
exit $rc
