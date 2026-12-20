#!/usr/bin/env bash
# The wipes (2026-12-20, from the RG34XXSP's emu): a step into a screen slides
# it in from the right, a step back from the left. Under qemu with the Game Boy
# emulator, each step dumped (RETRO_FX_DUMP). Runs:
#   sys:  the system list, B on Game Boy: its picture kept in RETRO_PIC
#   in:   the game list started as emu.gpe does after that (RETRO_SLIDE=1):
#         mid-way, the system list's right part on the left, the list's left
#         part on the right; then HELP I: Settings slides in, Y: back (11 steps each)
#   out:  Y on the game list keeps its picture; the system list started with
#         RETRO_SLIDE=-1 slides in from the left over it
#   off:  Menu effects off (RETRO_FX=0): no steps, no picture kept
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/slidetest.XXXXXX")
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
tap() { printf '%d 1 %d 1\n%d 1 %d 0\n' "$2" "$1" $(($2 + 2)) "$1"; }   # code, frame
B=290; Y=289; H1=296
D="$W/sd"
mkdir -p "$D/roms/gb" "$D/game/emu/bin"
for g in Alpha Bravo Charlie; do cp "$HERE/gb_test/test.gbc" "$D/roms/gb/$g.gbc"; done
ln -s "$EMU/bin/gb.bin" "$D/game/emu/bin/gb.bin"
run() {      # name, frames, shots, then VAR=value... -- the program's arguments
    local n=$1 frames=$2 shots=$3; shift 3
    local vars=()
    while [ "$1" != "--" ]; do vars+=("$1"); shift; done; shift
    mkdir -p "$W/$n.fx" "$W/$n.dump"
    (cd "$D/game/emu" && env RETRO_ROOT="$D" RETRO_FB="$W/fb" RETRO_EV="$W/$n.ev" RETRO_DSP=/dev/null RETRO_FRAMES=$frames \
        RETRO_DUMP="$W/$n.dump" RETRO_SHOTS=$shots RETRO_FX_DUMP="$W/$n.fx" "${vars[@]}" \
        "$QEMU" -cpu arm926 -r 2.6.24 bin/gb.bin "$@" 2>"$W/$n.log") || [ $? = 3 ] ||   # 3: back to the systems
        { cat "$W/$n.log"; echo "FAIL: $n exited with an error"; exit 1; }
}
tap $B 20 | events "$W/sys.ev"
run sys 40 15 RETRO_PIC="$W/pic" -- --systems "$W/choice"
cp "$W/pic" "$W/pic.sys"
{ tap $H1 30; tap $Y 50; tap $Y 70; } | events "$W/in.ev"
run in 90 20 RETRO_PIC="$W/pic" RETRO_SLIDE=1 --
cp "$W/pic" "$W/pic.list"
: | events "$W/out.ev"
run out 20 15 RETRO_PIC="$W/pic" RETRO_SLIDE=-1 -- --systems "$W/choice2"
rm -f "$W/pic"
tap $Y 20 | events "$W/off.ev"
run off 30 15 RETRO_PIC="$W/pic" RETRO_SLIDE=1 RETRO_FX=0 --

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(p):
    d = open(p, "rb").read()
    parts = d.split(b"\n", 3)
    return parts[3]
def rgb_of_kept(p):
    b = open(p, "rb").read()
    out = bytearray(len(b))
    out[0::3], out[1::3], out[2::3] = b[2::3], b[1::3], b[0::3]
    return bytes(out)
def cols(img, x0, x1):                        # columns [x0, x1) of every row
    return b"".join(img[(y * 320 + x0) * 3:(y * 320 + x1) * 3] for y in range(240))
def off(i): return int((1 - (1 - i / 12) ** 3) * 320 + 0.5)
sys_pic, list_pic = rgb_of_kept(f"{W}/pic.sys"), rgb_of_kept(f"{W}/pic.list")
check(sys_pic == ppm(f"{W}/sys.dump/frame_00015.ppm"), "B on a system: the system list's picture kept in RETRO_PIC")
fx = sorted(os.listdir(f"{W}/in.fx"))
check(len(fx) == 11 * 3, f"in: 11 steps sliding in, 11 to Settings, 11 back ({len(fx)})")
new = ppm(f"{W}/in.dump/frame_00020.ppm")
mid, o = ppm(f"{W}/in.fx/{fx[5]}"), off(6)
check(cols(mid, 0, 320 - o) == cols(sys_pic, o, 320) and cols(mid, 320 - o, 320) == cols(new, 0, o),
      f"in, step 6: the system list going left, the game list coming from the right ({o} px)")
s_mid = ppm(f"{W}/in.fx/{fx[11 + 5]}")
check(cols(s_mid, 0, 320 - o) == cols(new, o, 320), "HELP I: Settings slides in over the list")
b_mid = ppm(f"{W}/in.fx/{fx[22 + 5]}")
check(cols(b_mid, 0, o) == cols(new, 320 - o, 320), "Y: the list slides back in from the left")
check(list_pic == new, "Y on the game list: its picture kept")
fx = sorted(os.listdir(f"{W}/out.fx"))
back, mid = ppm(f"{W}/out.dump/frame_00015.ppm"), ppm(f"{W}/out.fx/{sorted(os.listdir(f'{W}/out.fx'))[5]}")
check(len(fx) == 11 and cols(mid, 0, o) == cols(back, 320 - o, 320) and cols(mid, o, 320) == cols(list_pic, 0, 320 - o),
      "out: the system list comes back from the left over the game list")
check(not os.listdir(f"{W}/off.fx") and not os.path.exists(f"{W}/pic"), "Menu effects off: no wipe, no picture kept")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
