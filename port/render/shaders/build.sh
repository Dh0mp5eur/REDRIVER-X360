#!/usr/bin/env bash
# Usage: port/render/shaders/build.sh OUT_DIR. Compiles the GLSL here into OUT_DIR/glide_shaders.c and
# .h: SPIR-V, which Vulkan on a PC takes too, and its Xenos programs. After the Driver 2 port, whose
# deps/ it only reads. glide_shaders.h's glide_fragments[] has the 96 variants of glide.frag:
# bounds * 48 + mode * 16 + test + fog * 2 + lamps * 4 + fade * 8.
set -euo pipefail
B="$(cd "$(dirname "$0")" && pwd)"
DEPS="$(cd "${DEPS:-$B/../../../../deps}" && pwd)"
G="$B/../../../src_rebuild/game6.4g/dr_globals.h"
mkdir -p "$1/shaders"; OUT="$(cd "$1" && pwd)"
new=0
for f in "$B"/* "$G"; do [ "$OUT/glide_shaders.h" -nt "$f" ] || new=1; done
[ $new = 0 ] && exit 0
rm -f "$OUT"/shaders/* "$OUT"/glide_shaders.*
cp "$B"/*.vert "$B/mark.frag" "$B/quad.frag" "$OUT/shaders/"
sed "1a #define D1_BOUNDS" "$B/glide.vert" >"$OUT/shaders/glide_bounds.vert"
inv="$(sed -nE 's/^#define LAMP_INV_SQUARE[[:space:]]+([0-9.]+).*/\1/p' "$G")"
smooth=0; grep -q '^#define OPENDRIVER_SMOOTH_LAMPS' "$G" && smooth=1
for i in $(seq 0 95); do
  sed "1a #define D1_BOUNDS $((i / 48))\n#define D1_MODE $((i % 48 / 16))\n#define D1_TEST $((i & 1))\n#define D1_FOG $((i >> 1 & 1))\n#define D1_LAMPS $((i >> 2 & 1))\n#define D1_FADE $((i >> 3 & 1))\n#define D1_SMOOTH_LAMPS $smooth\n#define LAMP_INV_SQUARE $inv" \
    "$B/glide.frag" >"$OUT/shaders/glide_$i.frag"
done
printf '#!/bin/sh\nexec "%s" -Os "$@"\n' "$DEPS/toolchain/bin/glslang" >"$OUT/glslang.sh"
chmod +x "$OUT/glslang.sh"
[ -f "$DEPS/xsdk/build/host/libxsc.so" ] || { echo "no libxsc.so: build the Driver 2 port's shaders first"; exit 1; }
cd "$OUT"
PYTHONDONTWRITEBYTECODE=1 python3 "$DEPS/vulkan4xenon/tools/build_shaders.py" --xost "$DEPS/xsdk/xenos-toolchain" \
  --glslang "$OUT/glslang.sh" --optimize --output glide_shaders shaders/*
{ echo "static const struct { const uint32_t *code; unsigned bytes; } glide_fragments[96] = {"
  for i in $(seq 0 95); do echo "	{ glide_${i}_frag_spirv, GLIDE_${i}_FRAG_SPIRV_BYTES },"; done
  echo "};"; } >>glide_shaders.h
