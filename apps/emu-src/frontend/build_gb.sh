#!/usr/bin/env bash
# Build the Game Boy and Game Boy Color emulator for the Caanoo: frontend/retro.c (-DCORE_GB) + the
# Gambatte core, one static program, into apps/game/emu/bin/gb.bin (BENCO Emulators).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_gambatte.sh"
mkdir -p "$APP"
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -DCORE_GB -I"$CORE/gambatte/libgambatte/libretro-common/include" \
        -o "$APP/gb.bin" "$HERE/retro.c" "$CORE/build/gambatte/libgambatte.a" >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/gb.bin"
cp "$APP/gb.bin" "$CORE/build/gb.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/gb.bin"
ls -la "$APP/gb.bin"
