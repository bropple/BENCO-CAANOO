#!/usr/bin/env bash
# The 16-bit screen (retro.c, fb16_on; 2026-12-13): the same runs drawn to a
# 24-bit screen and to a 16-bit one (RETRO_FB16=1: the test's file screen laid
# out as the Caanoo's would be), compared frame by frame. The game's picture
# must be identical sharp (every core draws RGB565, and the dump expands it as
# the 24-bit paths do), within one 565 step smoothed (the 16-bit blend drops
# each field's low bit), and the menus within one 565 step (their colors are
# 24-bit, kept to 16). GBA (240x160: 1:1, Fit, Full) and SNES (256x224: 1:1,
# 8:7, Full), each sharp and smoothed, plus the HOME menu over the game.
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APPBIN="$HERE/../../game/emu/bin"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
bash "$HERE/gba_test/build.sh" >/dev/null
python3 -I "$HERE/snes_test/make_rom.py" "$HERE/snes_test/test.sfc" >/dev/null
W=$(mktemp -d "${TMPDIR:-/tmp}/fb16test.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"

# HOME at frame 100 (the menu over the game), shots in play and in the menu
python3 -I -c '
import struct, sys
ev = [(100, 1, 294, 1), (104, 1, 294, 0)]
open(sys.argv[1], "wb").write(b"".join(struct.pack("<iiHHi", f, 0, t, c, v) for f, t, c, v in ev))' "$W/ev"

run() {      # system, rom, scale, smooth, bits (24/16)
    local sys=$1 rom=$2 scale=$3 smooth=$4 bits=$5
    local d="$W/$sys-$scale-$smooth-$bits"
    mkdir -p "$d/roms/$sys" "$d/dump" "$d/config"
    cp "$rom" "$d/roms/$sys/"
    printf 'scale=%s\nsmooth=%s\n' "$scale" "$smooth" >"$d/config/settings_$sys.cfg"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$W/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=130 \
        RETRO_FB16=$([ "$bits" = 16 ] && echo 1 || echo 0) RETRO_DUMP="$d/dump" RETRO_SHOTS=60,90,125 \
        "$QEMU" -cpu arm926 -r 2.6.24 "$APPBIN/$sys.bin" "$d/roms/$sys/$(basename "$rom")" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: $sys exited with an error ($d)"; exit 1; }
}
for scale in 0 1 2; do
    for smooth in 0 1; do
        for bits in 24 16; do
            run gba "$HERE/gba_test/test.gba" $scale $smooth $bits &
            run snes "$HERE/snes_test/test.sfc" $scale $smooth $bits &
        done
        wait
    done
done

python3 -I - "$W" <<'EOF'
import sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(d, f):
    b = open(f"{W}/{d}/dump/frame_{f:05d}.ppm", "rb").read()
    return b[b.index(b"255\n") + 4:]
for sys_ in ("gba", "snes"):
    for scale in (0, 1, 2):
        for smooth in (0, 1):
            a, b = f"{sys_}-{scale}-{smooth}-24", f"{sys_}-{scale}-{smooth}-16"
            check("screen: 16-bit (test)" in open(f"{W}/{b}/log.txt").read()
                  and "screen: 16-bit" not in open(f"{W}/{a}/log.txt").read(), f"{b}: drawn 16-bit, {a} not")
            for f in (60, 90):
                p, q = ppm(a, f), ppm(b, f)
                diff = max(abs(x - y) for x, y in zip(p, q))
                lit = sum(1 for x in p if x)
                if smooth:
                    check(lit > 1000 and diff <= 8, f"{b} frame {f}: within one step of 24-bit (max {diff})")
                else:
                    check(lit > 1000 and p == q, f"{b} frame {f}: the same picture as 24-bit (max {diff})")
            p, q = ppm(a, 125), ppm(b, 125)
            diff = max(abs(x - y) for x, y in zip(p, q))
            check(sum(1 for x in p if x) > 1000 and diff <= 8, f"{b}: the HOME menu over the game within one step (max {diff})")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
EOF
