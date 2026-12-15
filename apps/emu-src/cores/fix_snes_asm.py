#!/usr/bin/env python3
"""Make Snes9x 2002's inline assembly safe for a current GCC.

    fix_snes_asm.py SRC_DIR OUT_DIR

Copies every .c/.h/.S of SRC_DIR to OUT_DIR (only files whose content changes
are rewritten, so the build stays incremental), fixing two mistakes in the ARM
renderer's __asm__ statements, written for old compilers that forgave them:

1. Operands the assembly changes (post-increment `[%[p]], #2`, write-back `]!`,
   `subs %[c], ...`) are declared as inputs. GCC may assume an input register
   still holds its value afterwards; GCC 14 at -O3 strength-reduces the per-line
   pointers of the color-math loops into such registers, which then drift past
   the end of the depth buffer: Kirby's Avalanche crashed (2026-12-12). Each
   such input becomes a read-write operand ("+r") on its own temporary.
2. They store to the screen and depth buffers without saying so: every
   statement gets a "memory" clobber.

Plus small source fixes (PATCHES) for building with PocketSNES's assembly CPU
and sound cores (ASMCPU, ASM_SPC700), which nobody had built in years.

Prints what it changed."""
import os, re, sys

SRC, OUT = sys.argv[1], sys.argv[2]
NOT_WRITTEN = re.compile(r"^(cmp|cmn|tst|teq|str|stm|b|bl|bx|pld|push)", re.I)


def split_top(s, sep):
    """Split s at sep outside strings and brackets."""
    parts, cur, depth, q, i = [], "", 0, False, 0
    while i < len(s):
        ch = s[i]
        if q:
            cur += ch
            if ch == "\\":
                cur += s[i + 1]; i += 1
            elif ch == '"':
                q = False
        elif ch == '"':
            q = True; cur += ch
        elif ch in "([{":
            depth += 1; cur += ch
        elif ch in ")]}":
            depth -= 1; cur += ch
        elif ch == sep and depth == 0:
            parts.append(cur); cur = ""
        else:
            cur += ch
        i += 1
    parts.append(cur)
    return parts


def strip_comments(s):
    s = re.sub(r"//[^\n]*", "", s)
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    return s.replace("\\\n", " ").replace("\n", " ")


def operands(section):
    ops = []
    for op in split_top(strip_comments(section), ","):
        op = op.strip()
        if not op:
            continue
        m = re.match(r'\[(\w+)\]\s*("[^"]*")\s*\((.*)\)\s*$', op, re.S)
        if not m:
            return None                     # positional or odd: leave the statement alone
        ops.append([m.group(1), m.group(2), m.group(3).strip()])
    return ops


def written(code, name):
    n = r"%\[" + name + r"\]"
    if re.search(r"\[" + n + r"\]\s*,", code):           # post-indexed: [%[n]], #...
        return True
    if re.search(r"\[" + n + r"[^\]]*\]!", code) or re.search(n + r"\s*!", code):
        return True
    for m in re.finditer(r"(\w+)\s+" + n + r"\s*,", code):  # first operand of an instruction
        if not NOT_WRITTEN.match(m.group(1)):
            return True
    return False


def fix_file(text, fname):
    out, pos, changes = [], 0, 0
    for m in re.finditer(r"__asm__\s*(?:__volatile__|volatile)?\s*\(", text):
        if m.start() < pos:
            continue
        i, depth, q = m.end(), 1, False
        while depth:
            ch = text[i]
            if q:
                if ch == "\\":
                    i += 1
                elif ch == '"':
                    q = False
            elif ch == '"':
                q = True
            elif ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            i += 1
        body = text[m.end():i - 1]
        parts = split_top(body, ":")
        if len(parts) < 3:
            continue
        code = parts[0]
        outs, ins = operands(parts[1]), operands(parts[2])
        clob = strip_comments(parts[3]).strip() if len(parts) > 3 else ""
        if outs is None or ins is None:
            continue
        decls, keep = [], []
        for name, cons, expr in ins:
            if cons.strip('"') == "r" and written(code, name):
                t = "_fx_" + name
                decls.append(f"__typeof__({expr}) {t} = ({expr});")
                outs.append([name, '"+r"', t])
            else:
                keep.append([name, cons, expr])
        if '"memory"' not in clob:
            clob = (clob + ", " if clob else "") + '"memory"'
        fmt = lambda ops: ", ".join(f"[{a}] {b} ({c})" for a, b, c in ops)
        new = f"{m.group(0)}{code}: {fmt(outs)} : {fmt(keep)} : {clob})"
        if decls:
            new = "do { " + " ".join(decls) + " " + new + "; } while (0)"
        line = text.count("\n", 0, m.start()) + 1
        print(f"  {fname}:{line}: {len(decls)} operand(s) made read-write, memory clobber")
        out.append(text[pos:m.start()])
        out.append(new)
        pos = i
        changes += 1
    out.append(text[pos:])
    return "".join(out), changes


# file: [(old, new)], each old must occur exactly once
PATCHES = {
    # apu.c defines a placeholder for the assembly sound core's jump table so the
    # C build links; with the assembly core (spc700a.S) the real one is used
    "apu.c": [("uint32 Spc700JumpTab_15;",
               "#ifdef ASM_SPC700\nextern uint32 Spc700JumpTab_15;\n#else\nuint32 Spc700JumpTab_15;\n#endif")],
    # The sound CPU's idle skip (SPC700_SHUTDOWN): when it reads its ports or timers
    # it notes where (WaitAddress1/2), and a branch back to that spot while nothing
    # has changed stops running it until the CPU writes a port or a timer ticks.
    # libretro's copy lost the noting (Snes9x 1.39 has it in these two functions),
    # so the skip never fired. Without SPC700_SHUTDOWN this changes nothing.
    # PocketSNES's "Audio Performance hack" (notaz's, which DrPocketSnes's menu
    # switches on by setting Settings.APUEnabled and CPU.APU_APUExecuting to 3,
    # its menu code, Ghidra, 2026-12-12): the sound CPU runs once a scanline at
    # H-blank end instead of between every main-CPU instruction, and S9xMainLoop
    # takes its loop without the sound CPU. The core keeps the mode (cpuexec.c,
    # asm_APU_EXECUTE(3)); libretro.c only ever sets 1. The frontend calls this
    # after a game, a reset or a state load (a state sets 1 again).
    "cpuexec.c": [("void S9xClearIRQ(uint32 source)",
                   """void S9xSoundHack(int on)
{
   if (!Settings.APUEnabled) return;
   Settings.APUEnabled = on ? 3 : 1;
   if (CPU.APU_APUExecuting) CPU.APU_APUExecuting = Settings.APUEnabled;
}

void S9xClearIRQ(uint32 source)""")],
    # Fast sound (2026-12-13; the frontend's Echo and Sound smoothing settings
    # since 2026-12-14): no echo, no sample smoothing. DisableSoundEcho is honored by S9xSetEchoEnable
    # (soundux.h); called again after a state load (the frontend's core_started).
    "soundux.c": [("void S9xFixSoundAfterSnapshotLoad(void)",
                   """void S9xFastSound(int no_echo, int no_smoothing)
{
   Settings.DisableSoundEcho = no_echo ? TRUE : FALSE;
   Settings.InterpolatedSound = no_smoothing ? FALSE : TRUE;
   S9xSetEchoEnable(APU.DSP [APU_EON]);
}

void S9xFixSoundAfterSnapshotLoad(void)""")],
    # ... and the mix at 22050 Hz, the rate the Caanoo plays, instead of 32040
    # (fewer samples to mix, none to resample): libretro.c, copied to
    # build/.../libretro/ by a second run of this script, takes it from the
    # snes9x2002_fast_sound option when a game loads
    "libretro.c": [
        ("#define AUDIO_SAMPLE_RATE       32040",
         "static unsigned audio_sample_rate = 32040;   /* 22050 with Fast sound (Caanoo) */\n"
         "#define AUDIO_SAMPLE_RATE audio_sample_rate"),
        ("""   so.stereo = Settings.Stereo;
   S9xSetPlaybackRate(Settings.SoundPlaybackRate);""",
         """   so.stereo = Settings.Stereo;
   {
      struct retro_variable fs = {"snes9x2002_fast_sound", NULL};
      int fast = environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &fs) && fs.value && !strcmp(fs.value, "enabled");
      audio_sample_rate = fast ? 22050 : 32040;
      Settings.SoundPlaybackRate = audio_sample_rate;
   }
   S9xSetPlaybackRate(Settings.SoundPlaybackRate);"""),
    ],
    "apumem.h": [
        ("""   if (Address >= 0xf0 && IAPU.DirectPage == IAPU.RAM)
   {
      if (Address >= 0xfd)
      {
         uint8 t = IAPU.RAM [Address];""",
         """   if (Address >= 0xf0 && IAPU.DirectPage == IAPU.RAM)
   {
#ifdef SPC700_SHUTDOWN
      if ((Address >= 0xf4 && Address <= 0xf7) || Address >= 0xfd)
      {
         IAPU.WaitAddress2 = IAPU.WaitAddress1;
         IAPU.WaitAddress1 = IAPU.PC;
      }
#endif
      if (Address >= 0xfd)
      {
         uint8 t = IAPU.RAM [Address];"""),
        ("""   if (Address <= 0xff && Address >= 0xf3)
   {
      if (Address == 0xf3)
         return (S9xGetAPUDSP());""",
         """   if (Address <= 0xff && Address >= 0xf3)
   {
#ifdef SPC700_SHUTDOWN
      if ((Address >= 0xf4 && Address <= 0xf7) || Address >= 0xfd)
      {
         IAPU.WaitAddress2 = IAPU.WaitAddress1;
         IAPU.WaitAddress1 = IAPU.PC;
      }
#endif
      if (Address == 0xf3)
         return (S9xGetAPUDSP());"""),
    ],
}

os.makedirs(OUT, exist_ok=True)
total = 0
for f in sorted(os.listdir(SRC)):
    if not f.endswith((".c", ".h", ".S")):
        continue
    text = open(os.path.join(SRC, f), encoding="latin-1").read()
    for old, rep in PATCHES.get(f, []):
        assert text.count(old) == 1, (f, old)
        text = text.replace(old, rep)
    new, n = fix_file(text, f) if f.endswith((".c", ".h")) else (text, 0)
    total += n
    dst = os.path.join(OUT, f)
    if not os.path.exists(dst) or open(dst, encoding="latin-1").read() != new:
        open(dst, "w", encoding="latin-1").write(new)
print(f"fixed {total} asm statements")
