#!/usr/bin/env bash
# Brightness (every system's Picture settings) under qemu, with the Game Boy
# emulator and our test program (tests/gb_test). It is the system's own: the
# level comes from a test common.ini (RETRO_COMMON_INI; on the Caanoo the
# firmware's, on the internal flash, only ever read), here 3. In Settings,
# Brightness from 3 to 4, then round to 1: each sent at once (50, 30; under
# qemu the framebuffer is a file, so the ioctl itself fails, and the log says
# so); the system's 3 (40) put back on the way out, and nothing kept. A start
# with no change sends nothing; a level out of range reads as 3, as the menu
# reads it. Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/brighttest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
mkdir -p "$W/roms/gb"
cp "$HERE/gb_test/test.gbc" "$W/roms/gb/one.gbc"
printf '[main]\nlanguage = en_US.utf8\n\n[display]\nbrightness = 3\n\n[photo]\nposition = -1\n' >"$W/common.ini"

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
run() {      # name, frames, shots (events in $W/<name>.ev, if any)
    mkdir -p "$W/dump_$1"
    [ -f "$W/$1.ev" ] || : >"$W/$1.ev"
    (cd "$W" && RETRO_ROOT="$W" RETRO_FB="$W/fb" RETRO_EV="$W/$1.ev" RETRO_DSP=/dev/null RETRO_FRAMES=$2 \
        RETRO_COMMON_INI="$W/common.ini" RETRO_DUMP="$W/dump_$1" RETRO_SHOTS=$3 "$QEMU" -cpu arm926 -r 2.6.24 \
        "$HERE/../../game/emu/bin/gb.bin" "$W/roms/gb/one.gbc" 2>"$W/$1.log") || {
        cat "$W/$1.log"; echo "FAIL: the emulator exited with an error"; exit 1; }
}
# HOME, down 5 to Settings (past Photos), B (it opens on Screen size); down 4 to Brightness
# (Smoothing, Show FPS, Screen sync, Brightness); B, B (3 -> 4 -> 1);
# Y out of Settings, Y out of the menu; HOME held: quit
events "$W/a.ev" <<'EV'
60 1 294 1
64 1 294 0
70 3 1 250
72 3 1 128
76 3 1 250
78 3 1 128
82 3 1 250
84 3 1 128
88 3 1 250
90 3 1 128
92 3 1 250
94 3 1 128
96 1 290 1
98 1 290 0
104 3 1 250
106 3 1 128
110 3 1 250
112 3 1 128
116 3 1 250
118 3 1 128
122 3 1 250
124 3 1 128
130 1 290 1
132 1 290 0
138 1 290 1
140 1 290 0
150 1 289 1
152 1 289 0
158 1 289 1
160 1 289 0
220 1 294 1
EV
run a 400 128,145
sed -i 's/brightness = 3/brightness = 1/' "$W/common.ini"
run b 60 50                         # the system's 1, no change: nothing sent
sed -i 's/brightness = 1/brightness = 7/' "$W/common.ini"
run c 60 50                         # out of range: 3

python3 -I - "$W" <<'PY'
import re, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def sent(run):                     # the levels sent, in order: "brightness 2 (35): ..."
    return re.findall(r"^brightness (\d) \((\d+)\): ", open(f"{W}/{run}.log").read(), re.M)
a, b, c = sent("a"), sent("b"), sent("c")
log = lambda run: open(f"{W}/{run}.log").read()
check("brightness: the system's 3" in log("a"), "the system's level read from common.ini (3)")
check(a == [("4", "50"), ("1", "30"), ("3", "40")], f"4 and 1 sent at once, the system's 3 put back on the way out {a}")
check("brightness: the system's 1" in log("b"), "run b read the system's 1")
check(b == [], f"no change sends nothing {b}")
check("brightness: the system's 3" in log("c"), "7 in common.ini reads as 3")
check(c == [], f"nothing sent in run c {c}")
import os
check(not os.path.exists(f"{W}/config/brightness.cfg"), "nothing kept on the card")
check(open(f"{W}/common.ini").read().count("brightness = 7") == 1, "common.ini left as it was")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
