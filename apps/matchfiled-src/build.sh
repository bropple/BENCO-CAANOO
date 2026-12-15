#!/usr/bin/env bash
# Build MATCH FILED for the Caanoo: a static ARM (ARMv5TE, soft float) Linux
# program. It began with no C library (src/rt.c: its own start-up, system
# calls and math); since USB keyboards and pads (src/usb.c, common/usbin.h) it
# links musl, the emulators' toolchain, and rt.c leaves the start-up to it
# (-DRT_LIBC). Output: ../game/matchfiled/matchfiled.bin (the card's game/ folder)
#   apps/matchfiled-src/build.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/../game/matchfiled"
mkdir -p "$OUT"
[ -f "$HERE/src/font.h" ] || python3 "$HERE/tools/mkfont.py" "$HERE/src/font.h"
TC="$HERE/../emu-src/toolchain"
bash "$TC/build_musl.sh" >/dev/null
CFLAGS=(-O2 -std=gnu11 -DRT_LIBC -ffreestanding -fno-unwind-tables -fno-asynchronous-unwind-tables
        -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter)
LOG=$(mktemp)
trap 'rm -f -- "$LOG"' EXIT
if ! "$TC/mcc" "${CFLAGS[@]}" -Wl,--gc-sections -o "$OUT/matchfiled.bin" \
    "$HERE"/src/rt.c "$HERE"/src/plat.c "$HERE"/src/game.c "$HERE"/src/usb.c >"$LOG" 2>&1; then
    cat "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
"$TC/check_elf.sh" "$OUT/matchfiled.bin"
arm-none-eabi-strip "$OUT/matchfiled.bin"
echo "built $OUT/matchfiled.bin ($(stat -c %s "$OUT/matchfiled.bin") bytes)"
