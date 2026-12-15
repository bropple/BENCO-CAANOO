#!/usr/bin/env python3
"""BENCterm under qemu with the Caanoo's own shell (BusyBox 1.12.4 ash from the
firmware backup, its applets through small wrappers), typed on the touch
keyboard by taps at the keys' centers, in a fresh temporary folder.

  TMPDIR=<scratch folder> python3 -I tests/test.py

Frames keep real time (the shell does), so the steps leave it time. Each run's
screens (frame_N.png), the terminal's text (text_N.txt) and log stay in the
folder for a look.
"""
import os, shutil, struct, subprocess, sys, tarfile, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)
BIN = os.path.join(SRC, "..", "apps", "bencterm", "bencterm.bin")
DUMP = os.path.join(SRC, "..", "device backup", "dump", "rootfs.tar")
QEMU = shutil.which("qemu-arm-static")
CAL = [21894, 60, -616380, 12, 17036, -1178156, 65536]
fails = []

def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok: fails.append(what)

def ev(frame, typ, code, value):
    return struct.pack("<iiHHi", frame, 0, typ, code, value)

def raw_of(x, y):
    a, b, c, d, e, f, s = CAL
    p, q = x * s - c, y * s - f
    det = a * e - b * d
    return round((p * e - b * q) / det), round((a * q - d * p) / det)

def tap(frame, x, y, hold=2):
    X_, Y_ = raw_of(x + 0.5, y + 0.5)
    out = []
    for i in range(hold):
        out += [ev(frame + i, 3, 0, X_), ev(frame + i, 3, 1, Y_), ev(frame + i, 3, 24, 200), ev(frame + i, 1, 330, 1), ev(frame + i, 0, 0, 0)]
    out += [ev(frame + hold, 3, 24, 0), ev(frame + hold, 1, 330, 0), ev(frame + hold, 0, 0, 0)]
    return out

def drag(frame, x, y0, y1, steps=10):
    out = []
    for i in range(steps + 1):
        X_, Y_ = raw_of(x, y0 + (y1 - y0) * i / steps)
        out += [ev(frame + i, 3, 0, X_), ev(frame + i, 3, 1, Y_), ev(frame + i, 3, 24, 200), ev(frame + i, 1, 330, 1), ev(frame + i, 0, 0, 0)]
    out += [ev(frame + steps + 1, 3, 24, 0), ev(frame + steps + 1, 1, 330, 0), ev(frame + steps + 1, 0, 0, 0)]
    return out

def key(frame, code, hold=2):
    return [ev(frame, 1, code, 1), ev(frame + hold, 1, code, 0)]

A, Y, B, X, L, R, HOME, H1 = 288, 289, 290, 291, 292, 293, 294, 296

# the keyboard, as src/bencterm.c lays it out: (label or "aA" pair, width in quarters)
ROWS = [
    ["`~", "1!", "2@", "3#", "4$", "5%", "6^", "7&", "8*", "9(", "0)", "-_", "=+", ("Bksp", 8)],
    [("Tab", 6), "qQ", "wW", "eE", "rR", "tT", "yY", "uU", "iI", "oO", "pP", "[{", "]}", ("\\|", 6)],
    [("Ctrl", 7), "aA", "sS", "dD", "fF", "gG", "hH", "jJ", "kK", "lL", ";:", "'\"", ("Enter", 9)],
    [("Shift", 9), "zZ", "xX", "cC", "vV", "bB", "nN", "mM", ",<", ".>", "/?", ("Shift", 11)],
    [("Esc", 6), ("^C", 6), ("Space", 24), ("Left", 4), ("Up", 4), ("Down", 4), ("Right", 4), ("Hide", 8)],
]
KB_TOP = 240 - 114
CENTERS = {}
for r, row in enumerate(ROWS):
    q = 0
    for k in row:
        name, w = (k, 4) if isinstance(k, str) else k
        x0 = 2 + q * 316 // 60
        x1 = 2 + (q + w) * 316 // 60 - 1
        CENTERS.setdefault(name, ((x0 + x1) // 2, KB_TOP + 4 + r * 22 + 10))
        q += w

# a USB keyboard: Linux key codes, US layout
KMAP = {2: "1!", 3: "2@", 4: "3#", 5: "4$", 6: "5%", 7: "6^", 8: "7&", 9: "8*", 10: "9(", 11: "0)", 12: "-_", 13: "=+",
        16: "qQ", 17: "wW", 18: "eE", 19: "rR", 20: "tT", 21: "yY", 22: "uU", 23: "iI", 24: "oO", 25: "pP", 26: "[{",
        27: "]}", 30: "aA", 31: "sS", 32: "dD", 33: "fF", 34: "gG", 35: "hH", 36: "jJ", 37: "kK", 38: "lL", 39: ";:",
        40: "'\"", 41: "`~", 43: "\\|", 44: "zZ", 45: "xX", 46: "cC", 47: "vV", 48: "bB", 49: "nN", 50: "mM",
        51: ",<", 52: ".>", 53: "/?", 57: "  "}
KMAP_CODE = {k[0]: c for c, k in KMAP.items()}
K_SHIFT, K_CTRL, K_CAPS, K_ENTER, K_UP, K_PGUP = 42, 29, 58, 28, 103, 104

def kpress(frame, code, repeats=0):
    """one key: down, the kernel's repeats (value 2) a frame apart, up"""
    return [ev(frame, 1, code, 1)] + [ev(frame + 1 + i, 1, code, 2) for i in range(repeats)] + [ev(frame + 1 + repeats, 1, code, 0)]

def ktype(frame, text):
    out = []
    for ch in text:
        if ch == "\n":
            out += kpress(frame, K_ENTER); frame += 2; continue
        code = next(c for c, k in KMAP.items() if ch in k)
        shifted = ch == KMAP[code][1] and ch != KMAP[code][0]
        if shifted: out.append(ev(frame, 1, K_SHIFT, 1))
        out += kpress(frame, code)
        if shifted: out.append(ev(frame + 1, 1, K_SHIFT, 0))
        frame += 2
    return out, frame

def type_text(frame, text, step=4):
    """taps for each character (Shift first where it needs it); returns events and the next frame"""
    out = []
    for ch in text:
        name = {" ": "Space", "\n": "Enter"}.get(ch)
        if name is None:
            name = next(k for k in CENTERS if len(k) == 2 and ch in k and k not in ("^C",))
            if ch == name[1] and ch != name[0]:
                out += tap(frame, *CENTERS["Shift"]); frame += step
        out += tap(frame, *CENTERS[name]); frame += step
    return out, frame

def device_shell(top):
    """the Caanoo's BusyBox from the backup, and a wrapper per applet (themes-src/test.sh's way)"""
    root = os.path.join(top, "root"); os.makedirs(root)
    wanted = ["bin/busybox", "lib/ld-2.7.so", "lib/libc-2.7.so", "lib/ld-linux.so.3", "lib/libc.so.6"]
    with tarfile.open(DUMP) as t:
        names = t.getnames()
        wanted += [n for n in names if n.startswith(("lib/libm.", "lib/libm-", "lib/libcrypt"))]
        for n in wanted:
            t.extract(n, root, filter="tar")
    bb = os.path.join(root, "bin", "busybox")
    help_ = subprocess.run([QEMU, "-L", root, bb], capture_output=True, text=True, env=dict(os.environ, LC_ALL="C")).stdout
    applets = help_.split("defined functions:")[1].replace("\n", " ").replace("\t", " ")
    applets = [a.strip() for a in applets.split(",") if a.strip()]
    bindir = os.path.join(top, "bin"); os.makedirs(bindir)
    for a in applets:
        p = os.path.join(bindir, a)
        open(p, "w").write('#!/bin/sh\nLC_ALL=C exec "%s" -L "%s" "%s" %s "$@"\n' % (QEMU, root, bb, a))
        os.chmod(p, 0o755)
    sh = os.path.join(top, "ash")
    open(sh, "w").write('#!/bin/sh\nLC_ALL=C exec "%s" -L "%s" "%s" ash "$@"\n' % (QEMU, root, bb))
    os.chmod(sh, 0o755)
    return sh, bindir, help_.splitlines()[0]

def kctrl(frame, ch):
    """Ctrl and a letter on the USB keyboard"""
    return [ev(frame, 1, K_CTRL, 1)] + kpress(frame, KMAP_CODE[ch]) + [ev(frame + 2, 1, K_CTRL, 0)]

def run(top, name, frames, btn, touch, shots, sh, bindir, kbd=None, pad=None, cwd=None):
    """sh None: no BENCTERM_SHELL, BENCterm picks (the app's BusyBox when cwd is its folder)"""
    out = os.path.join(top, name)
    os.makedirs(out)
    home = os.path.join(top, "sd"); os.makedirs(home, exist_ok=True)
    for fn, evs in (("btn.ev", btn), ("ts.ev", touch), ("kbd.ev", kbd or []), ("pad.ev", pad or [])):
        evs = sorted(evs, key=lambda e: struct.unpack_from("<i", e)[0])
        open(os.path.join(out, fn), "wb").write(b"".join(evs))
    env = dict(os.environ, BENCTERM_FB=os.path.join(out, "fb"), BENCTERM_EV=os.path.join(out, "btn.ev"),
               BENCTERM_TS=os.path.join(out, "ts.ev"), BENCTERM_CAL=os.path.join(out, "nocal"),
               BENCTERM_FRAMES=str(frames), BENCTERM_DUMP=out, BENCTERM_SHOTS=",".join(map(str, shots)),
               BENCTERM_HOME=home, PATH=bindir + ":/usr/bin:/bin", LC_ALL="C")
    if sh: env["BENCTERM_SHELL"] = sh
    else: env.pop("BENCTERM_SHELL", None)
    if kbd is not None: env["BENCTERM_KBD"] = os.path.join(out, "kbd.ev")
    if pad is not None: env["USBIN_PAD"] = os.path.join(out, "pad.ev")
    p = subprocess.run([QEMU, "-cpu", "arm926", BIN], env=env, capture_output=True, text=True, timeout=600, cwd=cwd)
    open(os.path.join(out, "log.txt"), "w").write(p.stderr)
    for s in shots:
        ppm = os.path.join(out, "frame_%05d.ppm" % s)
        if os.path.exists(ppm):
            subprocess.run(["magick", ppm, ppm[:-4] + ".png"], check=False)
    return p.returncode, p.stderr, out

def text(out, f):
    p = os.path.join(out, "text_%05d.txt" % f)
    return open(p).read() if os.path.exists(p) else ""

def pixel(out, f, x, y):
    d = open(os.path.join(out, "frame_%05d.ppm" % f), "rb").read()
    off = len(d) - 320 * 240 * 3 + (y * 320 + x) * 3
    return tuple(d[off:off + 3])

def main():
    top = tempfile.mkdtemp(prefix="bencterm-test.", dir=os.environ.get("TMPDIR"))
    sh, bindir, version = device_shell(top)
    print("shell:", version)

    # 1: typing: Shift, symbols, Enter; ^C stops a command; Ctrl then a letter
    touch, f = type_text(90, "echo A$((6*7)) ok\n")
    shot1 = f + 45
    t2, f = type_text(shot1 + 5, "sleep 30\n")
    touch += t2
    touch += tap(f + 30, *CENTERS["^C"]); f += 60
    t2, f = type_text(f, "echo after\n")
    touch += t2
    shot2 = f + 45
    touch += tap(shot2 + 5, *CENTERS["Ctrl"]) + tap(shot2 + 10, *CENTERS["dD"])   # Ctrl-D: exit
    code, log, out = run(top, "1", shot2 + 120, [], touch, [shot1, shot2], sh, bindir)
    check("shell " in log and "/dev/pts/" in log, "a shell on a pseudo-terminal (%s)" % [l for l in log.splitlines() if "shell " in l][:1])
    t = text(out, shot1)
    check("echo A$((6*7)) ok" in t and "\nA42 ok\n" in t, "typed with Shift and symbols; the shell answered A42")
    t = text(out, shot2)
    check("sleep 30" in t and "\nafter\n" in t, "^C stopped sleep 30, and the next command ran")
    check(code == 0 and "the shell ended" in log, "Ctrl, then d: the shell exits and BENCterm with it (exit %d)" % code)

    # 2: forty lines; the keyboard away (its corner key) and back (Y); dragging back
    touch, f = type_text(90, "i=0; while [ $i -lt 40 ]; do echo line$i; i=$((i+1)); done\n", step=3)
    full = f + 120                                    # the output, the whole screen's text
    touch += tap(full - 60, *CENTERS["Hide"])
    back = full + 30
    btn = key(full + 5, Y)                            # back up: the text slides with it
    touch += drag(back + 10, 160, 40, 100)           # 5 lines back
    dragged = back + 30
    t2, f = type_text(dragged + 10, "exit\n")
    touch += t2
    code, log, out = run(top, "2", f + 90, btn, touch, [full, back, dragged], sh, bindir)
    t = text(out, full)
    check("keyboard 0" in t and "line39" in t and "scrollback 0" not in t, "40 lines: the screen scrolled; the keyboard away")
    bg = pixel(out, full, 2, 236)
    check(bg != (0x0b, 0x1a, 0x0f) and any(pixel(out, full, x, 230) != pixel(out, full, 2, 236) for x in range(1, 60)),
          "the text goes down to the bottom with the keyboard away")
    t = text(out, back)
    check("keyboard 114" in t, "Y brought the keyboard back")
    above = [pixel(out, back, x, KB_TOP - 6) for x in range(1, 60)]          # the prompt's line, just above the keys
    check(len(set(above)) > 1, "the last line (the prompt) slid up with it, just above the keys")
    check(pixel(out, dragged, 300, 6) != pixel(out, back, 300, 6), "dragging the text shows the lines back (the mark top right)")
    check(code == 0, "exit quits (exit %d)" % code)

    # 3: BusyBox vi: a file opened, text put in, Esc (HELP II), :wq, then cat
    touch, f = type_text(90, "vi note.txt\n")
    t2, f = type_text(f + 60, "iBENCO vi test")
    touch += t2
    in_vi = f + 30
    btn = key(in_vi + 5, 297)                         # HELP II: Esc
    t2, f = type_text(in_vi + 20, ":wq\n")
    touch += t2
    t2, f = type_text(f + 60, "cat note.txt\n")
    touch += t2
    done = f + 45
    t2, f = type_text(done + 5, "exit\n")
    touch += t2
    code, log, out = run(top, "3", f + 90, btn, touch, [in_vi, done], sh, bindir)
    t = text(out, in_vi)
    check("BENCO vi test" in t and "note.txt" in t and t.count("\n~") >= 5, "vi draws its screen (the ~ lines, the file's name)")
    check(len(set(pixel(out, in_vi, x, 6) for x in range(1, 80))) > 1, "with the keyboard up, the line being edited (the top) shows")
    t = text(out, done)
    check("cat note.txt\nBENCO vi test\n" in t, "Esc, :wq wrote the file; cat shows it")
    check(code == 0, "vi run ends cleanly (exit %d)" % code)

    # 4: a USB keyboard: Shift, a held key's repeats, Caps Lock, Ctrl-C, Up for the last command
    kbd, f = ktype(90, "echo Hi ")
    kbd += kpress(f, KMAP_CODE["z"], repeats=2); f += 5               # zzz
    kbd += kpress(f, K_CAPS); f += 2
    k2, f = ktype(f, " ab")                                           # AB with Caps Lock on
    kbd += k2 + kpress(f, K_CAPS); f += 2
    k2, f = ktype(f, " $((6*7))\n")
    kbd += k2
    first = f + 45
    k2, f = ktype(first + 5, "sleep 30\n")
    kbd += k2
    kbd += [ev(f + 30, 1, K_CTRL, 1)] + kpress(f + 30, KMAP_CODE["c"]) + [ev(f + 32, 1, K_CTRL, 0)]
    f += 60
    kbd += kpress(f, K_UP) + kpress(f + 10, K_UP) + kpress(f + 20, K_ENTER)   # Up twice: the echo again
    again = f + 70
    k2, f = ktype(again + 5, "i=0; while [ $i -lt 30 ]; do echo $i; i=$((i+1)); done\n")   # a scrollback to page
    kbd += k2
    filled = f + 60
    kbd += [ev(filled + 5, 1, K_SHIFT, 1)] + kpress(filled + 5, K_PGUP) + [ev(filled + 7, 1, K_SHIFT, 0)]
    paged = filled + 15
    k2, f = ktype(paged + 5, "exit\n")
    kbd += k2
    code, log, out = run(top, "4", f + 90, [], [], [first, again, filled, paged], sh, bindir, kbd=kbd)
    check("keyboard: " in log, "the keyboard was found (%s)" % [l for l in log.splitlines() if "keyboard:" in l][:1])
    t = text(out, first)
    check("echo Hi zzz AB $((6*7))" in t and "\nHi zzz AB 42\n" in t, "typed: Shift, a held key repeating, Caps Lock")
    check("keyboard 0" in t, "the first key tucked the touch keyboard away")
    t = text(out, again)
    check("sleep 30" in t and t.count("Hi zzz AB 42\n") == 2, "Ctrl-C stopped sleep; Up, Up, Enter ran the echo again")
    t = text(out, paged)
    check("scrollback 0" not in text(out, filled) and pixel(out, paged, 300, 6) != pixel(out, filled, 300, 6),
          "Shift+PgUp pages back (the mark top right)")
    check(code == 0, "exit quits (exit %d)" % code)

    # 5: a USB pad (common/usbin.h): its left face button is A, Enter here
    kbd, f = ktype(90, "echo pad$((1+1))")
    pad = key(f + 10, 0x120)
    done = f + 60
    k2, f = ktype(done + 5, "exit\n")
    kbd += k2
    code, log, out = run(top, "5", f + 90, [], [], [done], sh, bindir, kbd=kbd, pad=pad)
    check("usb: pad test pad" in log and "\npad2\n" in text(out, done), "a USB pad's A is Enter (pad2)")
    check(code == 0, "exit quits (exit %d)" % code)

    # 6: the app's own tools (extra/build_tools.sh), started as the .gpe does: from
    # the app's folder, no BENCTERM_SHELL. The ARM programs BENCterm runs need
    # this PC's binfmt qemu (the Caanoo runs them itself).
    appdir = os.path.realpath(os.path.dirname(BIN))
    if not os.path.exists(os.path.join(appdir, "bin", "busybox")):
        print("skip  6: no bin/busybox (run extra/build_tools.sh)")
    elif not os.path.exists("/proc/sys/fs/binfmt_misc/qemu-arm"):
        print("skip  6: this PC runs no ARM programs by itself (binfmt qemu-arm)")
    else:
        kbd, f = ktype(90, "nano n.txt\n")
        k2, f = ktype(f + 120, "BENCO nano")
        kbd += k2
        in_nano = f + 40
        kbd += kctrl(in_nano + 5, "o")                    # ^O: write out, Enter: the name it offers
        kbd += kpress(in_nano + 45, K_ENTER)
        saved = in_nano + 90
        kbd += kctrl(saved + 5, "x")                      # ^X: exit
        k2, f = ktype(saved + 60, "xxd n.txt; echo $TERM; printf 'b\\na\\n' | sort | tac; echo ${HOME##*/}\n")
        kbd += k2
        done = f + 90
        k2, f = ktype(done + 5, "exit\n")
        kbd += k2
        code, log, out = run(top, "6", f + 90, [], [], [in_nano, saved, done], None, "/nonexistent", kbd=kbd, cwd=appdir)
        check("bin/busybox on /dev/pts/" in log and "terminfo/b/bencterm" not in log and "terminfo " + appdir in log,
              "the app's BusyBox is the shell; its terminfo found (%s)" % [l for l in log.splitlines() if "shell " in l][:1])
        t = text(out, in_nano)
        check("GNU nano" in t and "BENCO nano" in t and "^X Exit" in t, "nano draws its screen: the title, the text, its keys")
        t = text(out, saved)
        check("Wrote 1 line" in t, "^O, Enter: nano wrote the file")
        t = text(out, done)
        check("00000000: 4245 4e43 4f20 6e61 6e6f 0a" in t and "\nbencterm\nb\na\nsd\n" in t,
              "xxd shows the file; TERM is bencterm; sort, tac and ${HOME##*/} with no PATH to them")
        check(code == 0, "exit quits (exit %d)" % code)

    print("ALL OK" if not fails else "FAILED: %d" % len(fails))
    # the folder is kept only when a check fails (or KEEP=1): /tmp is RAM and fills
    if fails or os.environ.get("KEEP") == "1":
        print("screens and logs kept in", top)
    else:
        def writable(func, path, exc):     # extracted firmware can be read-only
            os.chmod(os.path.dirname(path), 0o700); os.chmod(path, 0o700); func(path)
        shutil.rmtree(top, onexc=writable) if sys.version_info >= (3, 12) else shutil.rmtree(top, onerror=writable)
    return 1 if fails else 0

sys.exit(main())
