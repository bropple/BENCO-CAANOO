#!/usr/bin/env bash
# Build the Sega emulators for the Caanoo (BENCO Emulators), two static programs
# into apps/game/emu/bin/, both frontend/retro.c + PicoDrive (core_sega.h):
#   md.bin    -DCORE_MD: Mega Drive/Genesis, games in roms/md/
#   sms.bin   -DCORE_SMS: Master System, Game Gear, SG-1000, games in roms/sms/
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_picodrive.sh"
mkdir -p "$APP"
link() {   # name, define
    local LOG
    LOG=$(mktemp)
    if ! "$TC/mcc" -O2 -Wall "-D$2" -I"$CORE/picodrive/platform/libretro/libretro-common/include" \
            -o "$APP/$1.bin" "$HERE/retro.c" "$CORE/build/picodrive/libpicodrive.a" >"$LOG" 2>&1; then
        cat "$LOG"; rm -f "$LOG"; exit 1
    fi
    grep -v -E 'variable-size enums|GNU-stack|deprecated|lto-wrapper|-Wl,--wrap' "$LOG" || true
    rm -f "$LOG"
    "$TC/check_elf.sh" "$APP/$1.bin"
    cp "$APP/$1.bin" "$CORE/build/$1.elf"    # unstripped: crash addresses -> addr2line
    arm-none-eabi-strip "$APP/$1.bin"
    ls -la "$APP/$1.bin"
}
link md CORE_MD
link sms CORE_SMS
