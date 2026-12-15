#!/usr/bin/env bash
# The system list with more rows than the screen holds (eight systems and
# Favorites: nine; seven fit): gb.bin --systems under qemu, in a folder laid out
# like the SD card, with stand-ins for the other systems' programs. Down to the
# last row: the list scrolls (the bar stays on the screen, the footer stays
# clear, the counter shows 9/9); up to the top again: it scrolls back. B on the
# last row (Super Nintendo: the systems are A to Z) writes its choice. Also: the
# table in retro.c is in A-to-Z order, and emu.gpe runs every system in it.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EMU="$HERE/../../game/emu"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/systest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
A="$W/sd/game/emu"
mkdir -p "$A/bin" "$W/sd/roms/gb" "$W/dump"
cp "$HERE/gb_test/test.gbc" "$W/sd/roms/gb/Caanoo test.gbc"
for s in nes gb gba snes sms md ps1 doom; do printf '#!/bin/sh\nexit 0\n' >"$A/bin/$s.bin"; chmod +x "$A/bin/$s.bin"; done
# a favorite: the Favorites row; where favorites.cfg was before config/ (2026-12-13):
# the program moves it there
echo "gb/Caanoo test.gbc" >"$A/favorites.cfg"

python3 -I - "$W/ev" <<'PY'
import struct, sys
ev = []
def press(f, code): ev.extend([(f, 1, code, 1), (f + 2, 1, code, 0)])
def stick(f, v): ev.extend([(f, 3, 1, v), (f + 2, 3, 1, 128)])
for i in range(8): stick(10 + i * 6, 250)      # down, 8 times: to row 9 (frame 58)
for i in range(8): stick(70 + i * 6, 30)       # up, 8 times: to row 1 (frame 118)
for i in range(8): stick(130 + i * 6, 250)     # down again (frame 178)
press(190, 290)                                # B: Super Nintendo
open(sys.argv[1], "wb").write(b"".join(struct.pack("<iiHHi", f, 0, t, c, v) for f, t, c, v in sorted(ev)))
PY
(cd "$A" && RETRO_ROOT="$W/sd" RETRO_EV="$W/ev" RETRO_FRAMES=220 RETRO_FB="$W/fb" RETRO_DSP=/dev/null RETRO_DUMP="$W/dump" \
    RETRO_SHOTS=5,60,120 "$QEMU" -cpu arm926 -r 2.6.24 "$EMU/bin/gb.bin" --systems "$W/choice" 2>"$W/log") || true

python3 -I - "$W" "$HERE/../frontend/retro.c" "$HERE/../../game/emu/emu.gpe" <<'PY'
import sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def frame(f): return open(f"{W}/dump/frame_{f:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def px(d, x, y): o = (y * 320 + x) * 3; return tuple(d[o:o + 3])
BAR = (0x3f, 0x5c, 0x28)
def bar_rows(d):                     # the rows (0-6) the highlight bar covers, by its left edge
    return [r for r in range(8) if px(d, 6, 36 + r * 26 + 2) == BAR]
def footer_clean(d, ref):            # the footer's left part as on the first screen: nothing over it
    return all(px(d, x, y) == px(ref, x, y) for x in range(150, 250) for y in range(210, 240))
first, last, back = frame(5), frame(60), frame(120)
check(bar_rows(first) == [0], "the first screen: the bar on row 1 (%s)" % bar_rows(first))
check(bar_rows(last) == [6], "down to the 9th row: the bar on the last row shown, 7 (%s)" % bar_rows(last))
check(all(px(last, x, 216) != BAR for x in range(4, 316)), "the bar stays above the footer")
check(all(px(last, x, 36 + dy) == px(first, x, 88 + dy) for x in range(12, 316) for dy in range(-2, 20)),
      "the list scrolled by two: the top row shows what was the third")
check(any(px(last, x, y) != px(first, x, y) for x in range(290, 316) for y in range(217, 226)),
      "the counter (9/9) at the footer's right")
check(bar_rows(back) == [0] and all(px(back, x, y) == px(first, x, y) for x in range(4, 316) for y in range(30, 205)),
      "back up to the top: the same screen as at the start")
choice = open(f"{W}/choice").read().strip() if __import__("os").path.exists(f"{W}/choice") else ""
check(choice.startswith("snes"), "B on the last row chose Super Nintendo, last A to Z (%r)" % choice[:40])
# the launcher runs only the systems it knows: one missing there quits to the
# Caanoo's menu with no log (Doom, 2026-12-13)
import re
src, gpe = open(sys.argv[2]).read(), open(sys.argv[3]).read()
ids = re.findall(r'^\s*\{"(\w+)", "[^"]+", "[^"]*"\},', src.split("systems[] = {", 1)[1].split("};", 1)[0], re.M)
names = re.findall(r'^\s*\{"\w+", "([^"]+)", "[^"]*"\},', src.split("systems[] = {", 1)[1].split("};", 1)[0], re.M)
check(names == sorted(names, key=str.lower), "the systems are A to Z (%s)" % names)
known = re.search(r'case "\$sys" in ([\w|]+)\)', gpe).group(1).split("|")
check(ids and set(ids) <= set(known), "emu.gpe runs every system in retro.c's list (%s; it knows %s)" % (ids, known))
print("ALL OK" if not bad else "FAILED: %d" % bad)
sys.exit(1 if bad else 0)
PY
