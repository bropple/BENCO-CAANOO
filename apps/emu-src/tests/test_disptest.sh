#!/usr/bin/env bash
# The display test's pure parts on the PC (-DFAKE: no hardware): it must run its
# checks and all five steps, and its pictures must be right: the software Fit
# (step 1) 320x213 under a 13-row caption, the 1:1 (step 5) the test picture
# itself, the YUV picture close to it (the table conversion too), step 6's overlays. KEEP=1 keeps the folder (the .ppm files).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W=$(mktemp -d "${TMPDIR:-/tmp}/disptest.XXXXXX")
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
gcc -O2 -Wall -Wextra -DFAKE -o "$W/disptest" "$HERE/disptest.c"
(cd "$W" && ./disptest >log.txt)
python3 -I - "$W" <<'PY'
import sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what); bad += not ok
def ppm(name):
    d = open(f"{W}/{name}", "rb").read()
    parts = d.split(b"\n", 3)
    w, h = map(int, parts[1].split()); return w, h, parts[3]
def px(img, x, y):
    w, h, d = img; o = (y * w + x) * 3; return tuple(d[o:o + 3])
log = open(f"{W}/log.txt").read()
check("STOP" not in log and log.count("step ") == 6 and "BUG" not in log, "the checks pass and all six steps run (fake hardware)")
check("reads back linear at offset 4160 (linear)" in log, "the window test finds the fake memory linear")
check("Y rows read back from the window: 0 of 160 differ" in log, "the Y plane lands in the window")
import re
m = re.search(r"largest difference (\d+)", log)
check(m and int(m.group(1)) <= 2, f"YUV with tables matches the plain conversion (largest difference {m and m.group(1)})")
check("320x240, HSCALE 100005fe VSCALE 10000552, under layer 1 (black see-through)" in log,
      "step 6: the video layer under layer 1")
check("(0,13) 320x213, HSCALE 100005fe VSCALE 10000600" in log, "hardware Fit: bilinear, (239<<11)/319 = 0x5fe, (159<<11)/212 = 0x600")
s1, s5, yuv = ppm("step1.ppm"), ppm("step5.ppm"), ppm("yuv.ppm")
WHITE = (248, 252, 248)   # RGB565 white on the screen: green has 6 bits
check(px(s1, 0, 12) == (0, 0, 0) and px(s1, 0, 13) == WHITE and px(s1, 0, 225) == WHITE
      and px(s1, 0, 226) == (0, 0, 0), "step 1: the picture fills rows 13-225 (Fit), its white frame at the edges")
check(px(s1, 20, 30) == WHITE and px(s1, 300, 30) == (0, 0, 0), "step 1: color bars, white left, black right")
check(px(s5, 40, 40) == WHITE and px(s5, 40 + 165, 40 + 10) == (248, 0, 0), "step 5: 1:1 at (40,40), red bar")
check(any(px(s1, x, y) == (0x78, 0xb9, 0x46) for y in range(12) for x in range(60)), "the caption, in the frontend's green")
# YUV round trip: the bars (flat color) within a few steps
def near(a, b, t): return all(abs(p - q) <= t for p, q in zip(a, b))
check(near(px(yuv, 15, 10), (248, 248, 248), 6) and near(px(yuv, 165, 10), (248, 0, 0), 8)
      and near(px(yuv, 195, 10), (0, 0, 248), 8), "YUV: flat colors come back (white, red, blue)")
edge, inside = px(yuv, 8, 80), px(yuv, 7, 80)   # x 6-8 red (x 0 is the white frame); x 8 shares its color with x 9 (green)
check(not near(edge, (248, 0, 0), 30) and near(inside, (248, 0, 0), 30),
      f"YUV: 3-pixel red/green stripes bleed at the edges (4:2:0 color): {edge}, inside {inside}")
s6 = ppm("step6.ppm")
check(px(s6, 1, 20) == (1, 1, 1) and any(px(s6, x, y) == (0x78, 0xb9, 0x46) for y in range(14, 26) for x in range(40))
      and any(px(s6, x, y) == (248, 252, 248) for y in range(228, 240) for x in range(80))
      and px(s6, 200, 120) == (0, 0, 0), "step 6: FPS box near-black (not see-through), its text, the message, black elsewhere")
sys.exit(1 if bad else 0)
PY
echo "ALL OK"
