#!/usr/bin/env bash
# Run the SNES emulator (apps/game/emu/bin/snes.bin) under qemu on our own test
# program (tests/snes_test), with scripted buttons, and check the screen sizes,
# the buttons, the sound, a save state and quitting. Works in a fresh folder
# (prints its path). The menus themselves are the GBA emulator's (test_gba.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${SNES_BIN:-$HERE/../../game/emu/bin/snes.bin}"   # SNES_BIN: test another build
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
python3 -I "$HERE/snes_test/make_rom.py" "$HERE/snes_test/test.sfc" >/dev/null
W=$(mktemp -d "${TMPDIR:-/tmp}/snestest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"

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
run() {      # folder, frames, shots, settings
    local d=$1 frames=$2 shots=$3
    mkdir -p "$d/roms/snes" "$d/dump"
    cp "$HERE/snes_test/test.sfc" "$d/roms/snes/"
    mkdir -p "$d/config"
    printf '%b' "$4" >"$d/config/settings_snes.cfg"
    [ -f "$d/ev" ] || : >"$d/ev"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=$frames \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$shots "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" "$d/roms/snes/test.sfc" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the emulator exited with an error ($d)"; exit 1; }
}

# 1. Full (set; 1:1 is the default since 2026-12-13): picture and buttons. Caanoo B, Y, HELP I, stick up.
mkdir -p "$W/play"
events "$W/play/ev" <<'EV'
110 1 290 1
130 1 290 0
140 1 289 1
160 1 289 0
170 1 296 1
190 1 296 0
200 3 1 30
220 3 1 128
EV
run "$W/play" 240 1,100,120,150,180,210,235 "scale=2\n"
# 2-4. the other sizes, and smoothing
# (1:1 starts from a settings.cfg with the first version's default buttons)
run "$W/one" 60 50 "scale=0\nfastsound=0\nbutton0=4\nbutton1=1\nbutton2=2\nbutton3=3\nbutton4=5\nbutton5=6\nbutton6=7\nbutton7=8\n"
run "$W/sq" 60 50 "scale=1\nsmooth=1\n"
run "$W/sm" 60 50 "scale=2\nsmooth=1\n"
# the SNES sound chip asked for more sound (what the frontend does when behind):
# 267 core frames (1/120 s) more each frame
RETRO_MORE_SOUND=267 run "$W/more" 60 50 "fastsound=0\n"   # 267: 1/120 s at 32040 Hz
# Fast sound (the default since 2026-12-13): the core mixes at 22050 Hz, no echo;
# without it, 32040
run "$W/fast" 240 50 "fastsound=0\n"
# Fast sound's parts on their own (split 2026-12-14): 22 kHz, echo kept, no smoothing
run "$W/split" 60 50 "sndrate=1\necho=0\nsndsmooth=1\n"
# 5. save a state from the HOME menu, then hold HOME to quit
mkdir -p "$W/menu"
events "$W/menu/ev" <<'EV'
60 1 294 1
64 1 294 0
72 3 1 250
74 3 1 128
80 1 290 1
82 1 290 0
120 1 294 1
EV
run "$W/menu" 300 70,100 ""

python3 -I - "$W" <<'PY'
import os, struct, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(run, n):
    return open(f"{W}/{run}/dump/frame_{n:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def scr(img, x, y):              # green's low bits masked: the test ROM's colour math
    o = (y * 320 + x) * 3        # (adding 0) rounds green 248 up to 252
    return (img[o], img[o + 1] & 0xf8, img[o + 2])
WHITE, RED, GREEN, BLUE, YELLOW, BLACK = (248,) * 3, (248, 0, 0), (0, 248, 0), (0, 0, 248), (248, 248, 0), (0, 0, 0)

print("-- Full (the default)")
log = open(f"{W}/play/log.txt").read()
f1 = ppm("play", 1)
check(scr(f1, 40, 122) == (0x78, 0xb8, 0x46) and "loading took" in log and "(128 KB through the bar)" in log,
      "loading screen, the game read into memory through the bar")
f = {n: ppm("play", n) for n in (100, 120, 150, 180, 210, 235)}
check(scr(f[100], 0, 0) == RED and scr(f[100], 319, 0) == RED and scr(f[100], 160, 10) == GREEN,
      "stripes from the top left corner to the right edge (red, then green)")
check(scr(f[100], 0, 239) == WHITE and scr(f[100], 319, 200) == WHITE, "white bottom half, to the corner")
check(scr(f[120], 160, 200) == RED, "Caanoo B is SNES A (red)")
check(scr(f[150], 160, 200) == GREEN, "Caanoo Y is SNES B (green)")
check(scr(f[180], 160, 200) == BLUE, "HELP I is Start (blue)")
check(scr(f[210], 160, 200) == YELLOW, "stick up is Up (yellow)")
check(scr(f[235], 160, 200) == WHITE, "white again when let go")
d = open(f"{W}/play/snd", "rb").read()
secs = len(d) / 4 / 22050
check(abs(secs - 240 / 60.0988) < 0.05, f"sound length {secs:.3f} s for 240 frames")

pl = open(f"{W}/play/log.txt").read()
check("sound rate 22050 Hz" in pl and "sound 22050 Hz" in pl and "echo off, sound smoothing off" in pl
      and "fast sound CPU on" in pl,
      "the defaults: 22 kHz, no echo, no smoothing (Fast sound's) and Fast sound CPU")
fl = open(f"{W}/fast/log.txt").read()
check("sound rate 32040 Hz" in fl and "sound 32040 Hz" in fl and "echo on, sound smoothing on" in fl,
      "an old fastsound=0: 32040 Hz, echo and smoothing on")
sl = open(f"{W}/split/log.txt").read()
check("sound rate 22050 Hz" in sl and "sound 22050 Hz" in sl and "echo on, sound smoothing off" in sl,
      "the three parts set on their own: 22 kHz, echo on, smoothing off")
secs = os.path.getsize(f"{W}/fast/snd") / 4 / 22050
check(abs(secs - 240 / 60.0988) < 0.05, f"Fast sound off: sound length {secs:.3f} s for 240 frames")
more, base = os.path.getsize(f"{W}/more/snd"), os.path.getsize(f"{W}/one/snd")
check(abs(more / base - 1.5) < 0.01, f"more sound from the core: x{more / base:.3f} the sound of the same 60 frames (1.5)")
print("-- 1:1, 8:7, smoothing")
check("buttons: moved to the new defaults" in open(f"{W}/one/log.txt").read(),
      "a settings.cfg with the old default buttons gets the new ones")
o = ppm("one", 50)
check(scr(o, 31, 100) == BLACK and scr(o, 32, 100) != BLACK and scr(o, 287, 100) != BLACK
      and scr(o, 288, 100) == BLACK, "1:1: 256 wide in the middle (x 32-287)")
check(scr(o, 100, 7) == BLACK and scr(o, 100, 8) == RED and scr(o, 100, 13) == GREEN and scr(o, 100, 12) == RED
      and scr(o, 100, 231) == WHITE and scr(o, 100, 232) == BLACK, "1:1: 224 high (y 8-231), stripes 5 lines")
q = ppm("sq", 50)
check(scr(q, 11, 100) == BLACK and scr(q, 12, 100) != BLACK and scr(q, 303, 100) != BLACK
      and scr(q, 304, 100) == BLACK and scr(q, 100, 7) == BLACK, "8:7: 292 wide (x 12-303), 224 high")
m = ppm("sm", 50)
# red and green averaged byte by byte (248, 0 -> 124; 252, 0 -> 126, masked 120)
mixed = sum(1 for y in range(120) if scr(m, 100, y) == (0x7c, 0x78, 0))
plain = sum(1 for y in range(120) if scr(ppm("play", 100), 100, y) == (0x7c, 0x78, 0))
check(mixed == 2 and plain == 0, f"Full: smoothing blends the 2 doubled rows on stripe edges ({mixed}; {plain} without)")

print("-- save state, quit")
st = f"{W}/menu/saves/snes/test.st1"
log = open(f"{W}/menu/log.txt").read()
check(os.path.exists(st) and os.path.getsize(st) > 100000, f"state 1 saved ({os.path.getsize(st) if os.path.exists(st) else 0} bytes)")
check(scr(ppm("menu", 70), 100, 40) != scr(ppm("menu", 100), 100, 40), "the menu opened over the game")
check(scr(ppm("menu", 100), 4, 233) != BLACK, "'State 1 saved' message after resuming")
check(log.rstrip().endswith("quit") and not os.path.exists(f"{W}/menu/saves/snes/test.srm"),
      "held HOME quit; no save file for a game without one")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
