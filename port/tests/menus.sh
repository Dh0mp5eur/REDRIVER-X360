#!/usr/bin/env bash
# Usage: port/tests/menus.sh. Needs port/host/build.sh both. About two minutes.
# What the other traces don't reach, played from the title screen with a controller (HOST_PAD), on both
# host builds: a record with a name typed, the save in the motel and its loading, and the tunnels of
# San Francisco and New York (GetCoverType, which must see them by itself).
T="$(cd "$(dirname "$0")" && pwd)"
OUT="$(cd "$T/../../build-host" && pwd)/trace"; WORK="$(cd "$T/../../../game" && pwd)/trace"
export HOST_TIMEOUT=300
rc=0
check() { [ "$2" = "$3" ] && echo "$1: OK, $2" || { echo "$1: FAIL, $2 instead of $3"; rc=1; }; }
place() { echo "sed -i 's/^SetPlayerPosition.*/SetPlayerPosition $2, $3/; s/^SetPlayerYRotation.*/SetPlayerYRotation 1024/' \"\$(find . -iname $1.dms)\""; }
covers() { sed -n 's/^host: frame.*cover //p' "$OUT/$1.le.log" | uniq | tr '\n' ' '; }

# A controller without config.dat starts at the console's defaults (config.c): 64 cars and pedestrians,
# which change the game. The runs from the title screen keep the density their keys were written with.
title() { HOST_DENSITY="32 16" "$T/trace.sh" "$@"; }

# Survival in Miami, the car left to the police; Enter Score, Yes, "BC" and a letter erased with X, Start
HOST_PAD="700:right 730:right 760:right 790:right 830:a 900:down 930:down 960:down 990:down 1030:a 1100:a 2000:down 2030:down 2060:down 2090:down 2130:a 2165:left 2200:a 2400:up 2430:a 2460:up 2490:a 2510:a 2530:x 2550:start" \
  title record 2620 & a=$!
HOST_VERBOSE=1 HOST_PAD="300-1200:rt" HOST_SETUP="$(place mission47 -60000 203300)" "$T/trace.sh" tunnel_sf 800 /mission47 & b=$!
HOST_VERBOSE=1 HOST_PAD="300-1200:rt" HOST_SETUP="$(place mission49 -110000 -448465)" "$T/trace.sh" tunnel_ny 800 /mission49 & c=$!
wait $a || rc=1; wait $b || rc=1; wait $c || rc=1
check "San Francisco's tunnel" "$(covers tunnel_sf)" "0 2 0 "
check "New York's tunnel" "$(covers tunnel_ny)" "0 2 "

# the options with the cheat "Skip Interview" allowed: CheatsAllowed[7], and the sum of the bytes
TMP="$WORK/menus"; mkdir -p "$TMP"
python3 -I - "$WORK/record.le" "$TMP/config.dat" <<'PY' || exit 1
import struct, sys
run, out = sys.argv[1:]
table = open(run + "/SAVES/SCORES.HI", "rb").read()
name = table[16 + 44 * 80 + 4:][:12].split(b"\0")[0]
print("record:", name.decode())
v = list(struct.unpack("<73i", open(run + "/config.dat", "rb").read()))
v[59] = 1
v[1] += 1
open(out, "wb").write(struct.pack("<73i", *v))
sys.exit(name != b"BC")
PY
HOST_SETUP="cp '$TMP/config.dat' config.dat" \
HOST_PAD="700:right 730:right 760:right 800:a 880:a 940:b 1010:right 1040:right 1070:right 1100:right 1130:right 1180:a 1250:a 1450:right 1580:a 1750:a 1790:up 1820:a 1850:up 1880:a 1930:start 2000:b" title motel_save 2060 || rc=1
HOST_SETUP="cp '$TMP/config.dat' config.dat; cp '$WORK/motel_save.be/SAVES/GAME1.BIN' SAVES/" \
HOST_PAD="700:a 780:down 830:a 930:a" HOST_VERBOSE=1 title motel_load 1300 || rc=1
# the motel's camera is where it was before saving
check "the motel after loading" "$(tail -n 1 "$OUT/motel_load.le" | grep -o 'pos [-0-9 ]*')" "$(tail -n 1 "$OUT/motel_save.le" | grep -o 'pos [-0-9 ]*')"
exit $rc
