#!/usr/bin/env bash
# The NES's two programs: nes.bin (QuickNES) hands a game it can't play to
# nes_fceumm.bin (FCEUmm), which goes back to nes.bin's list. In a fresh folder:
#   run 1: "a bandai.nes", the test ROM as mapper 16 (Bandai: QuickNES lacks it),
#          picked from nes.bin's list: FCEUmm plays it (white: the ROM runs); then
#          HOME, "Game list": nes.bin's list again (QuickNES), HOME quits
#   run 2: "test.nes" (MMC1) stays with QuickNES
#   run 3: "disk.fds" goes to FCEUmm without trying (no disksys.rom: it can't load)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/nesfallback.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/nes_test/make_rom.py" "$W/test.nes" >/dev/null
for n in 1 2 3; do mkdir -p "$W/$n/roms/nes" "$W/$n/bios"; done
python3 -I - "$W/test.nes" "$W/1/roms/nes/a bandai.nes" <<'PY'
import sys
d = bytearray(open(sys.argv[1], "rb").read())
d[6], d[7] = 0x02, 0x10                  # mapper 16, battery
open(sys.argv[2], "wb").write(d)
PY
cp "$W/test.nes" "$W/1/roms/nes/test.nes"
cp "$W/test.nes" "$W/2/roms/nes/test.nes"
cp "$W/test.nes" "$W/3/roms/nes/disk.fds"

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
B="1 290"; HOME="1 294"
press() { echo "$1 $2 1"; echo "$(($1 + 2)) $2 0"; }
down() { echo "$1 3 1 250"; echo "$(($1 + 2)) 3 1 128"; }
{ press 10 "$B"; press 150 "$HOME"; for i in 0 1 2 3 4 5; do down $((160 + i * 6)); done; down 196; press 200 "$B";
  press 260 "$HOME"; } | events "$W/ev.1"
{ press 10 "$B"; } | events "$W/ev.2"
{ press 10 "$B"; } | events "$W/ev.3"
for n in 1 2 3; do
    (cd "$W/$n" && RETRO_ROOT="$W/$n" RETRO_EV="$W/ev.$n" RETRO_FRAMES=300 RETRO_FB="$W/$n/fb" RETRO_DSP=/dev/null \
        RETRO_DUMP="$W/$n" RETRO_SHOTS=120,240 "$QEMU" -cpu arm926 -r 2.6.24 "$EMU/bin/nes.bin" 2>"$W/log.$n"
     echo "exit $?" >>"$W/log.$n") || true
done

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok   " if ok else "FAIL ") + what)
    bad += not ok
def log(n): return open(os.path.join(W, "log.%d" % n)).read()
def color(n, f):
    p = os.path.join(W, str(n), "frame_%05d.ppm" % f)
    if not os.path.exists(p): return None
    d = open(p, "rb").read()
    r, g, b = d[len(d) - 320 * 240 * 3 + (120 * 320 + 160) * 3:][:3]
    return "white" if min(r, g, b) > 200 else (r, g, b)
cores = [l.split("core ")[1].split()[0] for l in log(1).splitlines() if l.startswith("core ")]
check("nes_fceumm.bin: for" in log(1) and cores[:2] == ["QuickNES", "FCEUmm"],
      "a mapper QuickNES lacks goes to FCEUmm (%s)" % cores)
check(color(1, 120) == "white", "and FCEUmm plays it (%s)" % color(1, 120))
check(cores[2:] == ["QuickNES"] and "exit 0" in log(1),
      "its Game list is nes.bin's list again, HOME quits (%s; %s)" % (cores, log(1).splitlines()[-1]))
check("fceumm" not in log(2) and color(2, 120) == "white", "an MMC1 game stays with QuickNES")
check("nes_fceumm.bin: for" in log(3) and "loading" not in log(3).split("nes_fceumm.bin: for")[0].split("core QuickNES")[-1],
      "a .fds goes to FCEUmm without QuickNES trying")
print("ALL OK" if not bad else "FAILED: %d" % bad)
sys.exit(1 if bad else 0)
PY
