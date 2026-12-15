#!/usr/bin/env bash
# Build BENCterm for the Caanoo: src/bencterm.c, one static musl program, into
# apps/apps/bencterm/ with its launcher, guide and menu pictures.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../emu-src/toolchain"
APP="$HERE/../apps/bencterm"
bash "$TC/build_musl.sh" >/dev/null
mkdir -p "$HERE/build" "$APP"
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -o "$APP/bencterm.bin" "$HERE/src/bencterm.c" >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/bencterm.bin"
cp "$APP/bencterm.bin" "$HERE/build/bencterm.elf"   # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/bencterm.bin"
cp "$HERE/src/bencterm.gpe" "$APP/bencterm.gpe"
cp "$HERE/README.txt" "$APP/README.txt"
cp "$HERE/src/bencterm.ini" "$HERE/../apps/bencterm.ini"
[ -f "$APP/bencterm.png" ] && [ -f "$APP/title_bencterm.png" ] || bash "$HERE/tools/art.sh"
ls -la "$APP/bencterm.bin"
