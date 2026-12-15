#!/usr/bin/env bash
# Run the NES and Game Boy emulators (apps/game/emu/bin/nes.bin, gb.bin) under qemu
# on our own test programs (tests/nes_test, tests/gb_test), with scripted
# buttons, and check the screen sizes, the buttons and turbo, the sound, and the
# battery save (written on quitting, read back on the next start). Works in a
# fresh folder (prints its path). The menus are the GBA emulator's (test_gba.sh).
#   tests/test_nes_gb.sh [nes|gb]...      (both by default)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/nesgbtest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
SYSTEMS=("$@"); [ ${#SYSTEMS[@]} -gt 0 ] || SYSTEMS=(nes gb)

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
run() {      # system, folder, frames, shots, settings
    local sys=$1 d=$2 frames=$3 shots=$4 rom
    rom=$(basename "$ROM")
    mkdir -p "$d/roms/$sys" "$d/dump"
    cp "$ROM" "$d/roms/$sys/"
    mkdir -p "$d/config"
    printf '%b' "$5" >"$d/config/settings_$sys.cfg"
    [ -f "$d/ev" ] || : >"$d/ev"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=$frames \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$shots "$QEMU" -cpu arm926 -r 2.6.24 \
        "$HERE/../../game/emu/bin/$sys.bin" "$d/roms/$sys/$rom" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the emulator exited with an error ($d)"; exit 1; }
}

bad=0
for sys in "${SYSTEMS[@]}"; do
    case $sys in
        nes) ROM="$HERE/nes_test/test.nes"; python3 -I "$HERE/nes_test/make_rom.py" "$ROM" >/dev/null;;
        gb)  ROM="$HERE/gb_test/test.gbc";  python3 -I "$HERE/gb_test/make_rom.py" "$ROM" >/dev/null;;
        *) echo "unknown system $sys"; exit 2;;
    esac
    S="$W/$sys"
    # 1. the default size: Caanoo B, Y, HELP I, stick up, then A (Turbo A), then quit
    mkdir -p "$S/play"
    events "$S/play/ev" <<'EV'
110 1 290 1
130 1 290 0
140 1 289 1
160 1 289 0
170 1 296 1
190 1 296 0
200 3 1 30
220 3 1 128
224 1 288 1
250 1 288 0
EV
    run $sys "$S/play" 260 100,120,150,180,210,236,237,238,239,240,241,242,243,244,245 ""
    # 2. again, with the save the first run left
    mkdir -p "$S/again/saves"
    cp -r "$S/play/saves/$sys" "$S/again/saves/" 2>/dev/null || true
    run $sys "$S/again" 60 50 ""
    # 3-5. each size
    run $sys "$S/s0" 60 50 "scale=0\n"
    run $sys "$S/s1" 60 50 "scale=1\n"
    run $sys "$S/s2" 60 50 "scale=2\n"

    python3 -I - "$S" "$sys" <<'PY' || bad=$((bad + 1))
import os, sys
S, system = sys.argv[1], sys.argv[2]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + f"{system}: " + what)
    bad += not ok
def ppm(run, n):
    return open(f"{S}/{run}/dump/frame_{n:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def px(img, x, y):
    o = (y * 320 + x) * 3
    return tuple(img[o:o + 3])
def name(c):                      # the color a pixel is closest to, by kind
    r, g, b = c
    hi, lo = 140, 110
    if min(c) > 170: return "white"
    if max(c) < 24: return "black"
    if r > hi and g < lo and b < lo: return "red"
    if g > hi and r < lo and b < lo + 20: return "green"
    if b > hi and r < lo and g < lo: return "blue"
    if r > hi and g > hi and b < lo: return "yellow"
    if g > hi and b > hi and r < lo: return "cyan"
    return f"other{c}"
def extent(img):                  # the picture's box: x and y of its non-black pixels
    xs = [x for x in range(320) if name(px(img, x, 120)) != "black"]
    ys = [y for y in range(240) if name(px(img, 160, y)) != "black"]
    return (xs[0], xs[-1] + 1, ys[0], ys[-1] + 1) if xs and ys else None

f = {n: name(px(ppm("play", n), 160, 120)) for n in (100, 120, 150, 180, 210)}
check(f[100] == "white", f"white with nothing held, no save yet ({f[100]})")
check(f[120] == "red", f"Caanoo B is A (red: {f[120]})")
check(f[150] == "green", f"Caanoo Y is B (green: {f[150]})")
check(f[180] == "blue", f"HELP I is Start (blue: {f[180]})")
check(f[210] == "yellow", f"stick up is Up (yellow: {f[210]})")
t = [name(px(ppm("play", n), 160, 120)) for n in range(236, 246)]
check(set(t) == {"red", "white"} and t.count("red") < len(t) - 1,
      f"Caanoo A is Turbo A: A pressed and let go by itself ({' '.join(x[0] for x in t)})")

log = open(f"{S}/play/log.txt").read()
fps = float(log.split(" fps,")[0].rsplit(" ", 1)[1])
secs = os.path.getsize(f"{S}/play/snd") / 4 / 22050
check(abs(secs - 260 / fps) < 0.05, f"sound length {secs:.3f} s for 260 frames at {fps} fps")
d = open(f"{S}/play/snd", "rb").read()
check(len(set(d[22050 * 4:22050 * 4 + 4000])) > 4, "a tone, not silence")
srm = f"{S}/play/saves/{system}/test.srm"
check(os.path.exists(srm) and open(srm, "rb").read()[:4] == b"BENC" and log.rstrip().endswith("quit"),
      "the battery save written on quitting, with the program's marker")
a = name(px(ppm("again", 50), 160, 120))
check(a == "cyan", f"the next start read it back (cyan: {a})")

want = {"nes": [(256, 224), (292, 224), (320, 240)], "gb": [(160, 144), (264, 240), (320, 240)]}[system]
for i, (ww, wh) in enumerate(want):
    e = extent(ppm(f"s{i}", 50))
    got = (e[1] - e[0], e[3] - e[2]) if e else None
    centered = e and abs(e[0] - (320 - e[1])) <= 4 and abs(e[2] - (240 - e[3])) <= 1
    check(got == (ww, wh) and centered, f"size {i}: {ww}x{wh} in the middle (got {got}, box {e})")
sys.exit(1 if bad else 0)
PY
done
echo "$([ $bad = 0 ] && echo "ALL OK" || echo "$bad FAILED")"
exit $((bad > 0))
