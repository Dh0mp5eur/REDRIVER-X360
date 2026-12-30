#!/usr/bin/env bash
# Usage: port/xbox360/build.sh. Makes build-xbox360/default.xex; full log in build-xbox360/build.log.
# DEPS (default: ../deps beside the repository) holds xSDK, vulkan4xenon and the compilers, all built:
# they are the Driver 2 port's (its port/xbox360/deps.sh), and nothing is written there.
set -u
B="$(cd "$(dirname "$0")" && pwd)"
DEPS="$(cd "${DEPS:-$B/../../../deps}" && pwd)"
OUT="${XBOX360_BUILD:-$B/../../build-xbox360}"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"
log="$OUT/build.log"
export DEPS PYTHONDONTWRITEBYTECODE=1
for f in xsdk/build/libxsdk.a vulkan4xenon/build/libvulkan4xenon.a toolchain/bin/powerpc-xsdk-elf-gcc; do
  [ -f "$DEPS/$f" ] || { echo "no $DEPS/$f: build the Driver 2 port first"; exit 1; }
done
if "$B/../render/shaders/build.sh" "$OUT/shaders" >"$log" 2>&1 &&
   cmake -S "$B" -B "$OUT" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$DEPS/xsdk/cmake/xsdk.cmake" \
     -DXSDK_TOOLCHAIN="$DEPS/toolchain" -DVULKAN="$DEPS/vulkan4xenon" -DSHADER_DIR="$OUT/shaders" \
     -DCMAKE_BUILD_TYPE=RelWithDebInfo -DXPILOT_DIR="${XPILOT_DIR:-}" >>"$log" 2>&1 &&
   cmake --build "$OUT" -- -j"${JOBS:-4}" >>"$log" 2>&1; then
  grep -E 'warning:' "$log" | head -20
  ls -l "$OUT/default.xex"
else
  echo "FAIL, full log in $log"
  grep -E 'error:|Error [0-9]|undefined reference|refused|fatal' "$log" | head -20
  exit 1
fi
