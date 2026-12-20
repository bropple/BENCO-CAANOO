#!/usr/bin/env bash
# Per-game settings (saves/<system>/<game>.cfg) under qemu, with the Game Boy
# emulator and our test program (tests/gb_test) under two names. The global
# Screen size is Fit (266x240 for 160x144). In a game's Settings, "Settings for"
# set to This game, then Screen size to Full: the game's file has it, the global
# file doesn't; the game starts Full next time; the other game stays Fit; and
# "Settings for" back to All games removes the file and brings Fit back.
# Works in a fresh folder (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d "${TMPDIR:-/tmp}/proftest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"
python3 -I "$HERE/gb_test/make_rom.py" "$HERE/gb_test/test.gbc" >/dev/null
mkdir -p "$W/roms/gb"
cp "$HERE/gb_test/test.gbc" "$W/roms/gb/one.gbc"
cp "$HERE/gb_test/test.gbc" "$W/roms/gb/two.gbc"
mkdir -p "$W/config"
printf 'scale=1\n' >"$W/config/settings_gb.cfg"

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
run() {      # name, game, frames, shots (events in $W/<name>.ev, if any)
    mkdir -p "$W/dump_$1"
    [ -f "$W/$1.ev" ] || : >"$W/$1.ev"
    (cd "$W" && RETRO_ROOT="$W" RETRO_FB="$W/fb" RETRO_EV="$W/$1.ev" RETRO_DSP=/dev/null RETRO_FRAMES=$3 \
        RETRO_DUMP="$W/dump_$1" RETRO_SHOTS=$4 "$QEMU" -cpu arm926 -r 2.6.24 \
        "$HERE/../../game/emu/bin/gb.bin" "$W/roms/gb/$2" 2>"$W/$1.log") || {
        cat "$W/$1.log"; echo "FAIL: the emulator exited with an error"; exit 1; }
    cp "$W/config/settings_gb.cfg" "$W/$1.global.cfg"      # both files as this run left them
    if [ -f "$W/saves/gb/one.cfg" ]; then cp "$W/saves/gb/one.cfg" "$W/$1.own.cfg"; fi
}
# HOME, down 5 to Settings (past Photos), B (it opens on Screen size); up to "Settings for",
# B (This game); down to Screen size, B (Fit -> Full); Y out of Settings, Y out
# of the menu; HOME held: quit
MENU='60 1 294 1
64 1 294 0
70 3 1 250
72 3 1 128
76 3 1 250
78 3 1 128
82 3 1 250
84 3 1 128
88 3 1 250
90 3 1 128
92 3 1 250
94 3 1 128
96 1 290 1
98 1 290 0'
events "$W/a.ev" <<<"$MENU
102 3 1 30
103 3 1 128
106 1 290 1
108 1 290 0
112 3 1 250
114 3 1 128
120 1 290 1
122 1 290 0
128 1 289 1
130 1 289 0
136 1 289 1
138 1 289 0
200 1 294 1"
run a one.gbc 400 50,180
run b one.gbc 60 50                 # its own settings: Full
run c two.gbc 60 50                 # the other game: the global Fit
# up, B on "Settings for" again: All games
events "$W/d.ev" <<<"$MENU
102 3 1 30
103 3 1 128
106 1 290 1
108 1 290 0
128 1 289 1
130 1 289 0
136 1 289 1
138 1 289 0"
run d one.gbc 180 50,170
# CPU speed: 740 came in between 700 and 780 (2026-12-13) and the key became
# "cpu"; an old "clock=4" (780) becomes 740, to be safe; "clock=3" stays 700
printf 'scale=1\nclock=4\n' >"$W/config/settings_gb.cfg"; run e one.gbc 10 5
printf 'scale=1\nclock=3\n' >"$W/config/settings_gb.cfg"; run f one.gbc 10 5
printf 'scale=1\ncpu=4\n' >"$W/config/settings_gb.cfg"; run g one.gbc 10 5
# settings from before config/ (in the app folder itself) are moved there
rm "$W/config/settings_gb.cfg"; printf 'scale=1\ncpu=2\n' >"$W/settings_gb.cfg"; run h one.gbc 10 5

python3 -I - "$W" <<'PY'
import os, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(run, n):
    return open(f"{W}/dump_{run}/frame_{n:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def width(img):                   # the picture's width on row 120: its non-black pixels
    xs = [x for x in range(320) if max(img[(120 * 320 + x) * 3:(120 * 320 + x) * 3 + 3]) > 24]
    return xs[-1] + 1 - xs[0] if xs else 0
def cfg(path):
    return dict(l.strip().split("=", 1) for l in open(path) if "=" in l) if os.path.exists(path) else {}
own = f"{W}/saves/gb/one.cfg"
own_a = f"{W}/a.own.cfg"                   # as the first run left it
check(width(ppm("a", 50)) == 264, f"the global Fit at the start (width {width(ppm('a', 50))})")
check(width(ppm("a", 180)) == 320, f"Full once changed in the game's own settings (width {width(ppm('a', 180))})")
check(cfg(own_a).get("scale") == "2", f"saves/gb/one.cfg has scale=2 ({cfg(own_a).get('scale')})")
check(cfg(f"{W}/a.global.cfg").get("scale") == "1", "the global file still has Fit (scale=1)")
check(cfg(own_a) and "last" not in cfg(own_a), "the game's file has settings only (no 'last')")
check(width(ppm("b", 50)) == 320 and "this game's own" in open(f"{W}/b.log").read(),
      f"the game starts with its own Full next time (width {width(ppm('b', 50))})")
check(width(ppm("c", 50)) == 264, f"another game keeps the global Fit (width {width(ppm('c', 50))})")
check(width(ppm("d", 50)) == 320 and width(ppm("d", 170)) == 264,
      f"Settings for: All games brings Fit back ({width(ppm('d', 50))} -> {width(ppm('d', 170))})")
check(not os.path.exists(own), "and removes the game's file")
check(cfg(f"{W}/d.global.cfg").get("scale") == "1", "the global file still has Fit")
check("CPU speed 650;" in open(f"{W}/h.log").read() and "moved settings_gb.cfg to config/" in open(f"{W}/h.log").read()
      and not os.path.exists(f"{W}/settings_gb.cfg") and os.path.exists(f"{W}/config/settings_gb.cfg"),
      "settings from the app folder (before config/) moved into config/ and used")
for r, want, what in (("e", "740", "an old clock=4 (780)"), ("f", "700", "an old clock=3"), ("g", "740", "cpu=4")):
    check(f"CPU speed {want};" in open(f"{W}/{r}.log").read(), f"{what} is CPU speed {want}")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
