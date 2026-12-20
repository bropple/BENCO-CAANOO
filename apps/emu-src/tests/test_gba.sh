#!/usr/bin/env bash
# Run the GBA emulator (apps/game/emu/bin/gba.bin) under qemu on our own test
# program (tests/gba_test), with scripted buttons, and check the screen, the
# sound, the menus, save states and the game list. Works in a fresh folder
# (prints its path).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${GBA_BIN:-$HERE/../../game/emu/bin/gba.bin}"   # GBA_BIN: test another build
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
bash "$HERE/gba_test/build.sh" >/dev/null
W=$(mktemp -d "${TMPDIR:-/tmp}/gbatest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"

# events: (frame, type, code, value); type 1 a button (1 down, 0 up), 3 the stick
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
run() {      # folder, frames, shots, [rom]
    local d=$1; shift
    local frames=$1 shots=$2; shift 2
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=$frames \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$shots "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" "$@" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the emulator exited with an error ($d)"; exit 1; }
}

# 1. the game at 1:1: picture, buttons, sound
mkdir -p "$W/play/roms/gba" "$W/play/dump"
cp "$HERE/gba_test/test.gba" "$W/play/roms/gba/"
echo "scale=0" >"$W/play/settings_gba.cfg"
events "$W/play/ev" <<'EV'
100 3 0 250
160 3 0 128
170 3 1 250
200 3 1 128
210 1 290 1
240 1 290 0
EV
run "$W/play" 300 1,50,180,220,299 "$W/play/roms/gba/test.gba"

# 2. the HOME menu: save a state, move, load it back, change the screen size
#    (Settings: the sixth item, five down, past Photos),
#    then hold HOME to quit
mkdir -p "$W/menu/roms/gba" "$W/menu/dump"
mkdir -p "$W/menu/config"; echo "scale=1" >"$W/menu/config/settings_gba.cfg"   # Fit (1:1 is the default since 2026-12-13)
cp "$HERE/gba_test/test.gba" "$W/menu/roms/gba/"
events "$W/menu/ev" <<'EV'
60 1 294 1
64 1 294 0
72 3 1 250
74 3 1 128
80 1 290 1
82 1 290 0
90 3 0 250
110 3 0 128
120 1 294 1
124 1 294 0
130 3 1 250
132 3 1 128
136 3 1 250
138 3 1 128
145 1 290 1
147 1 290 0
150 1 290 1
152 1 290 0
170 1 294 1
174 1 294 0
180 3 1 250
182 3 1 128
184 3 1 250
186 3 1 128
188 3 1 250
190 3 1 128
192 3 1 250
194 3 1 128
196 3 1 250
198 3 1 128
200 1 290 1
202 1 290 0
210 3 0 250
212 3 0 128
225 1 289 1
227 1 289 0
235 1 289 1
237 1 289 0
280 1 294 1
EV
run "$W/menu" 400 50,70,86,115,148,160,220,260 "$W/menu/roms/gba/test.gba"

# 3. the game list: three games (one with a long name), a text file left out
mkdir -p "$W/pick/roms/gba" "$W/pick/dump"
cp "$HERE/gba_test/test.gba" "$W/pick/roms/gba/Zeta test.gba"
cp "$HERE/gba_test/test.gba" "$W/pick/roms/gba/alpha.GBA"
cp "$HERE/gba_test/test.gba" "$W/pick/roms/gba/Mmm a very long game name that has to scroll (USA).gba"
: >"$W/pick/roms/gba/notes.txt"
events "$W/pick/ev" <<'EV'
10 3 1 250
14 3 1 128
110 3 1 250
114 3 1 128
120 1 290 1
122 1 290 0
EV
run "$W/pick" 150 5,15,100

# 4. Game list from the HOME menu: the program starts again at the list
mkdir -p "$W/list/roms/gba" "$W/list/dump"
cp "$HERE/gba_test/test.gba" "$W/list/roms/gba/"
python3 -I -c '
import struct, sys
ev = [(40, 1, 294, 1), (44, 1, 294, 0), (90, 1, 290, 1), (92, 1, 290, 0)]
ev += [(50 + 6 * i, 3, 1, 250) for i in range(7)] + [(53 + 6 * i, 3, 1, 128) for i in range(7)]   # to Game list, past Photos
open(sys.argv[1], "wb").write(b"".join(struct.pack("<iiHHi", f, 0, t, c, v) for f, t, c, v in sorted(ev)))' "$W/list/ev"
run "$W/list" 130 120 "$W/list/roms/gba/test.gba"

# 6. a screenshot from the HOME menu (three down), then hold HOME to quit; and Y
#    on the game list goes back to the systems (exit 3)
mkdir -p "$W/shot/roms/gba" "$W/shot/dump"
cp "$HERE/gba_test/test.gba" "$W/shot/roms/gba/"
events "$W/shot/ev" <<'EV'
40 1 294 1
44 1 294 0
50 3 1 250
52 3 1 128
54 3 1 250
56 3 1 128
58 3 1 250
60 3 1 128
66 1 290 1
68 1 290 0
100 1 294 1
EV
run "$W/shot" 200 80 "$W/shot/roms/gba/test.gba"
mkdir -p "$W/back/roms/gba"
cp "$HERE/gba_test/test.gba" "$W/back/roms/gba/"
events "$W/back/ev" <<'EV'
20 1 289 1
22 1 289 0
EV
(cd "$W/back" && RETRO_ROOT="$W/back" RETRO_FB="$W/back/fb" RETRO_EV="$W/back/ev" RETRO_DSP="$W/back/snd" \
    RETRO_FRAMES=100 "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" 2>"$W/back/log.txt" || echo $? >"$W/back/code")

# 7. the system list (BENCO Emulators' first screen): both programs in the app
#    folder, two GBA games and one SNES game; down, B: snes
mkdir -p "$W/sys/roms/gba" "$W/sys/roms/snes" "$W/sys/dump"
mkdir -p "$W/sys/bin"; cp "$BIN" "$W/sys/bin/gba.bin"; cp "$BIN" "$W/sys/bin/snes.bin"
cp "$HERE/gba_test/test.gba" "$W/sys/roms/gba/a.gba"; cp "$HERE/gba_test/test.gba" "$W/sys/roms/gba/b.gba"
: >"$W/sys/roms/snes/c.sfc"; : >"$W/sys/roms/snes/notes.txt"
events "$W/sys/ev" <<'EV'
20 3 1 250
22 3 1 128
40 1 290 1
42 1 290 0
EV
run "$W/sys" 100 10,30 --systems "$W/sys/choice"

# 5. a crash: the handler itself must finish (exit 139, not killed by a second
#    fault), since it is what puts the CPU clock back
mkdir -p "$W/crash/roms/gba"
cp "$HERE/gba_test/test.gba" "$W/crash/roms/gba/"
(cd "$W/crash" && RETRO_ROOT="$W/crash" RETRO_FB="$W/crash/fb" RETRO_DSP="$W/crash/snd" RETRO_FRAMES=100 RETRO_CRASH_AT=50 \
    "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" "$W/crash/roms/gba/test.gba" 2>"$W/crash/log.txt" || echo $? >"$W/crash/code")

python3 -I - "$W" <<'PY'
import os, struct, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(run, n):
    return open(f"{W}/{run}/dump/frame_{n:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def scr(img, x, y):
    o = (y * 320 + x) * 3
    return tuple(img[o:o + 3])
def px(img, x, y):               # 1:1: the GBA picture sits at (40, 40)
    return scr(img, x + 40, y + 40)
def fit(img, x, y):              # Fit: 320x213 from y 13
    return scr(img, x * 4 // 3, 13 + y * 4 // 3)
WHITE, RED, MAGENTA, BLACK = (248, 248, 248), (248, 0, 0), (248, 0, 248), (0, 0, 0)

print("-- the game, 1:1")
f1 = ppm("play", 1)
log = open(f"{W}/play/log.txt").read()
check(scr(f1, 40, 122) == (0x78, 0xb9, 0x46) and scr(f1, 279, 122) == (0x78, 0xb9, 0x46)
      and "through the bar" in log and "loading took" in log, "loading screen, its bar full when the game is in")
f50, f180, f220, f299 = (ppm("play", n) for n in (50, 180, 220, 299))
check(px(f50, 15, 10) == WHITE and px(f50, 45, 10) == (248, 248, 0)
      and px(f50, 105, 10) == (0, 248, 0) and px(f50, 225, 10) == BLACK, "color bars (white, yellow, green, black)")
check(px(f50, 120, 80) == WHITE, "the box at the start (x 110, y 70)")
check(px(f180, 120, 80) == MAGENTA, "the box has left its start, the bars put back (stick right)")
check(px(f220, 230, 130) == RED, "box at the bottom right, red while A (Caanoo B) is held")
check(px(f299, 230, 130) == WHITE, "box white again after A is let go")
check(px(f299, 2, 130) == WHITE and px(f299, 2, 145) == BLACK
      and px(f299, 70, 155) == (0, 248, 0), "bars, black gap, frame bar (74 px at frame 299)")
d = open(f"{W}/play/snd", "rb").read()
s = struct.unpack(f"<{len(d)//2}h", d)
secs = len(s) / 2 / 22050
check(abs(secs - 299 / 59.7275) < 0.05, f"sound length {secs:.3f} s for 299 frames")
def hz(t):
    a = int(t * 22050) * 2
    seg = s[a:a + 2 * 4410:2]
    return sum(1 for i in range(1, len(seg)) if (seg[i-1] < 0) != (seg[i] < 0)) / 2 / 0.2
h1, h4 = hz(1.0), hz(4.4)
check(abs(h1 - 660) < 30, f"tone at the start {h1:.0f} Hz (660 expected)")
check(abs(h4 - 1100) < 40, f"tone at the end {h4:.0f} Hz (1100 expected: the box at x 220)")
check(abs(s[44100] - s[44101]) < 2, "left and right the same")

print("-- the HOME menu")
m50, m70, m86, m115, m160, m220, m260 = (ppm("menu", n) for n in (50, 70, 86, 115, 160, 220, 260))
check(scr(m50, 5, 5) == BLACK and fit(m50, 15, 10) == WHITE and fit(m50, 120, 80) == WHITE,
      "Fit (set in the settings): black above, bars and box below")
check(scr(m70, 100, 40) != scr(m50, 100, 40) and max(scr(m70, 20, 60)) < 100, "menu over the darkened game")
st = f"{W}/menu/saves/gba/test.st1"
check(os.path.exists(st) and os.path.getsize(st) == 416 * 1024, "state 1 saved (416 KB)")
check(scr(m86, 4, 233) != BLACK, "'State 1 saved' message after resuming")
check(fit(m115, 160, 80) == WHITE and fit(m115, 120, 80) != WHITE, "box moved right after saving")
m148 = ppm("menu", 148)
warn = sum(1 for x in range(50, 270) for y in range(175, 188) if scr(m148, x, y) == (0xd8, 0x4a, 0x3a))   # the info line (since Photos)
check(warn > 50 and fit(m148, 160, 80) != WHITE, "loading over the game asks first (red question, nothing loaded yet)")
check(fit(m160, 120, 80) == WHITE and fit(m160, 160, 80) != WHITE, "after a second B: state loaded, box back where it was saved")
cfg = open(f"{W}/menu/config/settings_gba.cfg").read()
check("scale=2" in cfg, "Screen size set to Full in the settings, written to settings_gba.cfg")
check(scr(m260, 5, 5) == WHITE and scr(m260, 300, 235) != BLACK, "Full: the picture fills the screen")
log = open(f"{W}/menu/log.txt").read()
check(log.rstrip().endswith("quit") and "state 1 saved" in log and "state 1 loaded" in log,
      "held HOME quit; the log has the save and the load")
d = open(f"{W}/menu/snd", "rb").read()
s = struct.unpack(f"<{len(d)//2}h", d)
secs = len(s) / 2 / 22050
quit_frame = 280 + 60
check(abs(secs - quit_frame / 60) < 0.1, f"sound goes on through the menus: {secs:.2f} s for {quit_frame} frames")
menu = s[int(1.15 * 22050) * 2:int(1.30 * 22050) * 2]       # frames 69-78: the menu is open
game = s[int(0.50 * 22050) * 2:int(0.65 * 22050) * 2]
check(max(map(abs, menu)) == 0 and max(map(abs, game)) > 1000, "silence while the menu is open, the tone in the game")

print("-- the game list")
log = open(f"{W}/pick/log.txt").read()
check("loading " + W + "/pick/roms/gba/Zeta test.gba" in log, "down twice, B loads the third game")
p5, p15, p100 = (ppm("pick", n) for n in (5, 15, 100))
def row_lit(img, y): return scr(img, 310, y) == (0x3f, 0x5c, 0x28)
check(row_lit(p5, 35) and not row_lit(p5, 52), "first game highlighted at the start")
check(row_lit(p15, 52) and not row_lit(p15, 35), "second game highlighted after down")
check(scr(p15, 100, 90) == (0x0b, 0x14, 0x08) and not row_lit(p15, 86), "no fourth row (notes.txt left out)")
row = lambda img: img[51 * 960:68 * 960]
check(row(p15) != row(p100) and p15[:40 * 960] == p100[:40 * 960], "the long name scrolls; the rest stays")
check("last=Zeta test.gba" in open(f"{W}/pick/config/settings_gba.cfg").read(), "the list remembers the game")
print("-- Game list from the menu")
log = open(f"{W}/list/log.txt").read()
check(log.count("caanoo-retro starting") == 2 and log.rstrip().endswith("no game chosen"), "restarted at the list")
check(scr(ppm("list", 120), 310, 35) == (0x3f, 0x5c, 0x28), "the list is on screen")
print("-- a screenshot; Y back to the systems")
import zlib
shots = sorted(os.listdir(f"{W}/shot/photo")) if os.path.isdir(f"{W}/shot/photo") else []
check(shots == ["test 001.png"], f"photo/test 001.png written ({shots})")
if shots:
    b = open(f"{W}/shot/photo/{shots[0]}", "rb").read()
    w, h = struct.unpack(">II", b[16:24])
    pos, idat = 8, b""
    while pos < len(b):
        n, t = struct.unpack(">I4s", b[pos:pos + 8])
        if t == b"IDAT": idat += b[pos + 8:pos + 8 + n]
        pos += 12 + n
    raw = zlib.decompress(idat)
    pix = lambda x, y: tuple(raw[y * (w * 3 + 1) + 1 + x * 3:y * (w * 3 + 1) + 4 + x * 3])
    check(b[:8] == b"\x89PNG\r\n\x1a\n" and (w, h) == (240, 160) and len(raw) == (w * 3 + 1) * h,
          f"a {w}x{h} PNG that decodes (zlib and its checksums)")
    # white: 565 from the GBA's 555, so green's low bit is 0 -> 251
    check(pix(120, 80) == (255, 251, 255) and pix(2, 130) == (255, 251, 255) and pix(2, 145) == (0, 0, 0)
          and pix(5, 152) == (0, 251, 0), "the game's own picture: the box, the bars, the gap, the frame bar")
s80 = ppm("shot", 80)
check(sum(1 for x in range(50, 270) for y in range(176, 190) if scr(s80, x, y) == (0xcd, 0xea, 0xb0)) > 30,
      "the menu says where it went")
log = open(f"{W}/shot/log.txt").read()
check("screenshot: " in log and log.rstrip().endswith("quit"), "logged, then held HOME quit")
log = open(f"{W}/back/log.txt").read()
check(open(f"{W}/back/code").read().strip() == "3" and "back to the systems" in log, "Y on the game list: exit 3")
print("-- the system list")
y10, y30 = ppm("sys", 10), ppm("sys", 30)
lit = lambda img, y: scr(img, 310, y) == (0x3f, 0x5c, 0x28)
check(lit(y10, 40) and not lit(y10, 66), "Game Boy Advance highlighted at the start")
check(lit(y30, 66) and not lit(y30, 40), "Super Nintendo highlighted after down")
check(open(f"{W}/sys/choice").read() == "snes\n", "B writes the choice: snes")
check(open(f"{W}/sys/config/systems.cfg").read() == "last=snes\n", "the list remembers it")
log = open(f"{W}/sys/log.txt").read()
check("system: snes" in log and "core " not in log, "no game loaded, no core started")
print("-- a crash")
log = open(f"{W}/crash/log.txt").read()
check(open(f"{W}/crash/code").read().strip() == "139" and "game frame 50" in log and "code on the stack" in log,
      "the crash handler reports and exits by itself (139)")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
