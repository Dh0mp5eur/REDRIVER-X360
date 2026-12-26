#!/usr/bin/env bash
# Usage: port/tests/prepare.sh. Makes the run directory: a fresh copy of the PC game's Data_Files,
# so that the game never writes into the original.
T="$(cd "$(dirname "$0")" && pwd)"
SRC="${DRIVER_DATA:-$T/../../../game/pc/Data_Files}"
RUN="${HOST_RUN:-$T/../../../game/run}"
[ -f "$SRC/frustrum.dat" ] || [ -f "$SRC/FRUSTRUM.DAT" ] || { echo "no game data in $SRC" >&2; exit 1; }
rm -rf "$RUN"
cp -r "$SRC" "$RUN"
chmod -R u+w "$RUN"
