#!/usr/bin/env bash
# Run the Doom player (apps/game/emu/bin/doom.bin: PrBoom) under qemu with the
# user's own WADs and scripted buttons, and check: the title screen, a new game
# started from Doom's menu with the Caanoo's buttons, the music (the Adlib
# synth, not silence), the screen sizes, the View size (90% by default; 80%
# in a black border), a save state round trip from the HOME
# menu, Doom II's own title, the stick's turn speed, and the music through a soundfont (BENCO MIDI's
# TimGM6mb.sf2, from apps/apps/bencomidi/, and one in midi/soundfonts/).
# With chex.wad in DOOM_WADS too: Chex Quest played alone (not over doom.wad),
# with the app's chex.deh, no episode menu, and the HOME menu's Reset game.
# With chex2.wad (any case) too: played over chex.wad with Chex Quest's rules
# and chex.deh. With chex3.wad: played alone, with chex.deh under its own
# LANGUAGE strings. WADs are games: they are not in this folder
# and never shipped. Give their folder (doom.wad, doom2.wad) in DOOM_WADS; with
# none there the test says so and stops. Works in a fresh folder (prints its
# path); the menus are the GBA emulator's (test_gba.sh).
#   DOOM_WADS=/path/to/wads tests/test_doom.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
WADS="${DOOM_WADS:-}"
if [ -z "$WADS" ] || [ ! -f "$WADS/doom.wad" ] || [ ! -f "$WADS/doom2.wad" ]; then
    echo "SKIPPED: set DOOM_WADS to a folder with doom.wad and doom2.wad"; exit 0
fi
W=$(mktemp -d "${TMPDIR:-/tmp}/doomtest.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills.
# The WADs are linked, not copied.
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
echo "test folder $W"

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
run() {      # folder, wad, frames, shots, settings
    local d=$1
    mkdir -p "$d/roms/doom" "$d/dump"
    ln -sf "$WADS/doom.wad" "$WADS/doom2.wad" "$d/roms/doom/"
    mkdir -p "$d/config"
    printf 'scale=2\n%b' "$5" >"$d/config/settings_doom.cfg"   # Full unless the run says (1:1 is the default)
    [ -f "$d/ev" ] || : >"$d/ev"
    (cd "$d" && RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP="$d/snd" RETRO_FRAMES=$3 \
        RETRO_DUMP="$d/dump" RETRO_SHOTS=$4 "$QEMU" -cpu arm926 -r 2.6.24 \
        "$HERE/../../game/emu/bin/doom.bin" "$d/roms/doom/$2" 2>"$d/log.txt") || {
        cat "$d/log.txt"; echo "FAIL: the player exited with an error ($d)"; exit 1; }
}
# Doom's menu with the Caanoo's buttons: HELP I opens it, B (fire) chooses: New
# Game, the first episode, the default skill; then the stick walks forward, B
# fires, Y uses
NEWGAME='60 1 296 1
63 1 296 0
90 1 290 1
93 1 290 0
120 1 290 1
123 1 290 0
150 1 290 1
153 1 290 0
260 3 1 30
330 3 1 128
340 1 290 1
350 1 290 0'

mkdir -p "$W/play" "$W/st" "$W/ld"
events "$W/play/ev" <<<"$NEWGAME"
run "$W/play" doom.wad 400 50,250,300,345 ""
run "$W/s0" doom.wad 60 50 "scale=0\n"
# Strife, which this player can't run, refused before the core tries: a small
# IWAD with Strife's SCRIPT00 lump, and doom.wad under Strife's name
mkdir -p "$W/strife/roms/doom" "$W/strife/dump"
python3 -I - "$W/strife/roms/doom/mine.wad" <<'PY'
import struct, sys
lumps = [b"MAP01", b"THINGS", b"SCRIPT00"]
d = struct.pack("<4sii", b"IWAD", len(lumps), 12) + b"".join(struct.pack("<ii8s", 0, 0, n) for n in lumps)
open(sys.argv[1], "wb").write(d)
PY
ln -sf "$WADS/doom.wad" "$W/strife/roms/doom/STRIFE1.WAD"
for f in mine.wad STRIFE1.WAD; do
    (cd "$W/strife" && RETRO_ROOT="$W/strife" RETRO_FB="$W/strife/fb" RETRO_EV=/dev/null RETRO_DSP=/dev/null \
        RETRO_FRAMES=5 RETRO_DUMP="$W/strife/dump" "$QEMU" -cpu arm926 -r 2.6.24 \
        "$HERE/../../game/emu/bin/doom.bin" "$W/strife/roms/doom/$f" 2>"$W/strife/$f.log") && echo "$f: loaded" >"$W/strife/$f.loaded"
done
# View size 80% at 1:1: the level's view 256x134 in a black border
mkdir -p "$W/vw"
events "$W/vw/ev" <<<"$NEWGAME"
run "$W/vw" doom.wad 250 249 "scale=0\nview=2\n"
run "$W/d2" doom2.wad 60 50 ""
# the turn speed: the stick held right for 105 frames in E1M1 is one full turn
# at Doom's own speed (5 slow tics of 320, then 100 of 640: 65600, a whole
# turn is 65536) and two at 2x; the view at the end is the view at the start
for r in turn turn2; do mkdir -p "$W/$r"; events "$W/$r/ev" <<<"$NEWGAME
400 3 0 250
505 3 0 128"; done
run "$W/turn" doom.wad 530 399,525 ""
run "$W/turn2" doom.wad 530 399,525 "turn=2\n"
# Chex Quest: HELP I, B (New Game: straight to the skill), B: playing; then
# HOME, Reset game (6 down, past Photos), B: the title again. The app's chex.deh is found in
# the app folder's doom/ (the run's folder is the app folder here).
if [ -f "$WADS/chex.wad" ]; then
    mkdir -p "$W/chex/roms/doom"
    ln -sf "$WADS/chex.wad" "$W/chex/roms/doom/"
    mkdir -p "$W/chex/doom"
    cp "$HERE/../../game/emu/doom/chex.deh" "$W/chex/doom/"
    events "$W/chex/ev" <<'EV'
60 1 296 1
63 1 296 0
90 1 290 1
93 1 290 0
120 1 290 1
123 1 290 0
220 1 294 1
224 1 294 0
232 3 1 250
234 3 1 128
238 3 1 250
240 3 1 128
244 3 1 250
246 3 1 128
250 3 1 250
252 3 1 128
256 3 1 250
258 3 1 128
260 3 1 250
262 3 1 128
266 1 290 1
268 1 290 0
EV
    run "$W/chex" chex.wad 300 50,200,295 "music=0\n"
fi
# Chex Quest 2 and 3: the log only (whichever case the names have)
for n in chex2 chex3; do
    f=$(ls "$WADS" | grep -i -x "$n\.wad" | head -1) || true
    [ -n "$f" ] || continue
    [ $n = chex3 ] || [ -f "$WADS/chex.wad" ] || continue
    mkdir -p "$W/$n/roms/doom" "$W/$n/doom"
    ln -sf "$WADS/$f" "$W/$n/roms/doom/"
    [ $n = chex3 ] || ln -sf "$WADS/chex.wad" "$W/$n/roms/doom/"
    cp "$HERE/../../game/emu/doom/chex.deh" "$W/$n/doom/"
    run "$W/$n" "$f" 60 30 "music=0\n"
done
# the soundfont music: BENCO MIDI's own soundfont (the default with one there),
# and the Music setting's third choice, one in midi/soundfonts/
SF2="$HERE/../../apps/bencomidi/TimGM6mb.sf2"
for r in sf sf2 moff; do
    mkdir -p "$W/$r/apps/bencomidi" "$W/$r/midi/soundfonts"
    ln -sf "$SF2" "$W/$r/apps/bencomidi/TimGM6mb.sf2"
    ln -sf "$SF2" "$W/$r/midi/soundfonts/Other font.sf2"
done
run "$W/sf" doom.wad 400 50 ""
run "$W/sf2" doom.wad 60 50 "music=2\n"
# Music Off: after the two soundfonts, the fourth choice (2026-12-13)
run "$W/moff" doom.wad 120 50 "music=3\n"
# a save state: state 1 from the HOME menu in a level (frame 300), then HOME
# held to quit; loaded in a second run during the title
events "$W/st/ev" <<<"$NEWGAME
360 1 294 1
364 1 294 0
372 3 1 250
374 3 1 128
380 1 290 1
382 1 290 0
420 1 294 1"
run "$W/st" doom.wad 600 300,355 ""
mkdir -p "$W/ld/saves"
cp -r "$W/st/saves/doom" "$W/ld/saves/"
events "$W/ld/ev" <<'EV'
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
run "$W/ld" doom.wad 160 50,150 ""

python3 -I - "$W" <<'PY'
import math, os, struct, sys
W = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "BAD ") + what)
    bad += not ok
def ppm(run, n):
    return open(f"{W}/{run}/dump/frame_{n:05d}.ppm", "rb").read()[len(b"P6\n320 240\n255\n"):]
def strip(img, y0, y1):           # mean color of rows y0..y1
    s = [0, 0, 0]
    for y in range(y0, y1):
        for x in range(0, 320, 4):
            for i in range(3): s[i] += img[(y * 320 + x) * 3 + i]
    n = (y1 - y0) * 80
    return [v / n for v in s]
def diff(a, b): return sum(abs(x - y) for x, y in zip(a, b))
def changed(a, b):                # share of pixels that differ
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3]) / (len(a) // 3)
def extent(img):                  # the picture's box: rows and columns with any non-black pixel
    rows = [y for y in range(240) if max(img[y * 960:(y + 1) * 960]) > 24]
    cols = [x for x in range(320) if max(img[(y * 320 + x) * 3 + i] for y in range(0, 240, 8) for i in range(3)) > 24]
    return (cols[0], cols[-1] + 1, rows[0], rows[-1] + 1) if rows and cols else None

for f in ("mine.wad", "STRIFE1.WAD"):
    sl = open(f"{W}/strife/{f}.log").read()
    check(not os.path.exists(f"{W}/strife/{f}.loaded") and "not for this core: This player can't run Strife." in sl
          and "IdentifyVersion" not in sl, f"Strife ({f}) refused before the core tries, with why")
# View size: 90% by default; at 80% Doom's 320x168 view area (rows 20-187 at
# 1:1) holds a 256x134 view at (32, 37), black around it, the status bar below
check("view size 90%" in open(f"{W}/play/log.txt").read(), "View size 90% by default")
v = ppm("vw", 249)
def box_max(img, x0, x1, y0, y1):
    return max(img[(y * 320 + x) * 3 + i] for y in range(y0, y1) for x in range(x0, x1) for i in range(3))
border = max(box_max(v, 0, 32, 37, 171), box_max(v, 288, 320, 37, 171),
             box_max(v, 0, 320, 20, 37), box_max(v, 0, 320, 171, 188))
inside = changed(v[(37 * 320) * 3:(171 * 320) * 3], bytes(len(v[(37 * 320) * 3:(171 * 320) * 3])))
check("view size 80%" in open(f"{W}/vw/log.txt").read() and border < 24 and inside > 0.5 and max(strip(v, 190, 218)) > 40,
      f"View size 80%: the view in a black border (border {border}, view {inside:.2f} lit), the status bar below")

title, level = ppm("play", 50), ppm("play", 250)
check(max(title) > 100, "the title screen shows")
log = open(f"{W}/play/log.txt").read()
check("35.000 fps" in log, "35 frames a second (Doom's own rate, not the core's 60)")
# the status bar (Doom's rows 168-199: 202-239 at Full) is in the level, not on the title
bar_t, bar_l = strip(title, 204, 238), strip(level, 204, 238)
check(diff(bar_t, bar_l) > 60, f"HELP I and B started a new game (status bar {bar_l} against the title's {bar_t})")
check(changed(ppm("play", 250), ppm("play", 300)) > 0.2, "the stick walked forward (the view changed)")
check(changed(ppm("play", 300), ppm("play", 345)) > 0.02, "B fired (the weapon's frame changed)")
d = open(f"{W}/play/snd", "rb").read()
s = struct.unpack(f"<{22050 * 2}h", d[22050 * 4:22050 * 8])          # the second second: title music
rms = math.sqrt(sum(x * x for x in s) / len(s))
check(rms > 500, f"music on the title (rms {rms:.0f})")
for run, want in (("play", (320, 240)), ("s0", (320, 200))):
    e = extent(ppm(run, 50))
    got = (e[1] - e[0], e[3] - e[2]) if e else None
    check(got == want and abs(e[2] - (240 - e[3])) <= 1, f"size {run}: {want} in the middle (got {got}, box {e})")
check(changed(ppm("d2", 50), title) > 0.5, "Doom II starts with its own title")
st = f"{W}/st/saves/doom/doom.st1"
check(os.path.exists(st) and os.path.getsize(st) > 10000,
      f"state 1 saved from the menu ({os.path.getsize(st) if os.path.exists(st) else 0} bytes)")
before, after = strip(ppm("ld", 50), 204, 238), strip(ppm("ld", 150), 204, 238)
saved = strip(ppm("st", 300), 204, 238)
check(diff(after, saved) < 20 and diff(before, saved) > 60,
      f"state 1 loaded: from the title into the saved level (bar {after}, saved {saved}, title {before})")
def profile(img):                 # the view's columns: mean brightness, rows 8-160
    return [sum(img[(y * 320 + x) * 3 + i] for y in range(8, 160, 2) for i in range(3)) / 228 for x in range(320)]
def aligned(a, b):                # the best horizontal shift of b onto a, and what's left
    best = None
    for sh in range(-40, 41):
        d = [abs(a[x] - b[x + sh]) for x in range(40, 280)]
        r = sum(d) / len(d)
        if best is None or r < best[1]: best = (sh, r)
    return best
for r, turns in (("turn", "one full turn"), ("turn2", "two full turns (2x)")):
    sh, rest = aligned(profile(ppm(r, 399)), profile(ppm(r, 525)))
    check(abs(sh) <= 8 and rest < 4, f"105 frames of stick right: {turns} (view {sh:+d} px off, {rest:.1f} left)")
tl = open(f"{W}/turn/log.txt").read()
check("turn speeds a frame: 640, running 1280, slow start 320" in tl, "Doom's own turn speeds at 35 frames a second")
if os.path.exists(f"{W}/chex/log.txt"):
    cl = open(f"{W}/chex/log.txt").read()
    check("Chex Quest (one episode" in cl and "steering" not in cl,
          "chex.wad played alone as Chex Quest, not over doom.wad")
    unmatched = [l for l in cl.splitlines() if l.startswith("[core info] Unmatched Block")]
    check("chex/doom/chex.deh" in cl and len(unmatched) == 3,
          f"the app's chex.deh applied (unmatched: {len(unmatched)}, its 3 header lines)")
    ct, cg, cr = strip(ppm("chex", 50), 204, 238), strip(ppm("chex", 200), 204, 238), strip(ppm("chex", 295), 204, 238)
    check(diff(ct, cg) > 60, "New Game, then B: playing (no episode menu between)")
    # the title comes back through Doom's melt, from the top down: its top rows
    tt, tg, tr = strip(ppm("chex", 50), 10, 60), strip(ppm("chex", 200), 10, 60), strip(ppm("chex", 295), 10, 60)
    check(diff(tr, tt) < 20 and diff(tr, tg) > 60, f"HOME, Reset game: the title again (top {tr}, title {tt}, game {tg})")
else:
    print("skipped: Chex Quest (no chex.wad in DOOM_WADS)")
if os.path.exists(f"{W}/chex2/log.txt"):
    cl = open(f"{W}/chex2/log.txt").read()
    check("toward IWAD" in cl and "/chex2/roms/doom/chex.wad" in cl and "Chex Quest (one episode" in cl,
          "chex2.wad played over chex.wad (not doom.wad), with Chex Quest's rules")
    check("Loading DEH file" in cl and "chex2/doom/chex.deh" in cl, "chex2.wad: chex.deh applied")
else:
    print("skipped: Chex Quest 2 (no chex2.wad and chex.wad in DOOM_WADS)")
if os.path.exists(f"{W}/chex3/log.txt"):
    cl = open(f"{W}/chex3/log.txt").read()
    check("treating it as a standalone IWAD" in cl and "Chex Quest (one episode" not in cl,
          "chex3.wad played alone, its three episodes (not Chex Quest's one)")
    d, l = cl.find("chex3/doom/chex.deh"), cl.rfind("strings from LANGUAGE")
    check(0 <= d < l, "chex3.wad: chex.deh applied, then its own LANGUAGE strings on top")
else:
    print("skipped: Chex Quest 3 (no chex3.wad in DOOM_WADS)")
log = open(f"{W}/sf/log.txt").read()
check("Music TimGM6mb;" in log and "TimGM6mb.sf2: 136 presets" in log,
      "a soundfont by default when there is one: BENCO MIDI's TimGM6mb")
check("soundfont music:" in log and "(0 past their frame's end, 0 not queued)" in log,
      "its events fall in their frames: " + (log.split("soundfont music: ")[1].split("\n")[0] if "soundfont music:" in log else "no report"))
d = open(f"{W}/sf/snd", "rb").read()
sf = struct.unpack(f"<{22050 * 2}h", d[22050 * 4:22050 * 8])
rms_sf = math.sqrt(sum(x * x for x in sf) / len(sf))
same = sum(1 for a, b in zip(sf, s) if a == b) / len(sf)
check(rms_sf > 500 and same < 0.5, f"soundfont music on the title (rms {rms_sf:.0f}; {same:.0%} the same as the Adlib's)")
log2 = open(f"{W}/sf2/log.txt").read()
check("Music Other font;" in log2 and "soundfonts/Other font.sf2: 136 presets" in log2,
      "Music's third choice: the soundfont in midi/soundfonts/")
log3 = open(f"{W}/moff/log.txt").read()
d = open(f"{W}/moff/snd", "rb").read()
mo = struct.unpack(f"<{22050 * 2}h", d[22050 * 4:22050 * 8])
rms_off = math.sqrt(sum(x * x for x in mo) / len(mo))
check("Music Off;" in log3 and "music: off" in log3 and "presets" not in log3 and rms_off < 50,
      f"Music Off: no soundfont loaded, no music on the title (rms {rms_off:.0f})")
print("ALL OK" if not bad else f"{bad} FAILED")
sys.exit(1 if bad else 0)
PY
