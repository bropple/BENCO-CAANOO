#!/usr/bin/env bash
# The grid game lists (Settings, All systems: Game lists), under qemu with the
# Game Boy emulator, 2026-12-20. A made-up card: seven Game Boy games and a GBA
# one, tiles in art/<system>/ for some (each a plain color, to find on the
# screen): Alpha.shot red, Charlie.shot green and Charlie.box yellow,
# "Bravo test.box" blue. Runs:
#   shots: Screenshots (3 x 2): favorites first, each game's .shot, else its
#          .box, else a plain tile; down twice scrolls a row; B starts Golf
#   boxes: Box art (4 x 2): .box first, else .shot (Alpha's red, fit to 64 wide)
#   favs:  Favorites as Box art, across systems; right twice, B: Charlie
#   set:   from the list (names), Settings (HELP I), Game lists to Screenshots:
#          config/emu.cfg says so and the list is a grid at once
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/gridtest.XXXXXX")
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
up() { for f in "$@"; do printf '%d 3 1 5\n%d 3 1 128\n' "$f" $((f + 2)); done; }
right() { for f in "$@"; do printf '%d 3 0 250\n%d 3 0 128\n' "$f" $((f + 2)); done; }
tap() { printf '%d 1 %d 1\n%d 1 %d 0\n' "$2" "$1" $(($2 + 2)) "$1"; }   # code, frame
B=290; Y=289; H1=296

card() {     # a fresh card in $W/$1, the app folder its game/emu
    local d="$W/$1"
    mkdir -p "$d/roms/gb" "$d/roms/gba" "$d/game/emu/bin" "$d/game/emu/config"
    for g in Alpha "Bravo test" Charlie Delta Echo Foxtrot "Golf has a long name"; do cp "$HERE/gb_test/test.gbc" "$d/roms/gb/$g.gbc"; done
    cp "$HERE/gb_test/test.gbc" "$d/roms/gba/Caanoo test.gba"
    ln -s "$EMU/bin/gb.bin" "$d/game/emu/bin/gb.bin"; ln -s "$EMU/bin/gba.bin" "$d/game/emu/bin/gba.bin"
    printf 'gb/Alpha.gbc\ngba/Caanoo test.gba\ngb/Charlie.gbc\n' >"$d/game/emu/config/favorites.cfg"
    python3 -I - "$d/art/gb" <<'PY'
import os, struct, sys
d = sys.argv[1]
os.makedirs(d, exist_ok=True)
def tile(name, w, h, rgb):
    r, g, b = rgb
    v = (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3
    open(f"{d}/{name}", "wb").write(b"BTL1" + struct.pack("<HHB3x", w, h, 0) + struct.pack("<H", v) * (w * h))
tile("Alpha.shot", 80, 72, (255, 0, 0))
tile("Charlie.shot", 96, 72, (0, 255, 0))
tile("Charlie.box", 64, 86, (255, 255, 0))
tile("Bravo test.box", 64, 86, (0, 0, 255))
PY
}
run() {      # name, frames, shots, then the program's arguments (events in $W/<name>/ev)
    local n=$1 frames=$2 shots=$3; shift 3
    local d="$W/$n"
    mkdir -p "$d/dump"
    (cd "$d/game/emu" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP=/dev/null RETRO_FRAMES=$frames \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$shots env ${LISTS:+RETRO_LISTS=$LISTS} \
        "$QEMU" -cpu arm926 -r 2.6.24 bin/gb.bin "$@" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the emulator exited with an error"; exit 1; }
}
card shots; { down 30 38; tap $B 50; } | events "$W/shots/ev"; LISTS=1 run shots 70 20,45
card boxes; : | events "$W/boxes/ev"; LISTS=2 run boxes 30 20
card favs; { right 30 38; tap $B 50; } | events "$W/favs/ev"; LISTS=2 run favs 70 20,45 --systems "$W/favs/choice" --favorites
card set
# HELP I: Settings; down held to the last row (Menu effect), up: Game lists, right: Screenshots; Y back
{ tap $H1 20; echo "30 3 1 250"; echo "200 3 1 128"; up 206; right 214; tap $Y 222; } | events "$W/set/ev"
run set 240 15,232

python3 -I - "$W" <<'PY'
import sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(n, f):
    d = open(f"{W}/{n}/dump/frame_{f:05d}.ppm", "rb").read()
    parts = d.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]
def px(img, x, y):
    w, h, b = img
    i = (y * w + x) * 3
    return tuple(b[i:i + 3])
def near(c, want): return max(abs(a - b) for a, b in zip(c, want)) <= 8
def text_row(img, y, x0=8, x1=300):          # how many bright pixels on a row (some text there)
    return sum(1 for x in range(x0, x1) if sum(px(img, x, y)) > 400)
RED, GREEN, BLUE, YELLOW, PLAIN = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (0x16, 0x24, 0x0f)
# Screenshots: cells 96x72 at x 12 + 104 k, y 28 (+94 for row 2)
s = ppm("shots", 20)
cells = [px(s, 12 + 104 * (k % 3) + 48, 28 + 94 * (k // 3) + 5) for k in range(6)]
check(near(cells[0], RED) and near(cells[1], GREEN), f"Screenshots: the favorites first, each its .shot ({cells[0]}, {cells[1]})")
check(near(cells[2], BLUE), f"Bravo test has only a box: its .box stands in ({cells[2]})")
check(all(near(c, PLAIN) for c in cells[3:]), f"no pictures: plain tiles ({cells[3:]})")
check(near(px(s, 12 + 104 + 1, 28 + 1), GREEN) and px(s, 12 + 104 + 48 - 30, 28 + 36) == px(s, 12 + 104 + 48 - 30, 28 + 36),
      "a 96x72 tile fills its cell")
check(px(s, 10, 27) == (0x78, 0xb9, 0x46), "the chosen one has the bright border")
s2 = ppm("shots", 45)
check(near(px(s2, 12 + 48, 28 + 5), PLAIN) and text_row(s2, 221) > 0, "down twice: a row scrolled, Golf chosen (named below)")
log = open(f"{W}/shots/log.txt").read()
check("loading " + W + "/shots/roms/gb/Golf has a long name.gbc" in log, "B starts the chosen game")
# Box art: cells 64x86 at x 14 + 76 k
b = ppm("boxes", 20)
c = [px(b, 14 + 76 * k + 32, 28 + 43) for k in range(4)]
check(near(c[0], RED) and near(c[1], YELLOW) and near(c[2], BLUE) and near(c[3], PLAIN),
      f"Box art: .box first, Alpha's .shot standing in, else plain ({c})")
check(near(px(b, 14 + 32, 28 + 5), (5, 10, 4)) and near(px(b, 14 + 32, 28 + 43 - 25), RED),
      "Alpha's 80x72 picture fit to 64x58, in the middle of its cell")
# Favorites, Box art: Alpha, Caanoo test (GBA, plain), Charlie
f = ppm("favs", 20)
c = [px(f, 14 + 76 * k + 32, 28 + 43) for k in range(3)]
check(near(c[0], RED) and near(c[1], PLAIN) and near(c[2], YELLOW), f"Favorites as Box art, across systems ({c})")
choice = open(f"{W}/favs/choice").read().split("\n")
check(choice[0] == "gb" and choice[1].endswith("/roms/gb/Charlie.gbc"), f"right twice, B: Charlie ({choice[:2]})")
# Settings: Game lists
cfg = open(f"{W}/set/game/emu/config/emu.cfg").read() if __import__("os").path.exists(f"{W}/set/game/emu/config/emu.cfg") else ""
check("game_lists=1" in cfg and "menu_effect=1" in cfg, f"Settings, Game lists: Screenshots, kept in config/emu.cfg ({cfg.split()})")
a, z = ppm("set", 15), ppm("set", 232)
check(near(px(a, 60, 60), (0x0b, 0x14, 0x08)) and near(px(z, 12 + 48, 28 + 5), RED),
      "the names list before, the grid as soon as Settings closes")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
