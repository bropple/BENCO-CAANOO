#!/usr/bin/env bash
# Build the NES emulator for the Caanoo (BENCO Emulators), two static programs
# into apps/game/emu/bin/:
#   nes.bin         frontend/retro.c (-DCORE_NES) + QuickNES: the NES
#   nes_fceumm.bin  frontend/retro.c (-DCORE_NES_FCEUMM) + FCEUmm: the games
#                   QuickNES can't play (nes.bin hands them over)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_quicknes.sh"
bash "$CORE/build_fceumm.sh"
mkdir -p "$APP"
link() {   # name, define, libretro-common include, core library
    local LOG
    LOG=$(mktemp)
    if ! "$TC/mcc" -O2 -Wall "-D$2" -I"$3" -o "$APP/$1.bin" "$HERE/retro.c" "$4" >"$LOG" 2>&1; then
        cat "$LOG"; rm -f "$LOG"; exit 1
    fi
    grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
    rm -f "$LOG"
    "$TC/check_elf.sh" "$APP/$1.bin"
    cp "$APP/$1.bin" "$CORE/build/$1.elf"    # unstripped: crash addresses -> addr2line
    arm-none-eabi-strip "$APP/$1.bin"
    ls -la "$APP/$1.bin"
}
link nes CORE_NES "$CORE/quicknes/libretro/libretro-common/include" "$CORE/build/quicknes/libquicknes.a"
link nes_fceumm CORE_NES_FCEUMM "$CORE/fceumm/src/drivers/libretro/libretro-common/include" \
    "$CORE/build/fceumm/libfceumm.a"
