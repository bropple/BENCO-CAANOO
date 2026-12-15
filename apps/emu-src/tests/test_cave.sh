#!/usr/bin/env bash
# Run the Cave Story player (apps/game/emu/bin/cave.bin, NXEngine) under qemu on
# the original freeware game (cores/nxengine/datafiles, from NXEngine's clone)
# and on a small data mod made from it here, with scripted buttons. Checks: a
# game folder in the game list (by its folder name, dots and all), the buttons
# (the intro skipped, New game), each game's own save folder, the HOME menu's
# word on states, and a mod's own files: a new map named in the stage table
# (read from the folder: fix_nxengine.py) and an NPC sheet NXEngine doesn't
# know. Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${CAVE_BIN:-$HERE/../../game/emu/bin/cave.bin}"
GAME="$HERE/../cores/nxengine/datafiles"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
[ -f "$GAME/Doukutsu.exe" ] || { echo "SKIPPED: no $GAME/Doukutsu.exe (clone cores/nxengine)"; exit 0; }
W=$(mktemp -d "${TMPDIR:-/tmp}/cavetest.XXXXXX")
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
run() {      # folder, frames, shots, [game folder]
    local d=$1 frames=$2 shots=$3; shift 3
    mkdir -p "$d/dump"
    [ -f "$d/ev" ] || : >"$d/ev"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=$frames \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$shots "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" "$@" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the player exited with an error ($d)"; exit 1; }
}

# the card: the original, and a mod in a folder with a dot in its name
R="$W/sd/roms/cave"
mkdir -p "$R/Cave Story" "$W/sd/config"
cp "$GAME/Doukutsu.exe" "$R/Cave Story/"
cp -r "$GAME/data" "$R/Cave Story/"
cp -r "$R/Cave Story" "$R/Test Mod 1.0"
# the mod: stage 76 (an ending scene) becomes a new map, e_Test (e_Malc's
# files under a name the original doesn't have), with a sheet NXEngine doesn't
# know ("Swede", as Cave Story 4E's stage 75); the opening jumps there
python3 -I - "$R/Test Mod 1.0" <<'PY'
import os, shutil, sys
g = sys.argv[1]
st = os.path.join(g, "data", "Stage")
for ext in ("pxm", "pxe", "tsc"):
    shutil.copy(os.path.join(st, "e_Malc." + ext), os.path.join(st, "e_Test." + ext))
exe = bytearray(open(os.path.join(g, "Doukutsu.exe"), "rb").read())
at = 0x937B0 + 76 * 200
assert exe[at + 32:at + 38] == b"e_Malc"
exe[at + 32:at + 64] = b"e_Test".ljust(32, b"\0")
exe[at + 100:at + 132] = b"Swede".ljust(32, b"\0")
open(os.path.join(g, "Doukutsu.exe"), "wb").write(exe)
def tsc(p, fn):
    d = open(p, "rb").read(); k = d[len(d) // 2]
    t = bytes(((b - k) & 255) if i != len(d) // 2 else b for i, b in enumerate(d))
    t = fn(t); k = t[len(t) // 2]
    open(p, "wb").write(bytes(((b + k) & 255) if i != len(t) // 2 else b for i, b in enumerate(t)))
def jump(t):
    o = b"#0500\r\n<KEY"
    assert t.count(o) == 1
    return t.replace(o, b"#0500\r\n<KEY<WAI0001<TRA0076:0100:0001:0001")
tsc(os.path.join(st, "Shelt.tsc"), jump)
PY
# and one whose opening goes straight into First Cave (stage 12, near
# its first critter), where the critters and bats must move: their AI registers
# itself from static constructors, and a link that left those out had every
# enemy standing still (the user, on the device, 2026-12-14)
cp -r "$R/Cave Story" "$R/First Cave Jump"
python3 -I - "$R/First Cave Jump/data/Stage/Start.tsc" <<'PY'
import sys
p = sys.argv[1]
d = open(p, "rb").read(); k = d[len(d) // 2]
t = bytes(((b - k) & 255) if i != len(d) // 2 else b for i, b in enumerate(d))
o = b"#0200\r\n<KEY"            # New game: straight in, no opening
assert t.count(o) == 1
t = t.replace(o, b"#0200\r\n<KEY<WAI0001<TRA0012:0091:0043:0011")
k = t[len(t) // 2]
open(p, "wb").write(bytes(((b + k) & 255) if i != len(t) // 2 else b for i, b in enumerate(t)))
PY

# B (Jump) taps: the intro skipped, New game, the opening's messages
press() { for f in "$@"; do printf '%d 1 290 1\n%d 1 290 0\n' "$f" $((f + 3)); done; }

# 1. the game list (no game named): the folders, B on the first (Cave Story);
#    then the intro, New game, the opening. HOME then Save state: no states.
d="$W/sd"
{ press 30 90 190 290 360 430 500 570
  printf '700 1 294 1\n704 1 294 0\n730 3 1 250\n732 3 1 128\n760 1 290 1\n763 1 290 0\n'; } | events "$d/ev"
run "$d" 800 25,460,790
cp "$d/log.txt" "$W/list_log.txt"
# 2. the mod, named on the command line: the opening jumps to its new map
d2="$W/mod"
mkdir -p "$d2/config" "$d2/roms"
ln -s "$R" "$d2/roms/cave"
press 60 160 260 330 400 470 540 610 | events "$d2/ev"
run "$d2" 1000 990 "$d2/roms/cave/Test Mod 1.0"
# 3. First Cave, from New game: a picture every 10 frames, the player still
d3="$W/cave"
mkdir -p "$d3/config" "$d3/roms"
ln -s "$R" "$d3/roms/cave"
press 60 160 | events "$d3/ev"
run "$d3" 700 300,310,320,330,340,350,360,370,380,390,400,410,420,430,440,450,460,470,480,490,500,510,520,530,540,550,560,570,580,590,600,610,620,630,640,650,660,670,680,690 "$d3/roms/cave/First Cave Jump"

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(run, n):
    d = open(f"{W}/{run}/dump/frame_{n:05d}.ppm", "rb").read()
    parts = d.split(b"\n", 3)
    return parts[3]
def bright(p):
    return sum(p[::97]) / len(p[::97])
log = open(f"{W}/list_log.txt").read()
check("loading " + W + "/sd/roms/cave/Cave Story\n" in log, "the game list: the folder Cave Story chosen")
lst = ppm("sd", 25)
check(bright(lst) > 0, "the list drawn")
check(os.path.isdir(f"{W}/sd/saves/cave/Cave Story"), "its own save folder: saves/cave/Cave Story/")
check(os.path.isfile(f"{W}/sd/saves/cave/Cave Story/settings.dat")
      and not os.path.exists(f"{W}/sd/roms/cave/Cave Story/settings.dat"),
      "NXEngine's settings.dat in the save folder, not the game's")
# the opening's room (the Shelter: walls top and bottom) at 460, where without
# the buttons there would be the intro (black above: 4) or the title (black
# above, the bright sky below: 13 and 142)
op = ppm("sd", 460)
top, bot = bright(op[:320 * 3 * 120]), bright(op[320 * 3 * 160:])
check(top > 25 and bot < 100, f"B: the intro skipped and New game started (the room: {top:.0f} above, {bot:.0f} below)")
check("Could not" not in log and "NOT saved" not in log, "Save state on a core without states: refused, nothing written")
check(not any(f.endswith(".st1") for f in os.listdir(f"{W}/sd/saves/cave")), "no state file")
mlog = open(f"{W}/mod/log.txt").read()
check("read data/Stage/e_Test.pxm from the game's folder" in mlog and
      "read data/Stage/e_Test.tsc from the game's folder" in mlog,
      "the mod's new map (stage table) read from its folder")
check("NPCset" not in mlog and "Could not load" not in mlog, "an NPC sheet NXEngine doesn't know: played")
check(os.path.isdir(f"{W}/mod/saves/cave/Test Mod 1.0"), "a folder name with a dot kept whole: saves/cave/Test Mod 1.0/")
import numpy as np
ns = list(range(500, 700, 10))     # well after the jump (about frame 300)
f = [np.frombuffer(ppm("cave", n), np.uint8).reshape(240, 320, 3).astype(int) for n in ns]
moving = sum(int((np.abs(f[i] - f[i + 1]).sum(2) > 0).any()) for i in range(len(f) - 1))
check(f[0].mean() > 15 and moving >= 10,
      f"First Cave: the enemies move (a change in {moving} of {len(f) - 1} pictures 10 frames apart; "
      "with their AI left out, none)")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
