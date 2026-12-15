#!/usr/bin/env bash
# The speed lab's programs, 2026-12-13: Emu Speed Test (apps/apps/emubench)
# and Emu Training (apps/apps/emutrain). Each launcher entry needs a folder of
# its .ini's name (DESIGN_RULES.md). Without arguments: the GBA core built
# -O2 -flto (emubench/gba_o2lto.bin), and the counting builds for Emu Training
# (emutrain/gba_count.bin, snes_count.bin). With a folder (the card's
# apps/emutrain/counts, copied back): the builds laid out by those counts,
# emubench/gba_trained.bin and snes_trained.bin (tools/pgo.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/.."
BENCH="$ROOT/../apps/emubench"
TRAIN="$ROOT/../apps/emutrain"
mkdir -p "$BENCH" "$TRAIN"
if [ $# -eq 0 ]; then
    GBA_TAG=o2lto GBA_OPT="-O2 -flto" OUTDIR="$BENCH" bash "$ROOT/frontend/build_gba.sh" 2>&1 | grep -v lto-wrapper | tail -1
    for sys in gba snes; do
        bash "$HERE/pgo.sh" gen $sys | tail -1
        cp "$ROOT/cores/build/pgo-$sys/${sys}_pgo.bin" "$TRAIN/${sys}_count.bin"
    done
else
    for sys in gba snes; do
        [ -d "$1/$sys" ] || { echo "no $1/$sys: skipped"; continue; }
        bash "$HERE/pgo.sh" use $sys "$1/$sys" | tail -1
        cp "$ROOT/cores/build/pgo-$sys/${sys}_pgo.bin" "$BENCH/${sys}_trained.bin"
    done
fi
ls -la "$BENCH" "$TRAIN"
