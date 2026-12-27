#!/usr/bin/env bash
# Usage: HOST_SHOT="600 700" port/render/shot.sh NAME "vk be gl" [game arguments].
# Plays the game on this PC with each of these builds at once (port/render/build.sh) and saves those
# frames, 1280x720, as build-host/shots/NAME.<build>_<frame>.png, then compares vk with the others
# (compare.py). Keys: HOST_KEYS (port/host/stubs/host.h). Only the 12 frames before each picture are
# drawn, unless HOST_DRAW_ALL is set. HOST_SIZE: the window, 1280x720. Runs end at the last picture.
B="$(cd "$(dirname "$0")" && pwd)"
OUT="$(cd "$B/../../build-host" && pwd)"
DEPS="$(cd "${DEPS:-$B/../../../deps}" && pwd)"
SRC="$(realpath "${DRIVER_DATA:-$B/../../../game/pc/Data_Files}")"
WORK="$(cd "$B/../../../game" && pwd)/shots"
name="$1"; builds="$2"; shift 2
mkdir -p "$OUT/shots"
export HOST_SIZE="${HOST_SIZE:-1280x720}" HOST_TIMEOUT="${HOST_TIMEOUT:-110}" VK_LOADER_LAYERS_DISABLE='*'
export HOST_FRAMES="${HOST_FRAMES:-$(tr ' ' '\n' <<<"$HOST_SHOT" | sort -n | tail -n 1)}"
VK="$DEPS/lavapipe/root/usr/lib/i386-linux-gnu" GL="$OUT/mesa-gl/root/usr/lib/i386-linux-gnu"
VK_ICD_FILENAMES="$(ls "$DEPS"/lavapipe/root/usr/share/vulkan/icd.d/lvp_icd* | head -1)"; export VK_ICD_FILENAMES
export LP_NUM_THREADS="${LP_NUM_THREADS:-2}"
for n in $builds; do
  run="$WORK/$name.$n"; rm -rf "$run" "$OUT/shots/$name.$n"[._]*; mkdir -p "$run/SAVES"
  # links only for the big folders, which the game never writes to
  for f in "$SRC"/*; do
    case "${f##*/}" in
      [Ll]evels|[Aa]udio|Music) ln -s "$f" "$run/";;
      FMVDATA) [ -z "${HOST_FMV:-}" ] || ln -s "$f" "$run/";;	# the videos: HOST_FMV=1
      debug.log|[Ss][Aa][Vv][Ee][Ss]) ;;
      *) cp -r "$f" "$run/";;
    esac
  done
  # the other languages (port/tools/language_pack.py), their videos with HOST_FMV too
  [ -z "${HOST_LANGUAGE:-}" ] || for f in "$B/../../../game/packs"/*/*; do
    l="$(basename "$(dirname "$f")")"; mkdir -p "$run/$l"
    [ "${f##*/}" = FMVDATA ] && [ -z "${HOST_FMV:-}" ] || ln -s "$(realpath "$f")" "$run/$l/"
  done
  chmod -R u+w "$run"
  [ -n "${HOST_SETUP:-}" ] && (cd "$run" && eval "$HOST_SETUP")	# as in tests/trace.sh
  (
    end=le
    case $n in
      vk) export LD_LIBRARY_PATH="$VK";;
      gl) export LD_LIBRARY_PATH="$GL" LIBGL_DRIVERS_PATH="$GL/dri" LIBGL_ALWAYS_SOFTWARE=1
        export __EGL_VENDOR_LIBRARY_DIRS="$OUT/mesa-gl/root/usr/share/glvnd/egl_vendor.d";;
      be) end=be; export HOST_GPU_SERVER="LD_LIBRARY_PATH='$VK' exec '$OUT/render-vk/gpu-server'";;
    esac
    d="$WORK/bin.$n"; mkdir -p "$d"; ln -sfn "$OUT/render-$n" "$d/$end"
    HOST_BUILD="$d" HOST_RUN="$run" HOST_SHOT_NAME="$OUT/shots/$name.$n" HOST_LOG="$OUT/shots/$name.$n.log" \
      HOST_TRACE="$OUT/shots/$name.$n.trace" "$B/../host/run.sh" $end "$@" >"$OUT/shots/$name.$n.run" 2>&1 ||
      { echo "$name.$n:"; cat "$OUT/shots/$name.$n.run"; }
  ) &
done; wait
python3 -I "$B/compare.py" "$OUT/shots/$name" $builds
