#!/usr/bin/env bash
# Build BENCO MIDI for the Caanoo: src/midi.c + src/synth.c (TinySoundFont,
# patched by patch_tsf.py), one static musl program, into apps/apps/bencomidi/
# with its soundfont, licenses and launcher files.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../emu-src/toolchain"
TSF="$HERE/third_party/TinySoundFont"
APP="$HERE/../apps/bencomidi"
SF2="${SF2:-$HERE/../../../benco-music/local/.venv-audio/lib/python3.11/site-packages/pretty_midi/TimGM6mb.sf2}"
bash "$TC/build_musl.sh" >/dev/null
mkdir -p "$HERE/build" "$APP/licenses"
python3 -I "$HERE/patch_tsf.py" "$TSF/tsf.h" "$HERE/build/tsf_fx.h"
python3 -I "$HERE/patch_tml.py" "$TSF/tml.h" "$HERE/build/tml.h"    # GS drum parts
[ -f "$HERE/build/art.h" ] || bash "$HERE/tools/art.sh"
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -Wno-unused-function -I"$HERE/src" -I"$HERE/build" -I"$TSF" \
        -o "$APP/midi.bin" "$HERE/src/midi.c" "$HERE/src/synth.c" >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/midi.bin"
cp "$APP/midi.bin" "$HERE/build/midi.elf"      # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/midi.bin"
cp "$HERE/src/bencomidi.gpe" "$APP/bencomidi.gpe"
cp "$HERE/README.txt" "$APP/README.txt"
# the soundfont, unchanged, and every license the program carries
[ -f "$APP/TimGM6mb.sf2" ] || cp "$SF2" "$APP/TimGM6mb.sf2"
cp "$HERE/../../../benco-music/soundfonts/COPYING" "$APP/licenses/TimGM6mb-GPL-2.0.txt"
cp "$TSF/LICENSE" "$APP/licenses/TinySoundFont-MIT.txt"
sed -n '/LICENSE (ZLIB)/,/\*\//p' "$TSF/tml.h" | sed '$d' > "$APP/licenses/TinyMidiLoader-zlib.txt"
tar xzf "$TC/musl-1.2.5.tar.gz" -O musl-1.2.5/COPYRIGHT > "$APP/licenses/musl-MIT.txt"
cp /usr/share/licenses/terminus-font/LICENSE "$APP/licenses/Terminus-OFL-1.1.txt" 2>/dev/null ||
    cp /usr/share/licenses/terminus-font/* "$APP/licenses/Terminus-OFL-1.1.txt"
ls -la "$APP/midi.bin"
