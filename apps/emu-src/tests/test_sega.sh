#!/usr/bin/env bash
# Run the Sega emulators (apps/game/emu/bin/md.bin, sms.bin: PicoDrive) under qemu
# on our own test programs (tests/md_test, tests/sms_test), with scripted
# buttons, and check the screen sizes, the buttons, the sound, and the battery
# save (written on quitting, read back on the next start). Works in a fresh
# folder (prints its path). The menus are the GBA emulator's (test_gba.sh).
#   tests/test_sega.sh [md|sms]...      (both by default)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/segatest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
SYSTEMS=("$@"); [ ${#SYSTEMS[@]} -gt 0 ] || SYSTEMS=(md sms)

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
        md)  ROM="$HERE/md_test/test.md";   python3 -I "$HERE/md_test/make_rom.py" "$ROM" >/dev/null;;
        sms) ROM="$HERE/sms_test/test.sms"; python3 -I "$HERE/sms_test/make_rom.py" "$ROM" >/dev/null;;
        *) echo "unknown system $sys"; exit 2;;
    esac
    S="$W/$sys"
    # 1. the default size, a button every 30 frames (what each is: the check below)
    mkdir -p "$S/play"
    if [ $sys = md ]; then   # A, Y, B, HELP I, stick up: the Genesis's A, B, C, Start, Up
        events "$S/play/ev" <<'EV'
110 1 288 1
130 1 288 0
140 1 289 1
160 1 289 0
170 1 290 1
190 1 290 0
200 1 296 1
220 1 296 0
230 3 1 30
250 3 1 128
EV
    else                     # Y, B, stick up, HELP I (Pause: stays blue), then A
        events "$S/play/ev" <<'EV'
110 1 289 1
130 1 289 0
140 1 290 1
160 1 290 0
170 3 1 30
190 3 1 128
200 1 296 1
220 1 296 0
230 1 288 1
250 1 288 0
EV
    fi
    run $sys "$S/play" 260 100,120,150,180,210,225,240 ""
    # 2. again, with the save the first run left
    mkdir -p "$S/again/saves"
    cp -r "$S/play/saves/$sys" "$S/again/saves/" 2>/dev/null || true
    run $sys "$S/again" 60 50 ""
    # 3-5. each size
    run $sys "$S/s0" 60 50 "scale=0\n"
    run $sys "$S/s1" 60 50 "scale=1\n"
    run $sys "$S/s2" 60 50 "scale=2\n"
    # 6. a save state round trip: state 1 saved from the HOME menu in a first run
    # (no battery save yet: the program's idle color, in its RAM or a register,
    # is white), then loaded in a second run that starts cyan (the battery save
    # is there now): white again means the state brought back the CPU and RAM
    mkdir -p "$S/st"
    events "$S/st/ev" <<'EV'
60 1 294 1
64 1 294 0
72 3 1 250
74 3 1 128
80 1 290 1
82 1 290 0
120 1 294 1
EV
    run $sys "$S/st" 300 100 ""
    mkdir -p "$S/ld/saves"
    cp -r "$S/st/saves/$sys" "$S/ld/saves/"
    events "$S/ld/ev" <<'EV'
60 1 294 1
64 1 294 0
72 3 1 250
74 3 1 128
78 3 1 250
80 3 1 128
86 1 290 1
88 1 290 0
94 1 290 1
96 1 290 0
EV
    run $sys "$S/ld" 160 50,150 ""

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
    if r > hi and b > hi and g < lo: return "magenta"
    return f"other{c}"
def extent(img):                  # the picture's box: x and y of its non-black pixels
    xs = [x for x in range(320) if name(px(img, x, 120)) != "black"]
    ys = [y for y in range(240) if name(px(img, 160, y)) != "black"]
    return (xs[0], xs[-1] + 1, ys[0], ys[-1] + 1) if xs and ys else None

f = {n: name(px(ppm("play", n), 160, 120)) for n in (100, 120, 150, 180, 210, 225, 240)}
check(f[100] != "magenta" or system != "sms", "INI, INIR read video memory back right (not magenta)")
check(f[100] == "white", f"white with nothing held, no save yet ({f[100]})")
if system == "md":
    want_play = ((120, "red", "Caanoo A is A"), (150, "green", "Caanoo Y is B"),
                 (180, "magenta", "Caanoo B is C"), (210, "blue", "HELP I is Start"),
                 (240, "yellow", "stick up is Up"))
else:
    want_play = ((120, "red", "Caanoo Y is button 1"), (150, "green", "Caanoo B is button 2"),
                 (180, "yellow", "stick up is Up"), (210, "blue", "HELP I is Pause"),
                 (225, "blue", "Pause stays (the program's flag, set by the interrupt)"),
                 (240, "red", "Caanoo A is button 1 too"))
for n, color, what in want_play:
    check(f[n] == color, f"{what} ({color}: {f[n]})")

log = open(f"{S}/play/log.txt").read()
fps = float(log.split(" fps,")[0].rsplit(" ", 1)[1])
secs = os.path.getsize(f"{S}/play/snd") / 4 / 22050
check(abs(secs - 260 / fps) < 0.05, f"sound length {secs:.3f} s for 260 frames at {fps} fps")
d = open(f"{S}/play/snd", "rb").read()
check(len(set(d[22050 * 4:22050 * 4 + 4000])) > 4, "a tone, not silence")
srm = f"{S}/play/saves/{system}/test.srm"
# the Genesis's SRAM is on the odd bytes, and PicoDrive saves it as the cartridge has it
marker = (open(srm, "rb").read()[1:8:2] if system == "md" else open(srm, "rb").read()[:4]) if os.path.exists(srm) else b""
check(marker == b"BENC" and log.rstrip().endswith("quit"),
      "the battery save written on quitting, with the program's marker")
a = name(px(ppm("again", 50), 160, 120))
check(a == "cyan", f"the next start read it back (cyan: {a})")

want = {"md": [(320, 224), (320, 224), (320, 240)], "sms": [(256, 192), (320, 240), (320, 240)]}[system]
for i, (ww, wh) in enumerate(want):
    e = extent(ppm(f"s{i}", 50))
    got = (e[1] - e[0], e[3] - e[2]) if e else None
    centered = e and abs(e[0] - (320 - e[1])) <= 4 and abs(e[2] - (240 - e[3])) <= 1
    check(got == (ww, wh) and centered, f"size {i}: {ww}x{wh} in the middle (got {got}, box {e})")
st = f"{S}/st/saves/{system}/test.st1"
check(os.path.exists(st) and os.path.getsize(st) > 1000,
      f"state 1 saved from the menu ({os.path.getsize(st) if os.path.exists(st) else 0} bytes)")
b, a = name(px(ppm("ld", 50), 160, 120)), name(px(ppm("ld", 150), 160, 120))
check((b, a) == ("cyan", "white"),
      f"state 1 loaded: from cyan back to the state's white ({b} -> {a})")
sys.exit(1 if bad else 0)
PY
done
echo "$([ $bad = 0 ] && echo "ALL OK" || echo "$bad FAILED")"
exit $((bad > 0))
