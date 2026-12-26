#!/usr/bin/env bash
# Usage: port/tests/almix.sh. The mixer's own test (almix.c) for x86 and PowerPC (qemu).
T="$(cd "$(dirname "$0")" && pwd)"
OUT="${HOST_BUILD:-$T/../../build-host}/almix"; mkdir -p "$OUT"
DEP="$T/../../src_rebuild/dependency"
rc=0
for pair in le:i686 be:ppc; do
  n=${pair%:*}; flags=""; run=""
  [ $n = le ] && flags="-msse2 -mfpmath=sse" || run=qemu-ppc
  cc=i686-linux-gnu-gcc; [ $n = be ] && cc=powerpc-linux-gnu-gcc
  $cc $flags -O2 -std=gnu11 -static -frounding-math -ffp-contract=off -I"$T/../audio" -I"$T/../host/stubs" \
    -I"$DEP/openal-soft/include" "$T/almix.c" "$T/../audio/al_mix.c" "$T/../audio/reverb.c" -o "$OUT/$n" -lm -lpthread || exit 1
  $run "$OUT/$n" >"$OUT/$n.txt" || rc=1
done
cat "$OUT/le.txt"
cmp -s "$OUT/le.txt" "$OUT/be.txt" || { echo "DIFF between x86 and PowerPC"; diff "$OUT/le.txt" "$OUT/be.txt"; rc=1; }
[ $rc = 0 ] && echo "almix: OK" || echo "almix: FAIL"
exit $rc
