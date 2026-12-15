#!/usr/bin/env bash
# Build the PS1 emulator for the Caanoo: frontend/retro.c (-DCORE_PS1) + the
# PCSX ReARMed core, one static program, into apps/game/emu/bin/ps1.bin (BENCO Emulators).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
# PS1_TAG/PS1_MAKE: a variant (cores/build_ps1.sh), written as ps1_<tag>.bin
NAME="ps1${PS1_TAG:+_$PS1_TAG}"
bash "$CORE/build_ps1.sh"
LIB="$CORE/build/pcsx_rearmed${PS1_TAG:+-$PS1_TAG}/libpcsx.a"
# the GPU renderer: its emulator side (ps1gl.c, in the program) and its helper
G="$HERE/../ps1gpu"
[ -n "${PS1_TAG:-}" ] || bash "$G/build.sh" >/dev/null
mkdir -p "$APP"
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -DCORE_PS1 -I"$CORE/pcsx_rearmed/deps/libretro-common/include" \
        -I"$CORE/pcsx_rearmed/plugins/gpulib" -I"$G" \
        -o "$APP/$NAME.bin" "$HERE/retro.c" "$G/ps1gl.c" "$LIB" >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/$NAME.bin"
n=$(arm-none-eabi-objdump -d "$APP/$NAME.bin" | grep -c -E 'bl.*<(caanoo_clear_cache|__clear_cache)>' || true)
[ "$n" -ge 1 ] || { echo "BAD: $NAME.bin never calls the cache flush"; exit 1; }
echo "ok  $NAME.bin calls the cache flush ($n places)"
cp "$APP/$NAME.bin" "$CORE/build/$NAME.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/$NAME.bin"
ls -la "$APP/$NAME.bin"
