#!/usr/bin/env bash
# The HOME menu's Photos (the viewer), the grid picture and the menu effect,
# under qemu with the Game Boy emulator and our test program (tests/gb_test),
# 2026-12-20. Two screenshots are taken from the menu; three PNGs made on the PC
# are already in photo/ (zlib-compressed: RGB, a palette, RGBA bigger than the
# screen), older than those. In Photos: newest first, each shown as it should
# be (the PC's at 1:1, the big one shrunk to fit), A makes one the game's grid
# picture (art/gb/test.shot, marked chosen), X then B deletes one. Each step of
# the effect is dumped (RETRO_FX_DUMP): the line, the box opening, closing.
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/photostest.XXXXXX")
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
down() { for f in "$@"; do printf '%d 3 1 250\n%d 3 1 128\n' "$f" $((f + 2)); done; }
right() { for f in "$@"; do printf '%d 3 0 250\n%d 3 0 128\n' "$f" $((f + 2)); done; }
left() { for f in "$@"; do printf '%d 3 0 5\n%d 3 0 128\n' "$f" $((f + 2)); done; }
tap() { printf '%d 1 %d 1\n%d 1 %d 0\n' "$2" "$1" $(($2 + 2)) "$1"; }   # code, frame
A=288; B=290; X=291; Y=289; HOME=294

D="$W/run"
mkdir -p "$D/roms/gb" "$D/photo" "$D/fx"
cp "$HERE/gb_test/test.gbc" "$D/roms/gb/"
# the PC's pictures: deflate with its own codes (ImageMagick's zlib), each kind
# (16 bits a channel; a 4-bit palette; 8-bit RGBA)
magick -size 160x144 gradient:'#ff4000-#0040ff' -fill white -draw 'circle 80,72 80,30' -depth 16 -define png:color-type=2 "$D/photo/test 900.png"
magick -size 160x144 plasma:fractal -seed 7 -colors 16 -define png:color-type=3 -define png:bit-depth=4 "$D/photo/test 901.png"
magick -size 300x300 radial-gradient:'#ffff00ff-#00ff0000' -depth 8 -define png:color-type=6 "$D/photo/test 902.png"
touch -d '-1 hour' "$D/photo/test 900.png"; touch -d '-2 hours' "$D/photo/test 901.png"; touch -d '-3 hours' "$D/photo/test 902.png"

# HOME; down 3 to Screenshot, B twice (001, 002); down to Photos, B: 002.
# Right: 001, 900 (dump), 901 (dump), 902 (dump); left twice: 900; A: the grid
# picture (dump); left: 001; X (dump: asking), B: deleted (dump); Y: the menu
# (dump); Y: the game again
{ tap $HOME 60; down 70 76 82; tap $B 90; tap $B 100; down 110; tap $B 118
  right 130 138; right 150; right 162; left 174 180; tap $A 186
  left 198; tap $X 204; tap $B 214; tap $Y 226; tap $Y 240; } | events "$D/ev"
(cd "$D" && RETRO_ROOT="$D" RETRO_FB="$D/fb" RETRO_EV="$D/ev" RETRO_DSP=/dev/null RETRO_FRAMES=300 \
    RETRO_DUMP="$D" RETRO_SHOTS=125,145,157,169,192,210,220,234,290 RETRO_FX_DUMP="$D/fx" \
    "$QEMU" -cpu arm926 -r 2.6.24 "$HERE/../../game/emu/bin/gb.bin" "$D/roms/gb/test.gbc" 2>"$D/log.txt") || {
    cat "$D/log.txt"; echo "FAIL: the emulator exited with an error"; exit 1; }
for f in 900 901 902; do magick "$D/photo/test $f.png" -background black -flatten -depth 8 "$D/want_$f.ppm"; done

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
D = W + "/run"
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(p):
    d = open(p, "rb").read()
    parts = d.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]
def px(img, x, y):
    w, h, b = img
    i = (y * w + x) * 3
    return b[i:i + 3]
def frame(n): return ppm(f"{D}/frame_{n:05d}.ppm")
def same_at(shot, want, x0, y0, rows=None):   # the picture want, at (x0, y0) of the screen
    w, h, b = want
    worst = 0
    for y in range(rows or h):
        for x in range(w):
            a, c = px(shot, x0 + x, y0 + y), px(want, x, y)
            worst = max(worst, max(abs(a[i] - c[i]) for i in range(3)))
    return worst
def box_scale(want, dw, dh):                  # photos.h's pic_scale, for a picture bigger than the box
    w, h, b = want
    out = bytearray(dw * dh * 3)
    for y in range(dh):
        y0, y1 = y * h // dh, max((y + 1) * h // dh, y * h // dh + 1)
        for x in range(dw):
            x0, x1 = x * w // dw, max((x + 1) * w // dw, x * w // dw + 1)
            k = (x1 - x0) * (y1 - y0)
            for c in range(3):
                s = sum(b[(j * w + i) * 3 + c] for j in range(y0, y1) for i in range(x0, x1))
                out[(y * dw + x) * 3 + c] = (s + k // 2) // k
    return dw, dh, bytes(out)
log = open(f"{D}/log.txt").read()
names = sorted(os.listdir(f"{D}/photo"))
check(names == ["test 002.png", "test 900.png", "test 901.png", "test 902.png"],
      f"two screenshots taken, 001 deleted from Photos: {names}")
check("deleted " + D + "/photo/test 001.png" in log, "the log says what was deleted")
v900, v901, v902 = (ppm(f"{D}/want_{n}.ppm") for n in (900, 901, 902))
check(same_at(frame(145), v900, 80, 48) == 0, "the PC's RGB picture (its own deflate codes): exact, at 1:1, centered")
check(same_at(frame(157), v901, 80, 48) == 0, "the palette one: exact")
worst = same_at(frame(169), box_scale(v902, 240, 240), 40, 0, rows=240 - 28)   # above the info bar
check(worst <= 1, f"RGBA 300x300, over black: shrunk to 240x240 by averaging (off by at most {worst})")
t = open(f"{D}/art/gb/test.shot", "rb").read() if os.path.exists(f"{D}/art/gb/test.shot") else b""
tw, th = (t[4] | t[5] << 8, t[6] | t[7] << 8) if len(t) >= 12 else (0, 0)
check(t[:4] == b"BTL1" and t[8] == 1 and (tw, th) == (80, 72) and len(t) == 12 + tw * th * 2,
      f"A: art/gb/test.shot from 900 (160x144 -> {tw}x{th}), marked chosen")
if len(t) >= 12 + 2 * 40 * 72:                # its middle: the circle, white
    v = t[12 + (36 * tw + 40) * 2] | t[13 + (36 * tw + 40) * 2] << 8
    check(v == 0xffff, f"the tile is that picture (its middle {v:#06x}, white)")
check("tile: " + D + "/art/gb/test.shot" in log.split("chosen:")[0],
      "the first screenshot made the tile, before anything was chosen")
fx = sorted(os.listdir(f"{D}/fx"))
check(len(fx) == 9 + 11 + 11 + 8, f"the effect's steps: {len(fx)} (the menu 9 on, Photos 11 in and 11 back, 8 off)")
if fx:
    s1 = ppm(f"{D}/fx/{fx[1]}")                 # step 2: the line across the middle
    cy = 4 + (8 + 16 * 10 + 32) // 2
    check(px(s1, 160, cy) == b"\xff\xff\xff" and px(s1, 160, cy - 10) != b"\xff\xff\xff",
          "step 2 is the line of light, the menu not yet there")
    s8 = ppm(f"{D}/fx/{fx[7]}")
    check(px(s8, 60, 10) != px(s1, 60, 10), "step 8: the box has opened")
    last = ppm(f"{D}/fx/{fx[-1]}")
    g = frame(290)
    check(px(last, 5, 120) == px(g, 5, 120), "the last step is the game as it was, and it plays on")
m = frame(234)
check(px(m, 54, 4 + 6 + 4 * 16 + 4) == bytes((0x3f, 0x5c, 0x28)), "back in the menu, on Photos")
check(open(f"{D}/fb", "rb") and "settings changed" not in log, "nothing else changed")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
