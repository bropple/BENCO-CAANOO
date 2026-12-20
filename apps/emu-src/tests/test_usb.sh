#!/usr/bin/env bash
# USB keyboards and pads (common/usbin.h) in the Game Boy emulator's game list
# and settings, from event files (USBIN_KBD, USBIN_PAD); 20 games, "Game 00"
# to "Game 19", in a fresh folder per run:
#   run 1: a keyboard: Down three times, Page Down (R: a page, 11 rows),
#          Enter (B) starts Game 14
#   run 2: a DirectInput pad, its default layout: the hat down twice, button 3
#          (the right face button: B) starts Game 02
#   run 3: a pad with a layout in usbpads.txt (button 1 is B): the stick down
#          once; button 3 now does nothing; button 1 starts Game 01
#   run 4: the setup screen: a game, HOME, Settings, down to "USB controller",
#          B; the pad's buttons for top, right, bottom, left, L, R, Start;
#          Caanoo Y skips Select and Home: usbpads.txt has the layout
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/usbtest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
for n in 1 2 3 4; do
    mkdir -p "$W/$n/roms/gb"
    for i in $(seq -w 0 19); do cp "$HERE/gb_test/test.gbc" "$W/$n/roms/gb/Game $i.gbc"; done
done

events() {   # file, then "frame type code value" lines on stdin
    python3 -I -c '
import struct, sys
ev = [tuple(map(int, l.split())) for l in sys.stdin if l.strip()]
open(sys.argv[1], "wb").write(b"".join(struct.pack("<iiHHi", f, 0, t, c, v) for f, t, c, v in sorted(ev, key=lambda e: e[0])))' "$1"
}
key() { echo "$1 1 $2 1"; echo "$(($1 + ${3:-2})) 1 $2 0"; }   # frame, code [, frames held]

# run 1: keyboard codes: Down 108, Page Down 109, Enter 28
{ key 10 108; key 14 108; key 18 108; key 22 109; key 30 28; } | events "$W/kbd.1"
# run 2: the hat (ABS_HAT0Y 17) down twice; button 3 (code 0x122)
{ echo "10 3 17 1"; echo "12 3 17 0"; echo "14 3 17 1"; echo "16 3 17 0"; key 25 $((0x122)); } | events "$W/pad.2"
# run 3: ABS_Y (1) down and back; button 3, then button 1 (0x120)
echo "1234:5678 B=1" >"$W/3/usbpads.txt"
{ echo "10 3 1 255"; echo "12 3 1 128"; key 20 $((0x122)); key 30 $((0x120)); } | events "$W/pad.3"
# run 4: Caanoo buttons (B 290, Y 289, HOME 294) and the pad's buttons
{ key 10 290; key 60 294; key 90 290
  echo "100 3 1 255"; echo "260 3 1 128"                       # Down held to the last row (All systems: Menu effect)
  echo "264 3 1 0"; echo "266 3 1 128"                         # Up: Game lists (All systems)
  echo "268 3 1 0"; echo "270 3 1 128"                         # Up: Restore defaults
  echo "272 3 1 0"; echo "274 3 1 128"                         # Up: USB controller
  key 280 290                                                  # B: set up
  key 370 289; key 380 289; key 400 289; } | events "$W/ev.4"  # Y: skip Select, Home; then back
{ for f in 70 74 78 82 86; do echo "$f 3 17 1"; echo "$((f + 2)) 3 17 0"; done   # the pad's hat: down to Settings (past Photos)
  key 300 $((0x123)); key 310 $((0x121)); key 320 $((0x120)); key 330 $((0x122))   # top, right, bottom, left
  key 340 $((0x124)); key 350 $((0x125)); key 360 $((0x129)); } | events "$W/pad.4"   # L, R, Start (button 10)

run() {   # n, frames, then VAR=value...
    local n=$1 frames=$2; shift 2
    (cd "$W/$n" && env RETRO_ROOT="$W/$n" RETRO_FRAMES=$frames RETRO_FB="$W/$n/fb" RETRO_DSP=/dev/null \
        USBIN_PADS="$W/$n/usbpads.txt" "$@" "$QEMU" -cpu arm926 -r 2.6.24 "$EMU/bin/gb.bin" 2>"$W/log.$n") || true
}
run 1 60 RETRO_EV=/dev/null USBIN_KBD="$W/kbd.1"
run 2 60 RETRO_EV=/dev/null USBIN_PAD="$W/pad.2"
run 3 60 RETRO_EV=/dev/null USBIN_PAD="$W/pad.3"
run 4 440 RETRO_EV="$W/ev.4" USBIN_PAD="$W/pad.4"

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok   " if ok else "FAIL ") + what)
    bad += not ok
def log(n): return open(os.path.join(W, "log.%d" % n)).read()
def started(n):
    for l in log(n).splitlines():
        if "loading " in l: return l.rsplit("/", 1)[1].strip()
    return None
check("usb: keyboard test keyboard" in log(1), "the keyboard was taken")
check(started(1) == "Game 14.gbc", "keyboard: Down x3, Page Down (a page), Enter (%s)" % started(1))
check(started(2) == "Game 02.gbc", "pad, default layout: hat down x2, button 3 (%s)" % started(2))
check(started(3) == "Game 01.gbc", "pad, usbpads.txt's layout: stick down, button 3 nothing, button 1 (%s)" % started(3))
pads = open(os.path.join(W, "4", "usbpads.txt")).read() if os.path.exists(os.path.join(W, "4", "usbpads.txt")) else ""
check(pads.startswith("1234:5678 A=3 B=2 X=4 Y=1 L=5 R=6 HELP1=10  # test pad"), "setup screen: the layout saved (%r)" % pads.strip())
check("saved in" in log(4), "setup: logged")
print("ALL OK" if not bad else "FAILED: %d" % bad)
sys.exit(1 if bad else 0)
PY
