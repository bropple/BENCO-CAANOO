#!/usr/bin/env bash
# The manual's screenshots, from the real emulator under qemu, on a made-up SD
# card: our own test programs (tests/*_test), the Mega Man Legends save state
# the PS1 renderer work used (if my-games/roms/ps1 has the game), and Cave
# Story (if my-games/roms/cave has it). Each run gets scripted buttons.
#   [ST3=legends.st3] bash apps/emu-src/manual/figures.sh  -> manual/figures/shots/*.png
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
TESTS="$HERE/../tests"
GAMES="$HERE/../../../my-games/roms"
OUT="$HERE/figures/shots"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/manualshots.XXXXXX")
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then rm -r -- "$W"; else echo "kept: $W"; fi' EXIT
mkdir -p "$OUT"

SD="$W/sd"
mkdir -p "$SD/game/emu/bin" "$SD/roms"/{nes,gb,gba,snes,sms,md,ps1,doom,cave} "$SD/saves/ps1"
for b in "$EMU"/bin/*.bin; do ln -s "$b" "$SD/game/emu/bin/"; done
python3 -I "$TESTS/gb_test/make_rom.py" "$TESTS/gb_test/test.gbc" >/dev/null
for n in "Caanoo test" "Color bars" "Sound check"; do cp "$TESTS/gb_test/test.gbc" "$SD/roms/gb/$n.gbc"; done
cp "$TESTS/nes_test/test.nes" "$SD/roms/nes/Caanoo test.nes"
cp "$TESTS/snes_test/test.sfc" "$SD/roms/snes/Caanoo test.sfc"
cp "$TESTS/sms_test/test.sms" "$SD/roms/sms/Caanoo test.sms"
for f in "$TESTS"/md_test/*.md "$TESTS"/md_test/*.bin; do [ -f "$f" ] && cp "$f" "$SD/roms/md/Caanoo test.md" && break; done
for f in "$TESTS"/gba_test/*.gba; do [ -f "$f" ] && cp "$f" "$SD/roms/gba/Caanoo test.gba" && break; done
if [ -f "$GAMES/ps1/legends.ccd" ]; then
    for f in "$GAMES"/ps1/legends.*; do ln -s "$f" "$SD/roms/ps1/"; done
    [ -n "${ST3:-}" ] && cp "$ST3" "$SD/saves/ps1/legends.st3" || true   # a save state in slot 3, if given
fi
for d in "$GAMES"/cave/*/; do [ -d "$d" ] && ln -s "${d%/}" "$SD/roms/cave/"; done

events() {   # file; "frame type code value" lines on stdin
    python3 -I -c '
import struct, sys
out = b""
for line in sys.stdin:
    if line.strip():
        f, t, c, v = map(int, line.split())
        out += struct.pack("<iiHHi", f, 0, t, c, v)
open(sys.argv[1], "wb").write(out)' "$1"
}
B="1 290"; X="1 291"; Y="1 289"; HOME="1 294"
press() { echo "$1 $2 1"; echo "$(($1 + 2)) $2 0"; }
down() { echo "$1 3 1 250"; echo "$(($1 + 2)) 3 1 128"; }
up() { echo "$1 3 1 30"; echo "$(($1 + 2)) 3 1 128"; }
right() { echo "$1 3 0 250"; echo "$(($1 + 2)) 3 0 128"; }
downs() { local f=$1; for _ in $(seq "$2"); do down "$f"; f=$((f + 6)); done; }

# run NAME BIN FRAMES SHOTS [args]: the events in $W/ev.NAME; the dumps in $W/d.NAME
run() {
    local name=$1 bin=$2 frames=$3 shots=$4; shift 4
    mkdir -p "$W/d.$name"
    [ -f "$W/ev.$name" ] || : >"$W/ev.$name"
    (cd "$SD/game/emu" && RETRO_ROOT="$SD" RETRO_FB="$W/fb" RETRO_EV="$W/ev.$name" RETRO_DSP=/dev/null \
        RETRO_FRAMES=$frames RETRO_DUMP="$W/d.$name" RETRO_SHOTS=$shots env ${RUN_ENV:-} \
        "$QEMU" -cpu arm926 -r 2.6.24 "bin/$bin.bin" "$@" >"$W/out.$name" 2>"$W/log.$name") || true
}
keep() {     # NAME FRAME PNG
    magick "$W/d.$1/frame_$(printf %05d "$2").ppm" "$OUT/$3"
}

# the Game Boy's game list: one made a favorite (X), then the list again
{ down 10; press 20 "$X"; } | events "$W/ev.list"
run list gb 60 50
keep list 50 gamelist.png
# the system list, with Favorites first
run systems gb 40 30 --systems "$W/choice"
keep systems 30 systems.png
{ down 10; } | events "$W/ev.systems2"
run systems2 gb 40 30 --systems "$W/choice"
keep systems2 30 systems_gb.png

# a game, its menu, then Settings (the 5th row), page by page
{ press 60 "$HOME"; downs 80 4; press 110 "$B"; downs 140 8; downs 200 8; downs 260 8; } | events "$W/ev.gb"
RUN_ENV="RETRO_SET=fps=1" run gb gb 300 50,75,130,190,250,295 "$SD/roms/gb/Caanoo test.gbc"
keep gb 50 game_gb.png
keep gb 75 menu.png
keep gb 130 settings_1.png
keep gb 190 settings_2.png
keep gb 250 settings_3.png
keep gb 295 settings_4.png

# the PS1: its settings (from the start, over the BIOS's black), and a game
if [ -e "$SD/roms/ps1/legends.ccd" ]; then
    { press 40 "$HOME"; downs 60 4; press 90 "$B"; downs 120 8; downs 180 8; } | events "$W/ev.ps1set"
    run ps1set ps1 240 100,170,235 "$SD/roms/ps1/legends.ccd"
    keep ps1set 100 ps1_settings_1.png
    keep ps1set 170 ps1_settings_2.png
    keep ps1set 235 ps1_settings_3.png
    if [ -f "$SD/saves/ps1/legends.st3" ]; then
        RUN_ENV="RETRO_BENCH=3 RETRO_SET=fps=1" run ps1game ps1 60 55 "$SD/roms/ps1/legends.ccd"
        keep ps1game 55 game_ps1.png
    fi
fi
ls "$OUT"
