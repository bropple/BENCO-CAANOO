#!/usr/bin/env bash
# Reset game under qemu, with the Game Boy emulator and our test program
# (tests/gb_test). A "Next start" setting (CPU speed) changed in the game's
# Settings: Reset game starts the program again on the same game, and the new
# speed is used. Only Screen size changed: Reset game is the core's own reset,
# no restart. (Doom always restarts: core_doom.h, CORE_RESET_RESTARTS.)
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/resettest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null

events() {   # file, then "frame type code value" lines on stdin
    python3 -I -c '
import struct, sys
out = b""
for line in sys.stdin:
    if line.strip():
        f, t, c, v = map(int, line.split())
        out += struct.pack("<iiHHi", f, 0, t, c, v)
open(sys.argv[1], "wb").write(out)' "$1"
}
run() {      # name, frames (events in $W/<name>/ev)
    local d="$W/$1"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP=/dev/null RETRO_FRAMES=$2 \
        "$QEMU" -cpu arm926 -r 2.6.24 "$HERE/../../game/emu/bin/gb.bin" "$d/roms/gb/test.gbc" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the emulator exited with an error"; exit 1; }
}
down() { for f in "$@"; do printf '%d 3 1 250\n%d 3 1 128\n' "$f" $((f + 2)); done; }
tap() { printf '%d 1 %d 1\n%d 1 %d 0\n' "$2" "$1" $(($2 + 2)) "$1"; }   # code, frame
B=290; Y=289; HOME=294
for r in cpu scale; do
    mkdir -p "$W/$r/roms/gb" "$W/$r/config"
    cp "$HERE/gb_test/test.gbc" "$W/$r/roms/gb/"
done
# HOME, down 5 to Settings (past Photos), B (it opens on Screen size); then:
#   cpu:   down 8 to CPU speed (past Screen sync and Brightness), B (533 -> 600)
#   scale: B on Screen size (1:1 -> Fit)
# Y out of Settings (the menu is on Settings), down 1 to Reset game, B
{ tap $HOME 60; down 70 76 82 88 92; tap $B 96
  down 104 110 116 122 128 134 140 146; tap $B 154; tap $Y 162; down 170; tap $B 178; } | events "$W/cpu/ev"
{ tap $HOME 60; down 70 76 82 88 92; tap $B 96
  tap $B 104; tap $Y 112; down 120; tap $B 128; } | events "$W/scale/ev"
run cpu 400
run scale 300

python3 -I - "$W" <<'PY'
import sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
cpu = open(f"{W}/cpu/log.txt").read()
scale = open(f"{W}/scale/log.txt").read()
check("CPU speed 533;" in cpu and "reset: CPU speed changed (Next start)" in cpu
      and "reset: starting " + W + "/cpu/roms/gb/test.gbc again" in cpu,
      "CPU speed changed, then Reset game: the program starts again on the same game")
after = cpu.split("reset: starting", 1)[-1]
check("loading " + W + "/cpu/roms/gb/test.gbc" in after and "CPU speed 600;" in after,
      "and the new start uses the new speed (600)")
check("settings changed" in scale and "reset:" not in scale and scale.count("\nloading /") == 1,
      "only Screen size changed: Reset game is the core's reset, no restart")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
