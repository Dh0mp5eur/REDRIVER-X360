#!/usr/bin/env bash
# Usage: port/tests/trace.sh <name> <frames> [game arguments]
# Runs both host builds at once with the same scripted keys (HOST_KEYS) and compares their frame
# traces and the files they write. Results: build-host/trace/<name>.*
# On a difference, rerun with HOST_DUMP=<frame> to list what that frame draws and plays.
# Each run has its own directory (game/trace), so several traces can run at once.
T="$(cd "$(dirname "$0")" && pwd)"
OUT="${HOST_BUILD:-$T/../../build-host}/trace"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
SRC="$(realpath "${DRIVER_DATA:-$T/../../../game/pc/Data_Files}")"
WORK="${HOST_WORK:-$T/../../../game/trace}"
name="$1"; frames="$2"; shift 2
export HOST_FRAMES="$frames" HOST_TIMEOUT="${HOST_TIMEOUT:-100}"
for n in le be; do
  run="$WORK/$name.$n"; rm -rf "$run" "$OUT/$name.$n"*; mkdir -p "$run"
  # links only for the big folders, which the game never writes to
  for f in "$SRC"/*; do
    case "${f##*/}" in
      [Ll]evels|[Aa]udio|Music) ln -s "$f" "$run/";;
      FMVDATA) [ -z "${HOST_FMV:-}" ] || ln -s "$f" "$run/";;	# the videos: HOST_FMV=1
      debug.log) ;;
      *) cp -r "$f" "$run/";;
    esac
  done
  rm -rf "$run"/[Ss][Aa][Vv][Ee][Ss]; mkdir "$run/SAVES"
  [ -n "${HOST_SETUP:-}" ] && (cd "$run" && eval "$HOST_SETUP")
  # the other languages (port/tools/language_pack.py), their videos with HOST_FMV too
  [ -z "${HOST_LANGUAGE:-}" ] || for f in "$T/../../../game/packs"/*/*; do
    l="$(basename "$(dirname "$f")")"; mkdir -p "$run/$l"
    [ "${f##*/}" = FMVDATA ] && [ -z "${HOST_FMV:-}" ] || ln -s "$(realpath "$f")" "$run/$l/"
  done
  chmod -R u+w "$run"; touch "$run/.start"; sleep 0.02
  HOST_WAV="${HOST_WAV_PREFIX:+$HOST_WAV_PREFIX.$n.wav}" HOST_RUN="$run" HOST_TRACE="$OUT/$name.$n" HOST_LOG="$OUT/$name.$n.log" "$T/../host/run.sh" $n "$@" >"$OUT/$name.$n.run" 2>&1 &
done; wait
rc=0
for n in le be; do grep -q 'exit 0' "$OUT/$name.$n.run" || { echo "$name: $n FAIL"; head -40 "$OUT/$name.$n.run"; rc=1; }; done
cmp -s "$OUT/$name.le" "$OUT/$name.be" || { echo "$name: DIFF in frames"; rc=1; }
# files written by the game
for n in le be; do (cd "$WORK/$name.$n" && find . -type f -newer .start ! -name debug.log ! -name "*.log" | sort -u | xargs -r -d "\n" md5sum) >"$OUT/$name.$n.files"; done
cmp -s "$OUT/$name.le.files" "$OUT/$name.be.files" || { echo "$name: DIFF in files"; diff "$OUT/$name.le.files" "$OUT/$name.be.files" | head -6; rc=1; }
if [ $rc = 0 ]; then echo "$name: OK, $(wc -l <"$OUT/$name.le") identical lines, $(wc -l <"$OUT/$name.le.files") files, last: $(tail -n 1 "$OUT/$name.le" | cut -c1-90)"
else diff "$OUT/$name.le" "$OUT/$name.be" | head -${LINES_MAX:-8}; fi
exit $rc
