#!/usr/bin/env bash
# Usage: port/tests/sound.sh <name> <frames> [game arguments]
# As trace.sh, but each build also writes its sound (HOST_WAV): the two WAV files must be the same.
# Prints their length and level. Results: build-host/trace/<name>.{le,be}.wav
T="$(cd "$(dirname "$0")" && pwd)"
OUT="${HOST_BUILD:-$T/../../build-host}/trace"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
name="$1"
rm -f "$OUT/$name".{le,be}.wav
HOST_WAV_PREFIX="$OUT/$name" "$T/trace.sh" "$@" || exit 1
cmp "$OUT/$name.le.wav" "$OUT/$name.be.wav" || { echo "$name: DIFF in sound"; exit 1; }
python3 - "$OUT/$name.le.wav" "$name" <<'PY'
import array, sys, wave
w = wave.open(sys.argv[1])
a = array.array("h", w.readframes(w.getnframes()))
loud = sum(abs(x) > 500 for x in a)
full = sum(abs(x) > 32700 for x in a)
print(f"{sys.argv[2]}: same sound, {w.getnframes() / 48000:.1f} s, peak {max(map(abs, a), default=0)}, "
      f"{100 * loud / max(len(a), 1):.0f} % of the samples heard, {full} clipped")
PY
