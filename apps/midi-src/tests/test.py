#!/usr/bin/env python3
"""BENCO MIDI under qemu: the app's screens, buttons, touch, sound and soundfonts,
in a fresh temporary folder (the SD card's root and the app's folder).

  TMPDIR=<scratch folder> python3 -I tests/test.py

Each run of the app gets a numbered subfolder: its screens (frame_NNNNN.png),
events, sound and log. Nothing is deleted: the folder is left for a look.
"""
import os, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)
APP = os.path.join(SRC, "..", "apps", "bencomidi")
SONGS = os.path.join(SRC, "..", "..", "..", "benco-music", "songs")
QEMU = shutil.which("qemu-arm-static") or shutil.which("qemu-arm")
CAL = [21894, 60, -616380, 12, 17036, -1178156, 65536]
fails = []

def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok: fails.append(what)

def ev(frame, typ, code, value):
    return struct.pack("<iiHHi", frame, 0, typ, code, value)

def key(frame, code, hold=2):
    return [ev(frame, 1, code, 1), ev(frame + hold, 1, code, 0)]

A, Y, B, X, L, R, HOME, H1 = 288, 289, 290, 291, 292, 293, 294, 296

def stick(frame, axis, value, hold=2):
    return [ev(frame, 3, axis, value), ev(frame + hold, 3, axis, 128)]

def raw_of(x, y):
    """screen point -> raw touch values, through the calibration"""
    a, b, c, d, e, f, s = CAL
    # a*X + b*Y = x*s - c ; d*X + e*Y = y*s - f
    p, q = x * s - c, y * s - f
    det = a * e - b * d
    return round((p * e - b * q) / det), round((a * q - d * p) / det)

def tap(frame, x, y, hold=3):
    X_, Y_ = raw_of(x + 0.5, y + 0.5)
    out = []
    for i in range(hold):
        out += [ev(frame + i, 3, 0, X_), ev(frame + i, 3, 1, Y_), ev(frame + i, 3, 24, 200), ev(frame + i, 1, 330, 1), ev(frame + i, 0, 0, 0)]
    out += [ev(frame + hold, 3, 24, 0), ev(frame + hold, 1, 330, 0), ev(frame + hold, 0, 0, 0)]
    return out

def drag(frame, x, y0, y1, steps=8):
    out = []
    for i in range(steps + 1):
        X_, Y_ = raw_of(x, y0 + (y1 - y0) * i / steps)
        out += [ev(frame + i, 3, 0, X_), ev(frame + i, 3, 1, Y_), ev(frame + i, 3, 24, 200), ev(frame + i, 0, 0, 0)]
    out += [ev(frame + steps + 1, 3, 24, 0), ev(frame + steps + 1, 0, 0, 0)]
    return out

def run(top, name, app, frames, btn, touch, shots, extra_env=None):
    """one run of the app; its screens, events, sound and log in top/name"""
    root = os.path.join(top, name)
    os.makedirs(root)
    for fn, evs in (("btn.ev", btn), ("ts.ev", touch)):
        evs = sorted(evs, key=lambda e: struct.unpack_from("<i", e)[0])
        open(os.path.join(root, fn), "wb").write(b"".join(evs))
    env = dict(os.environ, MIDI_FB=os.path.join(root, "fb"), MIDI_EV=os.path.join(root, "btn.ev"),
               MIDI_TS=os.path.join(root, "ts.ev"), MIDI_DSP=os.path.join(root, "dsp.raw"),
               MIDI_FRAMES=str(frames), MIDI_DUMP=root, MIDI_SHOTS=",".join(map(str, shots)),
               MIDI_ROOT=os.path.join(top, "sd"), MIDI_APP=app, MIDI_CAL=os.path.join(root, "nocal"))
    env.update(extra_env or {})
    p = subprocess.run([QEMU, os.path.join(app, "midi.bin")], env=env, capture_output=True, text=True, timeout=900)
    open(os.path.join(root, "log.txt"), "w").write(p.stderr)
    for s in shots:
        ppm = os.path.join(root, "frame_%05d.ppm" % s)
        if os.path.exists(ppm):
            subprocess.run(["magick", ppm, ppm[:-4] + ".png"], check=False)
    return p.returncode, p.stderr, root

def pixel(root, f, x, y):
    d = open(os.path.join(root, "frame_%05d.ppm" % f), "rb").read()
    off = len(d) - 320 * 240 * 3 + (y * 320 + x) * 3
    return tuple(d[off:off + 3])

def loud(raw, a, b):
    import array
    s = array.array("h"); s.frombytes(raw[a * 4:b * 4])
    return max((abs(v) for v in s), default=0)

def main():
    root = tempfile.mkdtemp(prefix="bencomidi-test.", dir=os.environ.get("TMPDIR"))
    sd = os.path.join(root, "sd")
    app = os.path.join(root, "app")
    os.makedirs(os.path.join(sd, "midi", "BENCO songs"))
    shutil.copytree(APP, app, ignore=shutil.ignore_patterns("settings.cfg", "log.txt"))
    for n in ("example.mid", "benco-title-piano.mid", "starlight-arcade.mid"):
        shutil.copy(os.path.join(SONGS, n), os.path.join(sd, "midi"))
    for n in ("cuica-samba-01.mid", "plaza-dream.mid"):
        shutil.copy(os.path.join(SONGS, n), os.path.join(sd, "midi", "BENCO songs"))
    open(os.path.join(sd, "midi", "notes.txt"), "w").write("not a song")
    open(os.path.join(sd, "midi", "broken.mid"), "wb").write(b"MThd nonsense")

    # 1: list, play with A, pause, then quit with HOME; sound must be there
    btn = stick(15, 1, 255) + key(20, A) + key(200, A) + key(240, A) + key(320, HOME)
    code, log, out = run(root, "1", app, 400, btn, [], [10, 120, 230, 300])
    print(log[-1500:]) if code else None
    check(code == 0, "runs and quits with HOME (exit %d)" % code)
    check("made " in log and os.path.isdir(os.path.join(sd, "midi", "soundfonts")), "makes midi/soundfonts")
    check("soundfont TimGM6mb: " in log and "presets" in log, "loads the built-in soundfont")
    check("playing " in log, "plays a song with A")
    raw = open(os.path.join(out, "dsp.raw"), "rb").read()
    per = 22050 // 60
    check(loud(raw, 40 * per, 190 * per) > 2000, "sound while playing (peak %d)" % loud(raw, 40 * per, 190 * per))
    check(loud(raw, 230 * per, 238 * per) < 50, "quiet while paused (peak %d)" % loud(raw, 230 * per, 238 * per))
    check(loud(raw, 280 * per, 318 * per) > 500, "sound again after A (peak %d)" % loud(raw, 280 * per, 318 * per))
    cfg = open(os.path.join(app, "settings.cfg")).read() if os.path.exists(os.path.join(app, "settings.cfg")) else ""
    check("volume=160" in cfg, "saves settings on quit")
    check(pixel(out, 10, 20, 12) != pixel(out, 10, 200, 12), "list screen has the logo")

    # 2: touch: tap a row to select, tap again to play; the bar seeks; buttons
    rows_y = 34 + 3 * 16 + 6               # the fourth row: BENCO songs/, benco-title-piano, broken, example
    ts = tap(20, 100, rows_y) + tap(40, 100, rows_y) + tap(120, 100, 74) + tap(200, 6 + 7 * 39 + 18, 196)
    code, log, out = run(root, "2", app, 260, [], ts, [60, 130, 230])
    check("touch: tap at 100,%d" % rows_y in log, "a tap lands where it was aimed (%s)" % [l for l in log.splitlines() if "touch: tap" in l][:1])
    check("playing " in log and "example" in log.split("playing ")[1][:200], "two taps on a song play it")
    pos_before = None
    check(code == 0, "touch run ends cleanly (exit %d)" % code)

    # 3: folders, the broken file, next/previous, then-mode
    btn = (key(10, A) + key(30, A) + key(150, R) + key(200, Y) + key(220, B) + key(240, B)
           + stick(260, 1, 255) + stick(266, 1, 255) + key(280, A))
    code, log, out = run(root, "3", app, 330, btn, [], [25, 140, 210, 300])
    check(code == 0, "folder run (exit %d)" % code)
    check("BENCO songs/cuica-samba-01.mid" in log, "opens a folder and plays in it")
    check("BENCO songs/plaza-dream.mid" in log, "R plays the next song")
    check("can't play" in log and "broken.mid" in log, "a broken file is reported, not a crash")

    # 4: soundfonts: an SF3 is refused, a copy of TimGM6mb loads and is remembered
    fdir = os.path.join(sd, "midi", "soundfonts")
    shutil.copy(os.path.join(app, "TimGM6mb.sf2"), os.path.join(fdir, "Copy.sf2"))
    sf3 = bytearray(open(os.path.join(app, "TimGM6mb.sf2"), "rb").read(4096))
    i = sf3.find(b"ifil"); sf3[i + 8] = 3
    open(os.path.join(fdir, "Small.sf3"), "wb").write(bytes(sf3))
    btn = key(10, X) + stick(30, 1, 255) + key(50, A) + stick(80, 1, 255) + key(100, A) + key(140, HOME)
    code, log, out = run(root, "4", app, 160, btn, [], [20, 70, 130])
    check(code == 0, "soundfont run (exit %d)" % code)
    check("soundfont Copy: " in log, "loads a soundfont from midi/soundfonts")
    check("SF3 is compressed" in log, "refuses an SF3 with a reason")
    cfg = open(os.path.join(app, "settings.cfg")).read()
    check("font=" in cfg and "Copy.sf2" in cfg, "remembers the soundfont")
    code, log, out = run(root, "5", app, 30, [], [], [])
    check("soundfont Copy: " in log, "starts with the remembered soundfont")

    # 5: a soundfont too big for memory is refused before loading
    big = os.path.join(fdir, "Huge.sf2")       # sparse: takes no room on the disk
    with open(big, "wb") as f: f.truncate(1 << 40)
    btn = (key(10, X) + stick(20, 1, 0) + stick(24, 1, 0) + stick(28, 1, 0)      # up to the top, then
           + stick(34, 1, 255) + stick(40, 1, 255) + key(60, A) + key(100, HOME))  # down to Huge
    code, log, out = run(root, "6", app, 120, btn, [], [50, 90])
    os.rename(big, big + ".off")              # (inside the test's own folder)
    check(code == 0 and "Too big" in log, "refuses a soundfont too big for memory")
    check("Too big" in log and "soundfont Copy: " in log.split("Too big")[0] and "loaded in" not in log.split("Too big")[1],
          "keeps the soundfont it had (nothing unloaded)")

    # 6: about, with a drag; HELP I
    btn = key(10, H1) + key(120, B) + key(140, HOME)
    code, log, out = run(root, "7", app, 150, btn, drag(40, 200, 150, 60), [30, 100])
    check(code == 0, "about screen (exit %d)" % code)

    # 7: favorites: HELP II on two songs, a tap on a third's star place; then
    # Favorites, first at the top, plays them in turn; HELP II on Now Playing takes one out
    H2 = 297
    star_y = 34 + 5 * 16 + 6                # starlight-arcade, once Favorites is the first row
    btn = (stick(10, 1, 255) + key(20, H2)                       # benco-title-piano
           + stick(30, 1, 255) + stick(36, 1, 255) + key(46, H2)  # example (Favorites is above now)
           + key(100, HOME))
    code, log, out = run(root, "f1", app, 110, btn, tap(70, 320 - 24, star_y), [25, 60, 90])
    favs = open(os.path.join(app, "favorites.cfg")).read().split() if os.path.exists(os.path.join(app, "favorites.cfg")) else []
    check(code == 0 and favs == ["benco-title-piano.mid", "example.mid", "starlight-arcade.mid"],
          "HELP II and a tap on the star place make favorites (%s)" % favs)
    check(pixel(out, 90, 12 + 4, 34 + 3 + 4) == (0xee, 0xcb, 0x2e), "Favorites is first in midi/, with a star")
    btn = key(10, A) + key(20, A) + key(60, R) + key(90, H2) + key(110, B) + key(120, B) + key(140, HOME)
    code, log, out = run(root, "f2", app, 150, btn, [], [15, 100, 130])
    played = [l.split(" playing ")[1].split(" (")[0].rsplit("/", 1)[1] for l in log.splitlines() if " playing " in l]
    check(code == 0 and played[:2] == ["benco-title-piano.mid", "example.mid"],
          "Favorites plays them in turn (%s)" % played)
    favs = open(os.path.join(app, "favorites.cfg")).read().split()
    check(favs == ["benco-title-piano.mid", "starlight-arcade.mid"], "HELP II on Now Playing takes it out (%s)" % favs)

    # GS "use for rhythm part": program 25 on channels 10 and 11; with the GS
    # message channel 11 is drums too, so both show the TR 808 kit's name
    def gs_song(path, gs):
        vlq = lambda n: bytes([0x80 | (n >> 7), n & 0x7F])
        ev = b""
        if gs: ev += b"\x00\xF0\x0A" + bytes.fromhex("41 10 42 12 40 1A 15 01 10 F7")
        ev += b"\x00\xC9\x19\x00\xCA\x19\x00\x99\x38\x64\x00\x9A\x38\x64"
        ev += vlq(3840) + b"\x89\x38\x00\x00\x8A\x38\x00\x00\xFF\x2F\x00"
        open(path, "wb").write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480) + b"MTrk" + struct.pack(">I", len(ev)) + ev)
    def name_px(out, y):                     # the instrument name's letters on row y (the
        return [sum(pixel(out, 60, x, yy)) > 450  # bright pixels: the background varies by row)
                for yy in range(y, y + 11) for x in range(180, 264)]
    names = {}
    for gs in (1, 0):
        song = os.path.join(root, "gs%d.mid" % gs)
        gs_song(song, gs)
        code, log, out = run(root, "gs%d" % gs, app, 70, [], [], [60], {"MIDI_PLAY": song})
        names[gs] = (name_px(out, 98 + 11), name_px(out, 98 + 2 * 11))   # channels 10 and 11
    check(names[1][0] == names[1][1], "a GS rhythm-part message makes channel 11 a drum channel (the TR 808 kit)")
    check(names[0][0] != names[0][1], "without it channel 11 stays an instrument (program 25: a guitar)")

    # ticker: a name too long for Now Playing holds 1 s, scrolls, then rests at its end
    long = os.path.join(root, "a song whose name is far too long to fit on one line.mid")
    shutil.copy(os.path.join(SONGS, "example.mid"), long)
    code, log, out = run(root, "tick", app, 140, [], [], [5, 25, 50, 130], {"MIDI_PLAY": long})
    def title_px(f):                         # the title line's bright pixels
        return [sum(pixel(out, f, x, y)) > 450 for y in range(36, 52) for x in range(8, 262)]
    check(code == 0 and title_px(5) == title_px(25), "a long name waits before it scrolls")
    check(title_px(25) != title_px(50), "then it scrolls")
    check(title_px(50) != title_px(130) and any(title_px(130)), "and reaches its end")
    short = os.path.join(sd, "midi", "example.mid")
    code, log, out = run(root, "notick", app, 60, [], [], [5, 50], {"MIDI_PLAY": short})
    check(title_px(5) == title_px(50), "a name that fits stays put")

    # 8: the device's way: the sound thread in real time, paced as the device would
    song = os.path.join(sd, "midi", "starlight-arcade.mid")
    code, log, out = run(root, "8", app, 0, [], [], [],
                         {"MIDI_THREAD": "1", "MIDI_PLAY": song, "MIDI_SECONDS": "8", "MIDI_EV": "/dev/null", "MIDI_TS": "/dev/null"})
    raw = open(os.path.join(out, "dsp.raw"), "rb").read()
    secs = len(raw) / 4 / 22050
    check(code == 0, "the sound thread runs and stops (exit %d)" % code)
    check(7 <= secs <= 9.5, "it plays at the device's pace (%.1f s of sound in 8 s)" % secs)
    check(loud(raw, 22050, 22050 * 6) > 2000, "with sound (peak %d)" % loud(raw, 22050, 22050 * 6))
    line = [l for l in log.splitlines() if "load averaged" in l]
    check(bool(line), "logs the synth's load (%s)" % (line[0].split("synth: ")[1] if line else "none"))

    # 9: a CPU too slow for every voice: fewer voices, and the sound keeps its pace
    code, log, out = run(root, "9", app, 0, [], [], [],
                         {"MIDI_THREAD": "1", "MIDI_PLAY": song, "MIDI_SECONDS": "8", "MIDI_EV": "/dev/null",
                          "MIDI_TS": "/dev/null", "MIDI_LOAD_SCALE": "60"})
    lim = [l.split("at most ")[1] for l in log.splitlines() if "voices now at most" in l]
    check(code == 0 and lim and int(lim[-1]) < 64, "a slow CPU plays fewer voices (%s)" % " ".join(lim))
    # 10, 11: USB (common/usbin.h): a keyboard (Down, Enter plays, as A here; Esc
    # quits) and a pad (the hat down, button 1, the left face button: A; button 13 HOME)
    for name, evs, what in (("10", key(15, 108) + key(20, 28) + key(120, 1), "keyboard"),
                            ("11", [ev(15, 3, 17, 1), ev(17, 3, 17, 0)] + key(20, 0x120) + key(120, 0x12c), "pad")):
        devf = os.path.join(root, "usb%s.ev" % name)
        open(devf, "wb").write(b"".join(sorted(evs, key=lambda e: struct.unpack_from("<i", e)[0])))
        fresh = os.path.join(root, "app" + name)          # the list as on the first run (test 1)
        shutil.copytree(APP, fresh, ignore=shutil.ignore_patterns("settings.cfg", "log.txt"))
        code, log, out = run(root, name, fresh, 400, [], [], [],
                             {("USBIN_KBD" if what == "keyboard" else "USBIN_PAD"): devf})
        check("usb: " in log and "playing " in log and code == 0 and "quit" in log.splitlines()[-1].lower(),
              "USB %s: down, then play (A), then HOME quits" % what)
    print("ALL OK" if not fails else "FAILED: %d" % len(fails))
    # the folder is kept only when a check fails (or KEEP=1): /tmp is RAM and fills
    if fails or os.environ.get("KEEP") == "1":
        print("screens and logs kept in", root)
    else:
        def writable(func, path, exc):     # extracted firmware can be read-only
            os.chmod(os.path.dirname(path), 0o700); os.chmod(path, 0o700); func(path)
        shutil.rmtree(root, onexc=writable) if sys.version_info >= (3, 12) else shutil.rmtree(root, onerror=writable)
    return 1 if fails else 0

sys.exit(main())
