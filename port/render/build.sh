#!/usr/bin/env bash
# Usage: port/render/build.sh [vk] [be] [gl]. The PC builds that draw, in build-host/: vk (x86, and
# gpu-server), be (PowerPC, drawn by gpu-server), gl (x86, the original OpenGL device). Default: all.
# Logs: build-host/render-<name>.log.
set -u
B="$(cd "$(dirname "$0")" && pwd)"
OUT="$B/../../build-host"; mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
DEPS="$(cd "${DEPS:-$B/../../../deps}" && pwd)"
export SOURCE_DATE_EPOCH=946684800
[ $# = 0 ] && set -- vk be gl
exec 9>"$OUT/render.lock"; flock 9
"$B/shaders/build.sh" "$OUT/shaders" >"$OUT/shaders.log" 2>&1 || { tail -20 "$OUT/shaders.log"; exit 1; }
build() { # name toolchain renderer
  cmake -S "$B/../host" -B "$OUT/render-$1" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$B/../host/toolchain-$2.cmake" \
    -DHOST_RENDER=$3 -DDEPS="$DEPS" -DSHADER_DIR="$OUT/shaders" -DVK_LIBS="$DEPS/lavapipe/root/usr/lib/i386-linux-gnu" \
    -DGL_LIBS="$OUT/mesa-gl/root/usr/lib/i386-linux-gnu" >"$OUT/render-$1.log" 2>&1 &&
  cmake --build "$OUT/render-$1" -- -j${JOBS:-4} -k 0 >>"$OUT/render-$1.log" 2>&1 && echo "$1: OK" && return
  echo "$1: FAIL, $OUT/render-$1.log"; grep -E 'error|undefined reference' "$OUT/render-$1.log" | head -20; return 1
}
rc=0
for n in "$@"; do
  case $n in
    vk) build vk i686 vk;;
    be) build be ppc vk;;
    gl) build gl i686 gl;;
  esac || rc=1
done
exit $rc
