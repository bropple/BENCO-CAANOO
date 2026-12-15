#!/usr/bin/env bash
# Build the SNES emulator for the Caanoo: frontend/retro.c (-DCORE_SNES) + the
# Snes9x 2002 core, one static program, into apps/game/emu/bin/snes.bin (BENCO Emulators).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
# SNES_TAG/SNES_OPT: a variant (cores/build_snes.sh), written as snes_<tag>.bin
NAME="snes${SNES_TAG:+_$SNES_TAG}"
APP="${OUTDIR:-$APP}"                     # OUTDIR: a variant for the benchmark app's folder
LIB="$CORE/build/snes9x2002${SNES_TAG:+-$SNES_TAG}/libsnes.a"
OPT="${SNES_OPT:--O2 -flto}"   # the default: fastest in the device benchmark, 2026-12-12
LTO=(); case "$OPT" in *-flto*) LTO=(-flto $OPT);; esac
bash "$CORE/build_snes.sh"
mkdir -p "$APP"
# FRONT_EXTRA: more flags and files for the link, word-split (the PGO builds)
LOG=$(mktemp)
if ! "$TC/mcc" -O2 "${LTO[@]}" -Wall -DCORE_SNES -I"$CORE/snes9x2002/libretro/libretro-common/include" \
        -o "$APP/$NAME.bin" "$HERE/retro.c" "$LIB" ${FRONT_EXTRA:-} >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/$NAME.bin"
cp "$APP/$NAME.bin" "$CORE/build/$NAME.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/$NAME.bin"
ls -la "$APP/$NAME.bin"
