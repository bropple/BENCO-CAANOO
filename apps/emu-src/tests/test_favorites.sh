#!/usr/bin/env bash
# Favorites, end to end: the real emu.gpe runs in a fresh folder laid out like
# the SD card, with stand-ins for gb.bin that run the real one under qemu, each
# run with its own scripted buttons (ev.N). The steps:
#   1 the system list: B on Game Boy
#   2 its game list: down, X (a favorite: it moves first), Y back
#   3 the system list: Favorites is the first row; B, then B on the game
#   4 the game, started from Favorites: HOME, "Game list" -> back to Favorites
#   5 Favorites again (opened by itself): X takes it out (star hollow), Y back,
#     the system list has no Favorites row now; HOME quits
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/favtest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
mkdir -p "$W/sd/game/emu/bin" "$W/sd/roms/gb"
cp "$HERE/gb_test/test.gbc" "$W/sd/roms/gb/Caanoo test.gbc"
cp "$HERE/gb_test/test.gbc" "$W/sd/roms/gb/Another test.gbc"
cp "$EMU/emu.gpe" "$W/sd/game/emu/"
echo 0 >"$W/count"
cat >"$W/sd/game/emu/bin/gb.bin" <<EOF
#!/bin/sh
n=\$((\$(cat "$W/count") + 1)); echo \$n >"$W/count"
echo "run \$n: \$*" >>"$W/runs.txt"
mkdir -p "$W/dump.\$n"
RETRO_EV="$W/ev.\$n" RETRO_FRAMES=200 RETRO_FB="$W/fb" RETRO_DSP=/dev/null RETRO_DUMP="$W/dump.\$n" \\
    RETRO_SHOTS=15,30,50,60 "$QEMU" -cpu arm926 -r 2.6.24 "$EMU/bin/gb.bin" "\$@" 2>"$W/log.\$n"
code=\$?; echo "run \$n exit \$code" >>"$W/runs.txt"; exit \$code
EOF
chmod +x "$W/sd/game/emu/bin/gb.bin"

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
B="1 290"; X="1 291"; Y="1 289"; HOME="1 294"
press() { echo "$1 $2 1"; echo "$(($1 + 2)) $2 0"; }
down() { echo "$1 3 1 250"; echo "$(($1 + 2)) 3 1 128"; }
up() { echo "$1 3 1 30"; echo "$(($1 + 2)) 3 1 128"; }
{ press 10 "$B"; } | events "$W/ev.1"
{ down 10; press 20 "$X"; press 40 "$Y"; } | events "$W/ev.2"
{ up 10; press 20 "$B"; press 40 "$B"; } | events "$W/ev.3"
{ press 60 "$HOME"; for i in 0 1 2 3 4 5; do down $((70 + i * 6)); done; down 106; press 110 "$B"; } | events "$W/ev.4"
{ press 20 "$X"; press 40 "$Y"; press 70 "$HOME"; } | events "$W/ev.5"

(cd "$W/sd/game/emu" && sh ./emu.gpe >"$W/emu.out" 2>&1) || true

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def px(n, f, x, y):
    d = open(f"{W}/dump.{n}/frame_{f:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
    o = (y * 320 + x) * 3
    return tuple(d[o:o + 3])
runs = open(f"{W}/runs.txt").read()
print(runs.rstrip())
rom = f"{W}/sd/roms/gb/Caanoo test.gbc"
want = ["run 1: --systems", "run 1 exit 0", "run 2: ", "run 2 exit 3", "run 3: --systems", "run 3 exit 0",
        f"run 4: --favorite {rom}", "run 4 exit 4", "run 5: --systems", "run 5 exit 0",
        "run 6: --screen-reset", "run 6 exit"]   # the last: the screen back to 24 bits (no /dev/mem here: exit 1)
lines = runs.splitlines()
check(len(lines) == 12 and all(l.startswith(w) for l, w in zip(lines, want)),
      "emu.gpe: systems, game list, systems, the favorite, Favorites again, quit, screen reset")
check("--favorites" in lines[8], "after \"Game list\" in a favorite, emu.gpe opens Favorites")
log2 = open(f"{W}/log.2").read()
check("favorite: gb/Caanoo test.gbc" in log2, "X on the game list makes a favorite")
STAR = (0xee, 0xcb, 0x2e)
check(px(2, 30, 320 - 20 + 5, 28 + 2 + 5) == STAR, "it moves first in the list, with a star")
check(px(3, 15, 12 + 5, 36 + 2 + 5) == STAR, "the system list's first row is Favorites, with a star")
check("loading " + rom in open(f"{W}/log.4").read(), "B on it in Favorites starts that game")
log5 = open(f"{W}/log.5").read()
check("not a favorite: gb/Caanoo test.gbc" in log5, "X in Favorites takes it out")
check(px(5, 30, 320 - 20 + 5, 28 + 2) == (0x9f, 0xb8, 0x8a) and px(5, 30, 320 - 20 + 5, 28 + 2 + 5) != STAR,
      "its star goes hollow, the game still shown")
check(px(5, 60, 12 + 5, 36 + 2 + 5) != STAR, "back on the system list: no Favorites row now")
favs = open(f"{W}/sd/game/emu/config/favorites.cfg").read()
check(favs == "", f"favorites.cfg empty again ({favs!r})")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
