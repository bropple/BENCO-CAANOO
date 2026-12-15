#!/usr/bin/env bash
# Build the GBA emulator for the Caanoo: frontend/retro.c + the gpSP core, one
# static program, into apps/game/emu/bin/gba.bin (BENCO Emulators, the card's game/emu/).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_gpsp.sh"
# GBA_TAG, GBA_OPT (e.g. GBA_TAG=o2lto GBA_OPT="-O2 -flto"): a variant build of the
# core, as $OUTDIR/gba_<tag>.bin (OUTDIR: the benchmark app's folder)
NAME="gba${GBA_TAG:+_$GBA_TAG}"
APP="${OUTDIR:-$APP}"
LIB="$CORE/build/gpsp${GBA_TAG:+-$GBA_TAG}/libgpsp.a"
LTO=(); case "${GBA_OPT:-}" in *-flto*) LTO=(-flto $GBA_OPT);; esac
mkdir -p "$APP"
# FRONT_EXTRA: more flags and files for the link, word-split (the PGO builds)
LOG=$(mktemp)
if ! "$TC/mcc" -O2 "${LTO[@]}" -Wall -I"$CORE/gpsp/libretro/libretro-common/include" -o "$APP/$NAME.bin" \
        "$HERE/retro.c" "$LIB" ${FRONT_EXTRA:-} >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/$NAME.bin"
n=$(arm-none-eabi-objdump -d "$APP/$NAME.bin" | grep -c -E 'bl.*<(caanoo_clear_cache|__clear_cache)>' || true)
[ "$n" -ge 1 ] || { echo "BAD: gba.bin never calls the cache flush"; exit 1; }
echo "ok  gba.bin calls the cache flush ($n places)"
cp "$APP/$NAME.bin" "$CORE/build/$NAME.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/$NAME.bin"
ls -la "$APP/$NAME.bin"
