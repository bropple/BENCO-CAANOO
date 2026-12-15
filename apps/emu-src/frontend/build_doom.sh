#!/usr/bin/env bash
# Build the Doom player for the Caanoo (BENCO Emulators): frontend/retro.c
# (-DCORE_DOOM, core_doom.h) + libretro's PrBoom, one static program,
# apps/game/emu/bin/doom.bin (PrBoom's own data file, prboom.wad, is built into it).
# Games: the WADs in roms/doom/ on the SD card. The soundfont music: BENCO
# MIDI's synth (apps/midi-src/src/synth.c, TinySoundFont as patched there).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
MIDI="$HERE/../../midi-src"
TSF="$MIDI/third_party/TinySoundFont"
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_prboom.sh"
mkdir -p "$APP" "$MIDI/build"
python3 -I "$MIDI/patch_tsf.py" "$TSF/tsf.h" "$MIDI/build/tsf_fx.h"
python3 -I "$MIDI/patch_tml.py" "$TSF/tml.h" "$MIDI/build/tml.h"
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -Wno-unused-function -DCORE_DOOM -I"$CORE/prboom/libretro/libretro-common/include" \
        -I"$MIDI/src" -I"$MIDI/build" -I"$TSF" \
        -o "$APP/doom.bin" "$HERE/retro.c" "$MIDI/src/synth.c" "$CORE/build/prboom/libprboom.a" >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated|lto-wrapper|-Wl,--wrap' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/doom.bin"
cp "$APP/doom.bin" "$CORE/build/doom.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/doom.bin"
# Chex Quest's patch (chex.exe's words and monsters), Simon Howard's, as it came
mkdir -p "$APP/../doom"                       # game/emu/doom/: Doom's own files
cp "$HERE/chex/chex.deh" "$APP/../doom/chex.deh"
cp "$HERE/chex/chexdeh.txt" "$APP/../doom/chexdeh.txt"
ls -la "$APP/doom.bin"
