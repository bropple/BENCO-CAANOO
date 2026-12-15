#!/usr/bin/env bash
# L and R in a game list: a press pages once (11 rows); held, they keep paging
# as the stick repeats (after 15 frames, then every 4). 60 games, "Game 00" to
# "Game 59", in a fresh folder:
#   run 1: R held 24 frames (pages at frames 1, 19 and 23): row 33; B starts it
#   run 2: R held 24 frames, then L pressed once: row 22
#   run 3: R held 80 frames: stops at the last game, 59
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/pagetest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
# each run in its own folder: the list starts at the game last started
for n in 1 2 3; do
    mkdir -p "$W/$n/roms/gb"
    for i in $(seq -w 0 59); do cp "$HERE/gb_test/test.gbc" "$W/$n/roms/gb/Game $i.gbc"; done
done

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
B="1 290"; L="1 292"; R="1 293"
hold() { echo "$1 $3 1"; echo "$(($1 + $2)) $3 0"; }   # frame, frames held, key
{ hold 10 24 "$R"; hold 50 2 "$B"; } | events "$W/ev.1"
{ hold 10 24 "$R"; hold 45 2 "$L"; hold 60 2 "$B"; } | events "$W/ev.2"
{ hold 10 80 "$R"; hold 100 2 "$B"; } | events "$W/ev.3"
for n in 1 2 3; do
    (cd "$W/$n" && RETRO_ROOT="$W/$n" RETRO_EV="$W/ev.$n" RETRO_FRAMES=160 RETRO_FB="$W/$n/fb" RETRO_DSP=/dev/null \
        "$QEMU" -cpu arm926 -r 2.6.24 "$EMU/bin/gb.bin" 2>"$W/log.$n") || true
done

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok   " if ok else "FAIL ") + what)
    bad += not ok
def started(n):
    for l in open(os.path.join(W, "log.%d" % n)):
        if "loading " in l: return l.rsplit("/", 1)[1].strip()
    return None
check(started(1) == "Game 33.gbc", "R held pages on: 1, then 2 repeats (%s)" % started(1))
check(started(2) == "Game 22.gbc", "L pages back (%s)" % started(2))
check(started(3) == "Game 59.gbc", "held long, it stops at the last game (%s)" % started(3))
print("ALL OK" if not bad else "FAILED: %d" % bad)
sys.exit(1 if bad else 0)
PY
