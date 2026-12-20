# Caanoo design rules

What we know about this GPH Caanoo, and the rules anything we build for it
follows. Each fact says how we know it:

- **device**: seen on the hardware (an app's log, a photo, the Button Probe)
- **firmware**: read from the firmware backup (`apps/device backup/dump/`),
  e.g. the menu program's code or the startup scripts
- **untested**: we expect it but haven't seen it happen yet

Update this file whenever a test on the device teaches us something.

## The rules

1. **Never write the Caanoo's internal flash.** Everything we make lives on the
   SD card or in RAM. Without the SD card, the Caanoo must start exactly as GPH
   shipped it. (Decided 2026-12-10.)
2. **Everything is reversible** by the app itself, by a restart, or by taking
   the SD card out.
3. **Fail gracefully.** A missing SD card, a missing or bad file, too little
   memory: skip it, log it, and get back to the menu. Never leave the user at a
   black screen.
4. **Every app returns to the menu** when it's done (see "Apps" below), and
   holds nothing open on the SD card when it does.
5. **Be honest about cost.** If something stays in RAM while games run, say how
   much, where the user decides.
6. **Test with the Caanoo's own shell** before copying anything to the SD card:
   `DEVICE_SH=1 bash apps/themes-src/test.sh`. Bash and the PC's tools hide
   real bugs (see "BusyBox 1.12.4").
7. **Private data stays private.** The firmware backup's user data
   (`userdata.tar`, `mtd2.img`) holds the Wi-Fi name and password in plain
   text, and DumpOS's `log.txt` has the serial number. Only `main_bg.png` and
   `list.png` may be read from the user data; none of it is shared.
8. American spelling in everything we write (color, center).

## Hardware

- CPU: Pollux (ARM926). Kernel Linux 2.6.24. *(firmware)*
- RAM: 128 MB, but the kernel is started with `mem=86M`, so Linux has 86 MB
  and the rest is reserved for the hardware. About 84 MB shows as total, about
  59 MB is free with the menu closed, and about 19 MB more is reclaimable
  cache. **A game gets about 80 MB.** *(device)*
- Screen: `/dev/fb0`, 320×240, 24 bits per pixel, stride 960 bytes, byte
  order **B, G, R**. Write raw frames with `dd`. *(device)*
- Flash *(firmware)*:
  - mtd0, 8 MB: U-Boot 1.1.6 and the kernel
  - mtd1, 88 MB: root file system, yaffs2, read-only
  - mtd2, 32 MB: user data, yaffs2, mounted at `/mnt/ubifs` (it isn't UBIFS,
    despite the name). Holds settings, Wi-Fi profiles and the skin overrides.
    This is internal flash: rule 1 applies.
- SD card: vfat at `/mnt/sd`, mounted with `fmask=0022`, so every file on it is
  executable *(device)*. The menu mounts it **`sync`** *(firmware)*: every write
  goes to the card at once, so writing a file line by line is very slow.
  Write logs to RAM (`/usr/ramfs/`) and copy them to the card once, at the end.

- **The battery is a level, not a capacity** *(from the firmware dump,
  2026-12-13; not tried on the device)*: there is no fuel gauge. The kernel's
  `/dev/pollux_batt` (misc 10,159) gives a 2-byte level from a voltage reading;
  GPH's SDL (`SDL_GetBattryCheck`) just `read()`s it, and the menu clamps it to
  1-4 for `imgcommon/battery_1..4.png`. Nothing counts charge in or out, so no
  percentage or time left exists anywhere; the voltage sags under load (a
  heavy game, 740 MHz) and recovers at rest, so the bars move with that.
  `usr/gp2x/irqbattery` opens the same device and loads `ad7993.ko`, an I2C
  ADC driver (what it measures is not confirmed).

## Input

*(device: Button Probe and the BENCO Themes log, 2026-12-11)*

- Buttons and stick: `/dev/input/event1` ("pollux-analog"). `event0` is the
  touchscreen.
- Looking the device up by name in `/proc/bus/input/devices` found nothing on
  the Caanoo. Fall back to `/dev/input/event1`.
- Key codes: A 288, Y 289, B 290, X 291, L 292, R 293, HOME 294, HELP I 296,
  HELP II 297. Value 1 is pressed, 0 is released.
- Face buttons, by position: **X top, A left, B right, Y bottom** *(user,
  2026-12-12)*: the SNES's layout with other letters (SNES X, Y, A, B).
- Stick: absolute axis 0 is left (low) to right (high); axis 1 is up (low) to
  down (high). Center about 128, range about 34 to 255. It's noisy: latch a
  direction past a threshold (BENCO Themes uses below 80 / above 176), and
  release it only back near the center (100 to 156).
- An event is 16 bytes: seconds (4), microseconds (4), type (2), code (2),
  value (4). Read one with `dd bs=16 count=1`, then `od -d` gives 8 numbers,
  **zero-padded** (see below).
- **The touchscreen** (resistive) is `/dev/input/event0`, read through tslib
  *(firmware: `/etc/profile` exports `TSLIB_TSDEVICE=/dev/input/event0`,
  `TSLIB_CONFFILE=/etc/tslib/ts.conf-input`, `TSLIB_CALIBFILE=/etc/pointercal`;
  ts.conf-input: `module_raw input`, `pthres pmin=1`, `variance delta=30`,
  `dejitter delta=100`, `linear`)*. So the raw events are the input layer's
  (ABS_X 0, ABS_Y 1, ABS_PRESSURE 24, BTN_TOUCH 330, then EV_SYN), and
  `/etc/pointercal` maps them to the screen as tslib's `linear` module does:
  for the file's `a b c d e f s`, x = (c + a·X + b·Y) / s and
  y = (f + d·X + e·Y) / s. `/etc/pointercal` links to `/mnt/ubifs/etc/pointercal`
  (the user's own calibration, internal flash: read it, never write it); the
  firmware's default is `21894 60 -616380 12 17036 -1178156 65536` (raw about
  28-983 across, 69-988 down: a 10-bit reading). **Read this way it works**
  *(device, BENCO MIDI, 2026-12-12: about 60 taps on buttons, list rows and
  the seek bar all landed where meant, with the user's own pointercal, which
  differs from the default)*. What it sends: a press is ABS_X, ABS_Y,
  BTN_TOUCH 1, ABS_PRESSURE **1** (pressure is only 0 or 1), SYN; then an
  X, Y, SYN every ~30 ms while held; a release is BTN_TOUCH 0, ABS_PRESSURE
  0, SYN (and a few empty SYNs). Raw values seen: X 241-913, Y 194-862. A
  quick tap is only 2-3 samples: don't discard the first samples of a press.

## BusyBox 1.12.4

The whole userland is BusyBox 1.12.4 (2010). The shell is its `ash`. *(firmware, device)*

- **`od` pads numbers with zeros**: `00293`, not `293`. Comparing that as text
  (`[ "$7" = 293 ]`) never matches, and in `$(( ))` a leading zero means octal
  (`00054` is 44). Always pass `od` output through `awk` (`$i + 0` or
  `printf "%d"`) first. This froze BENCO Themes on the device: every button
  was read and none recognized. *(device, 2026-12-11)*
- `wc` pads its output with spaces: strip them (`tr -d ' '`).
- No arrays, no `${var//a/b}`, no `$'...'`, no `[[ ]]`. `local` works.
- No `tac`. `busybox --list` doesn't exist; the applet list is in the help text.
- `grep` on binary files is unreliable: use `strings | grep`.
- `grep -x` (whole-line match) doesn't behave like GNU grep's: compare with
  `[ "$a" = "$b" ]` or anchor with `^...$` instead.
- Its C library (glibc 2.7) crashes under qemu unless `LC_ALL=C` is set (only
  matters for testing on a PC).
- **Every program start is expensive** on the 533 MHz CPU (each `ls`, `grep`,
  `cp`, `wc`, `dd`...). Keep per-file work to shell built-ins (`case`, `[`,
  variables) and run programs once per folder, not once per file. BENCO
  Themes went from ~2,300 program starts per apply to 119. *(device,
  2026-12-11: the old version took minutes)*
- Anything slow gets a progress bar: users switch it off after a few seconds
  of a still screen (BENCO Themes draws prebuilt bar frames with one `dd`).
- Test any script with the real thing: the test harness's `DEVICE_SH=1` mode
  runs this BusyBox from the backup under `qemu-arm-static`. It's slow (each
  command starts an emulated BusyBox), so it gets a longer time limit.
- **A newer BusyBox can live on the SD card**, never in place of this one:
  BENCterm ships 1.38.0 (static, musl) in `apps/bencterm/bin/`. FAT holds
  no symlinks, so it's built as a standalone shell (applets run inside it,
  or through `/proc/self/exe`) and run as `sh`. It leaves out the flash and
  UBI tools, so nothing typed in BENCterm can write the internal flash.
  Scripts the menu runs (`.gpe`) still get 1.12.4: write them for that one.
  *(qemu, 2026-12-13; not yet on the device)*

## Apps

*(device, firmware)*

- Launcher entries: one `<name>.ini` in the SD card's `apps/` folder (the
  Apps list) or `game/` folder (the Games list; the menu reads
  `/mnt/sd/game` the same way, *firmware*): `[info]` with `name`, `path` (relative to that folder), `icon`,
  `title`, and optionally `group`. Icon 22×25 RGBA; banner 305×57 RGB, and the
  menu hides the banner's left ~50 px.
- **An entry shows only if its `.ini` has a folder of the same name** next
  to it *(device, 2026-12-12: `game/snes_bench.ini` pointing into `snes/`
  didn't show; every entry that shows has one; again 2026-12-13:
  `apps/emubench.ini` and `emutrain.ini` pointing into `emulab/` didn't
  show, so each got its own folder)*. Two entries can't share one folder.
- A `.gpe` can be a shell script (`#!/bin/sh`). It runs as root, with the app's
  folder as its working directory.
- An app **replaces** the menu process: the menu isn't running while an app
  runs. To go back, an app ends with `cd /usr/gp2x; exec ./gp2xmenu` (no
  `--boot`). Restore the original stdout/stderr first if they were redirected.
- The menu unmounts `/mnt/sd` for USB mode, so nothing may keep a file open, or
  a working directory, on the SD card in the background (`cd /`, close file
  descriptors, log background work to RAM).

## Native programs

- **No Caanoo toolchain is needed**: a static ARM program with no C library
  runs on the 2.6.24 kernel without touching the firmware's libraries. Build
  it with `arm-none-eabi-gcc -marm -march=armv5te -mfloat-abi=soft
  -nostdlib -static`, with your own `_start` and system calls (ARM EABI:
  number in r7, `svc 0`). MATCH FILED does this (`apps/matchfiled-src/src/rt.c`).
  *(device, 2026-12-12: MATCH FILED runs and "plays well": the program
  starts, the screen and the stick and buttons work. Sound and the logged
  frame time not yet reported.)*
- Why not link against the firmware: its glibc is 2.7, too old for a modern
  compiler's headers; a modern static glibc refuses kernels this old. *(firmware)*
- **Bigger programs (emulators): static musl.** `apps/emu-src/toolchain/`
  builds musl 1.2.5 with `arm-none-eabi-gcc` and wraps it as `mcc`. Under
  qemu with `-r 2.6.24`: memory, clock, threads, generated code all work
  *(qemu; on the device it first crashed at start-up: see the ELF headers
  rule below; rerun pending)*.
- **A whole C++ library (exceptions, RTTI, threads): a real
  `arm-linux-musleabi` GCC.** `mcc`/`mcxx` have none of it; OpenRCT2 needs
  it all. `apps/rct2-src/xtc/` builds GCC 15.1 with musl 1.2.5 through
  musl-cross-make (ARMv5TE, soft float); on a GCC 16 host it needs
  `-fno-char8_t` for the host's C++. Its TLS is real (`__aeabi_read_tp`
  through the kernel's helper), so no `emutls.c` *(qemu `-r 2.6.24`,
  2026-12-17: exceptions, RTTI, `thread_local`, threads; device
  2026-12-18: a static OpenRCT2 built with it ran three times, exit 0)*.
- **Check unaligned accesses with `/proc/cpu/alignment`'s User count**,
  read before and after a run. The mode is "ignored", so the kernel doesn't
  fix a program's unaligned access, and qemu doesn't trap them at all
  *(device, 2026-12-18: User 0 before and after OpenRCT2; Word 4 and System 4
  are the kernel's own)*.
- **Many small files on the card waste a cluster's slack each**: 652 files
  of 57.7 MB on the PC took 70.5 MB on the card, about 20 KB a file. Pack
  small files into one *(device, du, 2026-12-18)*.
- **OpenRCT2 on the device, per 320x240 frame**: generate (building the
  picture list) is 7-8 times slower than under qemu, draw 4-6, the tick 6.7:
  qemu underestimates pointer-chasing code most *(device, 2026-12-18)*.
- **A 10 ms `ITIMER_PROF` fires every 20 ms**: the kernel runs at 100 Hz and
  rounds the interval up a tick. Count a SIGPROF sample as 20 ms of CPU
  *(device, 2026-12-18: 2,382 samples against 48.0 s of getrusage CPU)*.
- **2.6.24 has no `statx`**: musl 1.2.5 tries it and falls back to
  `fstatat64` (time64 ABI, `__fstatat_time64` in a profile) *(qemu strace and
  the device's profile, 2026-12-18)*.
- **`stat` on the card costs about 2.4 ms in a big folder**: vfat finds a
  name by reading the folder, so stat-ing every file of a 1,100-file folder
  takes seconds, mostly system time. Look names up once, keep an index, or
  stat folders instead of files *(device, OpenRCT2's object index: 3,800
  files, 8.9 s, 5.7 s of it system time, 2026-12-18)*. Confirmed: with no
  stat per file (`d_type` from `readdir`) the same index took 3.7 s *(device,
  2026-12-19)*.
- **Many small files → one packed file, mapped**: 531 object files opened and
  decoded per load became one 63 MB pack plus an index; loading went from 44 s
  to 14.5 s. Pages of a mapped file on the card still cost wall time (about
  half of what's left: major faults), not CPU *(device, OpenRCT2 test 3,
  2026-12-19)*.
- **Link-time optimization pays on the ARM926**: 14-21% faster frames for
  OpenRCT2 at -O2, though under qemu it looked like 2x *(device, 2026-12-19)*.
- **Nothing shows on screen while a headless test runs from the menu**:
  the menu's last picture stays until the script returns, so tell the
  tester it will look as if nothing started *(device, 2026-12-18)*.
- **A program that needs modern SDL2 can bring its own**: SDL 2.32 built
  static (musl, no X11/GL/ALSA/udev; OSS sound) with its "dummy" video
  driver made the Caanoo's: the window surface XRGB8888, copied as B G R
  rows to `/dev/fb0`; `event0` touch through `/etc/pointercal` as the mouse;
  `event1` buttons and stick as keys. Ask SDL for its software renderer
  (there is no other) and a 32-bit texture. See
  `apps/rct2-src/fix_sdl.py` *(qemu only so far, 2026-12-18: OpenRCT2's GUI
  draws and takes scripted taps, drags and buttons)*.
- **64-bit atomics: link `-latomic`.** Without it a Linux toolchain's libgcc
  does `__sync_*_8` with the kernel's 64-bit compare-and-swap helper (kuser
  version 5, Linux 3.1), and a program that links them prints "A newer kernel
  is required" and exits at start: the Caanoo's kernel helpers are version 3.
  libatomic uses locks instead *(toolchain; checked in the binary, 2026-12-17)*.
- `arm-none-eabi-gcc` has **no real TLS**: `__thread` becomes emulated TLS,
  and libgcc's emulation shares one copy across threads. Link
  `apps/emu-src/toolchain/emutls.c` (mcc does). *(qemu: thread's write showed
  in main's copy before the fix)*
- `arm-none-eabi-gcc` objects use variable-size enums; build musl and
  programs with `-fno-short-enums` (Linux's EABI uses 32-bit enums). The
  linker warns about libgcc's division helpers; they pass no enums.
- **No FPU**: the menu is built for ARMv5T with no floating-point tags
  *(firmware: `readelf -A`)*, and we build soft-float to match. Every float
  operation is a library call of about 100 instructions *(measured under
  qemu)*, so keep floats out of per-pixel and per-sample loops: use integers
  or 16.16 fixed point there.
- **GCC's `__sync_*` atomics need a library on ARMv5** (no LDREX/STREX):
  the calls go to `__sync_fetch_and_add_4` and the like, which a Linux
  toolchain's libgcc builds on the kernel's kuser compare-and-swap
  (0xffff0fc0) and `arm-none-eabi`'s libgcc lacks (link errors). Our
  `toolchain/atomics.c` (`libsync.a`, linked by `mcc`) does the same
  *(2026-12-13, libretro-common in PrBoom; works under qemu, which emulates
  the kuser page; not yet on the device)*.
- **Modern emulator code puts floats in per-sample loops**: check a core's
  profile before blaming the CPU. libretro PrBoom's 2026 Adlib resampler (a
  32-tap float filter per output sample) took over half of Doom's time under
  qemu; in Q15 integers it is 2.3 times faster overall with the same sound
  (85 dB apart) *(qemu, 2026-12-13; `apps/emu-src/cores/fix_prboom.py`)*.
  OpenRCT2's sound mixer is the same story: pitch (double), pan and fades
  (float) on every sample, 5-17% of a CPU under qemu over a busy park, so
  about 35-100% of the Caanoo's; in integers (16.16 pitch step, Q15 gains)
  0.3-3%, music 0.1-0.3%, bit-identical for steady music *(qemu, 2026-12-19;
  `apps/rct2-src/fix_gui.py`, NOTES.md)*. To measure sound under qemu, build
  SDL2 with its disk audio driver (`SDL_AUDIODRIVER=disk`): it plays at the
  real rate into a file, and the sound thread's CPU time
  (`CLOCK_THREAD_CPUTIME_ID` around the callback) gives its share.
- **A soundfont synth works without an FPU** if the per-sample work is
  integer *and* the per-block work avoids soft-float too. BENCO MIDI keeps
  TinySoundFont's voices, envelopes and MIDI rules, and renders in integers:
  16-bit samples kept as they are, a 32.32 position, a Q28 low-pass, Q14
  gains. Integer samples alone weren't enough: per 64-sample block the
  filter's coefficients (double `tan` and divisions) and the pitch (double
  `exp2`) were 70% of the time *(qemu profile)*. Tables fixed it (filter
  coefficients every 16 cents for each Q, interpolated; 2^(cents/1200) in
  Q30), with each voice's state kept in fixed point between blocks: 4 times
  faster. The output is within 43-58 dB of TinySoundFont's float render, and
  the ARM build's output is byte-identical to the PC's *(qemu and PC,
  2026-12-12)*. FluidSynth is all floats per sample (and needs glib): not for
  this CPU. SF3 soundfonts (Ogg Vorbis samples) would need a float Vorbis
  decode of every sample at load: SF2 only. Load on the device at 533 MHz:
  **4-19% of the CPU averaged over a song, peaks 35%**, 64 voices never
  needed lowering *(device, 2026-12-12, 12 songs)*; qemu at 8 times had
  estimated 12-38%. Loading a soundfont from the card: TimGM6mb (6 MB) 1.9 s,
  a 56 MB SF2 12.8 s (about 4.4 MB/s); with the 56 MB one loaded, 25 MB of
  memory was left free.
- Sound: the firmware's SDL plays through `/dev/dsp` (OSS) *(firmware:
  strings in `libSDL-1.2.so`)*. `/dev/dsp` links to `/dev/sound/dsp` (char
  14,3) and `/dev/mixer` to `/dev/sound/mixer` (14,0); the driver is built
  into the kernel ("WM1800 audio driver initialized") *(dump: dev-listing.txt,
  dmesg.txt)*.
- **The sound driver plays stereo only.** Asked for 1 channel, it answers 2
  and plays the data as stereo (mono data comes out at double pitch).
  16-bit stereo at **22050 Hz plays cleanly; 44100 Hz comes out as noise**.
  Default buffer: 8 fragments of 32 KB. `/dev/mixer` READ_VOLUME answers 90;
  READ_PCM and READ_DEVMASK are refused (-EINVAL). *(device, kdiag, 2026-12-12)*
  MATCH FILED was silent because it refused anything but mono; it now
  duplicates its mono mix into stereo.
- **What the kernel gives a program** *(device, kdiag)*: AT_HWCAP 0x197
  (swp, half, thumb, fast_mult, edsp, java: **no VFP, no TLS register**),
  AT_PLATFORM "v5l", kuser helper version 3, and **no AT_RANDOM and no vDSO**
  (both came in later kernels).
- **The kernel does not load ELF headers that lie outside a LOAD segment**, but
  still passes AT_PHDR pointing at them. `arm-none-eabi-ld`'s bare-metal layout
  starts the text at file offset 0x1000, so musl's start-up read of the program
  headers segfaulted before `main` *(device, 2026-12-12)*. qemu-user loads
  them anyway, which hid it. Fix: `apps/emu-src/toolchain/caanoo.ld` (text at
  0x8000 + SIZEOF_HEADERS); `toolchain/check_elf.sh` checks a binary.
- With that fixed, **musl programs run on the device**: 48 MB malloc,
  threads, thread-local storage, screen, buttons, stereo sound all pass
  *(device, System Test, 2026-12-12)*.
- **`__builtin___clear_cache` is a no-op in `arm-none-eabi-gcc`**: code a
  program rewrites keeps running in its old form on the ARM926 (rewritten
  code returned its old value; qemu has no caches and passed). **A direct
  call to `__clear_cache()` is dropped too**: GCC treats that name as the
  same built-in, even with a real function of that name linked in (no call in
  the machine code). `mcc` maps both names to `caanoo_clear_cache()` in
  `toolchain/cacheflush.c`, Linux's ARM cacheflush call (0x0f0002), and
  `tests/build_tests.sh` checks the calls are in the binary *(device,
  2026-12-12: rewritten code now returns its new value; System Test ALL OK)*.
  Every recompiler needs this.
- **Old ARM inline assembly breaks under GCC 14.** Emulator cores written
  for old compilers change registers they declare as plain inputs
  (`[%[p]], #2`, `]!`, `subs %[c]`). GCC 14 at `-O3` keeps loop pointers in
  such registers, so they drift: Snes9x 2002 read past its depth buffer and
  crashed Kirby's Avalanche after about 28 s *(device: segfault; qemu: same
  crash, gone after the fix)*. `cores/fix_snes_asm.py` makes those operands
  read-write (`"+r"` on a temporary) and adds `"memory"` clobbers, at build
  time, on a copy of the sources (87 of the core's 97 statements). No change
  in speed under qemu. Check any new core's asm the same way.
- **Our emulators log crashes**: signal, pc, lr, registers, and code addresses
  found on the stack, to `log.txt`; then they stop the sound and exit. The
  build keeps an unstripped copy (`apps/emu-src/cores/build/<name>.elf`):
  `arm-none-eabi-addr2line -f -e <elf> <address>` names the function.
- **The CPU clock** (PLL0 of the Pollux, at physical 0xC000F004 through
  `/dev/mem`): PocketSNES 7.2.0 sets it as PDIV 20, MDIV = MHz x 20 / 27
  (27 MHz crystal), SDIV 0, then sets bit 15 of 0xC000F07C and waits for it
  to clear; afterwards it re-sets the sound rate (DSP_SPEED), so the sound's
  clock moves with it. The user's PocketSNES runs at 780 MHz (normal: 533)
  and its sound plays too high there *(from PocketSNES's code and the user,
  2026-12-12)*. Our emulators: the "CPU speed" setting, the first register
  value put back on quit, crash and game-list restart. The AHB bus divider
  (CLKMODE 0xC000F000, bits 6-9, less one, as notaz's code reads it) is
  raised first if the bus would pass 250 MHz, as notaz does (PocketSNES
  doesn't); logged, put back after the clock. The Caanoo's own CLKMODE
  reads 0x051104c0: CPU = PLL0, bus = CPU / 4 (133 MHz at 531, 194 at
  778): the bus divider never needs raising *(device, 2026-12-12)*.
- **A raised clock outlives the program that raised it.** It stays until
  the power is switched off: a crash whose handler didn't finish left
  778 MHz under every later run, "533" ones included. The crash handler
  puts the clock back before anything else; a game start that finds one of
  our own overclock values in PLL0 puts back the Caanoo's 0x00518a00
  first. (After a power-on PLL0 has also read 0x00518900, 530 MHz: the
  firmware's value varies a little.) Check the logged "CPU loop" rate (about 133 M a second at 531,
  184-199 at 778) before trusting a speed comparison. gpSP crashed once at 780
  MHz (Mega Man Zero, 3 minutes in: garbage in the recompiler's stack
  frame) *(device, 2026-12-12)*: a gpSP bug or the overclock, unknown. At 778 MHz (PLL0
  0x00524100; 533 reads 0x00518a00 = 531) a timed loop ran 1.49x faster, so
  **the system timer doesn't move with the CPU clock**, and **the sound still
  played at 22108 Hz** (asked 22050): the pitch is right, unlike
  PocketSNES's. Mega Man 7's miniboss: full speed (59 frames a second), but
  only 1.25x faster than at 533 (memory doesn't speed up with the CPU)
  *(device, 2026-12-12)*. The Caanoo **rebooted itself** during Chex Quest
  (the Doom player, 780 MHz), after playing well for a while *(device,
  2026-12-13)*: cause unknown (the overclock, the battery, memory...).
  Then **a crash at 780 that only the hardware explains** *(device,
  2026-12-13, Chex Quest, 5 minutes in, frame 10982)*: SIGSEGV at
  `ldr r0, [r2, #184]` in R_StoreWallRange with r2 = 0x44211350 (a heap
  address; the same r2 had just served [r2, #180]), but the fault address
  was 0x04211408: r2 + 184 with bit 30 lost. The register and the address
  disagree, so no program bug did it: **780 MHz is not stable on the user's
  Caanoo** (the memory bus at 195 MHz, 133 at stock, may be the weak part).
  With the reboot and gpSP's crash at 780, a long-session crash or reboot at
  780 is the clock until shown otherwise: try 700. The emulators' CPU speed
  has 740 since (PLL0 MDIV 548: 739.8 MHz, the bus 185 MHz), between 700
  and 780, and is the default where 780 was (PS1, Doom); the setting's key
  became `cpu`, and an old `clock` value is moved over with 780 made 740, to
  be safe (the user, 2026-12-13: "jury's out on whether or not it really is
  safe"). 780 can still be picked. **At 740 there were no more crashes** in a long Chex
  Quest session, but big rooms ran at up to 30 ms a frame (Doom's 35 a
  second needs 28.6) *(device, 2026-12-13)*.
- **The old standalone Chex Quest port has no speed tricks** *(read from its
  files, 2026-12-13; Samurai_Shippo's repack of Pickle's PrBoom-Caanoo
  2.5.0b)*: the same PrBoom 2.5.0 engine as our core, built with GCC 4.2.4
  (debug info left in), drawn through GPH's SDL in its 16-bit mode, no
  clock change, no assembly of its own. Its config turns music off
  (`music_card -1`) and translucency off, and uses the normal screen size
  with the status bar (`screenblocks 10`). Music is the only work it skips
  that ours does.
- **PrBoom's libretro reset is only Doom's End Game** (`retro_reset` calls
  `M_EndGame(0)`): the HOME menu's Reset game behaved oddly in Chex Quest
  *(device, 2026-12-14)*. A core whose reset isn't a fresh start defines
  `CORE_RESET_RESTARTS`, and Reset game execs the program again on the
  same game (same process: emu.gpe's log goes on), as the game list would.
  Every other system does the same when a "Next start" setting (its help
  text says so) changed since the game began; otherwise it's the core's
  reset *(the user, 2026-12-14; `tests/test_reset.sh`)*.
- **Chex Quest's fuzzy sound, once** *(device, 2026-12-14)*: the log of the
  fuzzy run was 10 s (427 frames), quit before any report: no frame times,
  no sound-rate line, no music line. Its profile: memcpy 40% (the title,
  the screen melt and the demo's start copy whole screens). The clock
  check's "CPU loop 126 M at 530" (133 usually) is noise in that check: the
  same values come up in runs with no problem and in the benchmark. Every
  log now ends with "the whole run" (average and worst work, frames over
  their time, the sound queue's lowest point, top-ups, falls behind), and
  Doom's music reports at the end too, so a short run says how it went.
- **Crunchy PS1 sound with nothing wrong in the log** *(device, Mega Man
  Legends, 740 MHz, 2026-12-14)*: twice, the sound queue never ran dry
  (2 and 5 top-ups, the start's usual), so not the old crackle. Earlier
  Legends runs the user didn't call crunchy had Skip lines On; these had
  it Off. Chex Quest's fuzz that went away when the program was started
  again points below the program instead. To tell: the HOME menu's **Save
  sound** writes the last 10 s as the core made it and as the driver got
  it (`logs/sound_<system>_NNN_{core,out}.wav`). Clean files and crunchy sound:
  the driver or the chip. Crunchy files: the emulation.
  The next run measured "sound plays at 21591 Hz" in Legends' slow intro
  and resampled to it (2% fast, and short of data: top-ups); its saved
  sound's silences were 2.1% shorter in the output than in the core's. The
  queue can run dry inside one slow frame with both ends of the measure
  looking fine, so the measure now also needs the queue at every frame's
  start above a quarter, and two measures in a row within 0.5% before it
  resamples. A second Save sound had replaced the first (the loud one):
  the files are numbered now.
- **Final Fantasy II (SNES) only runs right with Snes9x 2002's plain
  settings** *(device, the user, 2026-12-14)*: not with Speed hacks
  (snesadvance.dat), Fast sound or Fast sound CPU. Its text boxes lag at
  740 MHz; the session's profile: SNES CPU about 40%, drawing about 18% (the
  sub-screen for transparency 9%), the copy to the screen 11%, sound 3.5%.
  Fast sound is three settings since (Sound rate, Echo, Sound smoothing),
  to find which part it can't take.
- **The Caanoo's 3D engine and GPH's OpenGL ES** *(firmware dump, 2026-12-14;
  on the device: apps/gputest's log)*: no emulator of ours uses it; the GPU
  Test app (`apps/gputest-src/`) finds out whether it's worth it.
  - Two GL stacks in the firmware. The "lite" one, `/usr/lib/libopengles_lite.so`
    (EGL and GL ES 1.1 in one, C++, glibc), uses `/dev/ga3d` (major 249, built
    into the kernel: it only maps the 3D registers) and `/dev/mem`. The other,
    `libGLESv1_CM.so` + `libOpenEGL.so`, needs `pollux_ogl.ko` (major 247),
    which isn't loaded at boot. Use the lite one.
  - It leaves the machine to `libglport.so` ("GLESOAL_" functions), called
    from `eglCreateWindowSurface`/`eglCreateContext` and `eglTerminate`. GPH's
    maps the 3D registers (physical 0xC001A000, 8 KB, through `/dev/ga3d`), the
    framebuffer (0x05600000, cleared), 8 MB "1D" memory at 0x06000000 (7 told)
    and 32 MB "2D" memory at 0x06800000, clearing both. **32 MB from 0x06800000
    ends at 0x08800000, 8 MB past the 128 MB RAM**: if the high address bits
    are ignored, that clears the kernel. It calls `exit()` on any failure and
    waits for the display for ever. The display: framebuffer ioctls
    0x4008445a ({3,0} first, {3,75} last), 0x402c444e (11 words: the 3D
    picture's layer, {0,0,0,0,320,240,2,4096,1,0,1}), 0x400c444d ({layer, on,
    apply}: {0,1,1} each swap; the cleanup turns layers 0, 1 *and* 2 off),
    0x40104450 (until 0: the new address took; 4 words, the last its fb
    handle). The GL library reads the memory from a struct: registers, a 1D
    count at 4 and {virtual, physical, MB} from 8, a 2D count at 392 and the
    same from 396.
  - **Our own porting layer** (`gputest-src/glport.c`) replaces GPH's: a
    function defined in the program comes first, so the GL library calls ours
    (GPH's library is still loaded, never called; `test.sh` checks the
    loader's bindings). Same steps, but 24 MB of 2D memory (ending at 128 MB),
    failures returned, every step logged, the display wait limited. The test
    also saves the display controller's registers first and puts back what
    changed (also after a crash or 20 s stuck).
  - **Building a glibc program with our arm-none-eabi-gcc**: `-nostdlib`, our
    own `_start` calling `__libc_start_main` (`gputest-src/start.S`), the
    firmware's `.so` files from the dump given to the linker (with
    `ld-linux.so.3`: glibc's symbols need it), `--dynamic-linker=/lib/ld-linux.so.3`,
    `-rpath-link`; hand-written declarations (`glapi.h`), as our headers are
    musl's. `atexit` is in glibc's static `libc_nonshared.a`: call
    `__cxa_atexit(fn, 0, 0)`. The firmware's loader takes our EABI 5 program
    with its EABI 4 libraries. qemu runs it with `-L` an unpacked rootfs;
    the dump's folders unpack read-only (`chmod -R u+w` before removing).
  - **First run on the device** *(2026-12-14, 533 MHz)*: it works and
    draws right (colors, textures and DrawTex read back exact). EGL 1.1,
    "MagicEyes", renderer **VR3520F**, largest texture 512, two configs,
    both 16-bit 565 with a 16-bit depth buffer. Its picture goes to MLC RGB
    layer 0 (CONTROL0 0x4432c100, HSTRIDE 2, VSTRIDE 4096: block memory).
    The library never calls GLESOAL_SetDisplayAddress, and
    eglSwapInterval(0) changes nothing.
    - **Frame times come in steps of ~9.5 ms** (105.9, 52.7, 35.1 a second):
      the library sleeps (GLESOAL_Sleep) while the GPU works, and a sleep
      lasts a whole kernel tick. So the real speeds are higher than measured,
      and our GLESOAL_Sleep could wait less.
    - Drawing costs the CPU nothing (0% busy): 16 textured full screens in
      one step of 28.5 ms (43+ Mpx/s), smoothing free, blending half the
      speed, 4000 small textured triangles in 19 ms (0.7 ms of CPU to submit).
    - **Uploading is the problem**: glTexSubImage2D converts on the CPU at
      ~6 MB/s (100% busy): a 320x240 frame 23 ms, a GBA frame 13.6, a SNES
      frame 18.8. More than our software scaler takes, so GL as it is doesn't
      help scaling an emulator's frames. The way round would be writing
      frames into the texture memory ourselves, in its layout.
    - **Second run** *(2026-12-14, gputest 2)*:
      - **The texture layout**, found by diffing the 2D memory around a
        texture change (every texel found, nothing else changed): 32x32-texel
        tiles of 2x2 quads. Byte offset from the texture's start =
        2 x ((x & 1) | (y & 1) << 1 | (x >> 1 & 15) << 2 | (y >> 1 & 15) << 6
        | (x >> 5) << 10 | (y >> 5) << 16): a tile is 2 KB, tiles follow each
        other along x, and each band of 32 rows is 128 KB on (the 2D memory
        is 4096 bytes wide). A 256x256 texture spanned 912 KB, at physical
        0x06A04000.
      - **Writing frames into it ourselves works**: the GPU drew them right,
        a new frame each time (no stale texture cache). A per-texel table
        write of a 256x224 frame: 5.7 ms through the library's /dev/mem
        O_SYNC mapping (7.3 without O_SYNC, with the cache flush), against
        the library's 19 ms; to ordinary memory it's 1.7 ms. Uncached reads
        of 2D memory: 12.5 MB/s.
      - With our write, a SNES frame written and scaled smooth to 320x240
        fits one beat (9.44 ms, CPU 57%); a GBA frame 4 ms of CPU.
      - **The sleeps weren't the limit**: the library only ever calls
        GLESOAL_Sleep(0) (so a whole tick each). Spinning instead changed
        nothing but the CPU (100%): frame times stay multiples of 9.44 ms
        (105.9 a second) either way. Swaps keep a ~106 Hz beat, likely the
        display's; keep GPH's sleeps (they cost no CPU). So 16 screens of
        texture took between 19 and 28 ms (43-65 Mpx/s).
    - **Third run** *(2026-12-14, gputest 3)*:
      - **The screen refreshes at about 105.4 Hz** (9.49 ms), measured
        without the GPU: layer 1's control written back unchanged with its
        apply bit (bit 4), which clears at the next vsync. So the GPU's
        9.44 ms swap beat is the display's vsync. A 60 Hz game is shown for
        1 or 2 refreshes a frame (1.76 on average).
      - **Writing a frame into a texture**, 256x224, per mapping:
        - table: 5.7 ms;
        - tile writer in C (two rows at a time): 2.35 ms;
        - tile writer in assembly (ldm 4 from each row, stm 8): **1.35 ms**,
          faster than memcpy to ordinary memory (1.62 ms).

        The /dev/mem mapping without O_SYNC is no faster when it isn't
        flushed (the same times), and flushing it costs 1.6 ms: use the
        library's O_SYNC mapping. Every combination drew right.
      - **By eye:** a bar moved at 60 a second by the CPU in the visible
        framebuffer looked jittery; the same through the GPU, at 60 a
        second or at the GPU's own beat, "smooth as butter". Both 60-a-second
        runs logged the same timing (frames 20, 20, 10 ms apart), so the
        difference is the GPU's vsync-locked swap: no tearing.
      - **Our clock seems to step with the 10 ms kernel tick**, at least in
        part: a spin-wait for 16.7 ms steps ended 10 or 20 ms apart, and a
        1.35 ms write timed frame by frame read as 0.42 ms. gettimeofday and
        clock_gettime share the kernel's clock: time short things over many
        repeats, and check emulator pacing (retro.c) against this.
      - getrusage's CPU time is sampled at ticks: work that starts just
        after a tick and ends before the next shows as 0% CPU.
    - **What notaz's Pollux code says about the display** *(picodrive's
      `libpicofe/gp2x/pollux_set.c` and `gp2x/vid_pollux.c`, read
      2026-12-14; untried on the Caanoo)*:
      - **The LCD's timing is set by registers:** DPC 0xC000307C, eight
        16-bit registers (HTOTAL, HSWIDTH, HASTART, HAEND, VTOTAL, VSWIDTH,
        VASTART, VAEND), and the pixel clock's divider at 0xC00031C4
        (bits 4-9, less one). notaz tuned the Wiz's to 120 Hz with them.
        So the refresh is the firmware's choice, not something fixed by
        the panel.
      - **notaz's vsync wait:** poll 0xC000308C bit 10, then write it back
        set.
      - **Page flips:** write layer 1's ADDRESS (0xC000406C) and set
        CONTROL1's bit 4. notaz keeps four 16-bit pictures, from the
        framebuffer's start up to 600 KB past it.
      - **A precise clock: timer 3** (`libpicofe/gp2x/soc_pollux.c`),
        registers at 0xC0001980:
        - +0x44: divider, ((d-1) << 4) | 2 for PLL1;
        - +0x40: clocks, 0x0C on;
        - +0x08: control. Bit 3 runs it, 0x20 clears its interrupt, 0x40
          latches the count, and the low 2 bits select a prescaler (0 is /2).
        - +0x00: the count, read after writing 0x48 | select.

        notaz first checks bit 3 ("timer in use") and puts it all back at
        the end. From PLL1's 261 MHz, /2 /145 is exactly 900 kHz.
      - gputest 4 reads the timing (read only) and tries the flips; gputest 5
        tries timer 3, pacing by it, and the LCD at 60 and 120 Hz.
    - **Fourth run** *(2026-12-14, gputest 4, no GPU)*:
      - **The LCD's timing, read:**
        - registers: HTOTAL 407, HSWIDTH 29, HASTART 67, HAEND 387,
          VTOTAL 262, VSWIDTH 2, VASTART 17, VAEND 257;
        - 0xC00031C4 = 0x0163: source PLL1 (bits 1-3 = 1), divider 23;
        - PLL1 0x0024AE01 = 261 MHz; PLL0 0x00518900 = 530.55 MHz, which is
          the CPU clock at boot: the PLL formula is right.

        That gives an 11.348 MHz pixel clock and a frame of 408 x 263 (the
        totals plus one): **105.75 Hz**. Measured over 300 vsyncs: 105.66 Hz
        (our clock is good to about 0.35% over 2.8 s).
      - **The clock is a 10 ms staircase.**
        - clock_getres(CLOCK_MONOTONIC) says 10 ms.
        - Read as fast as possible, both clocks creep a few microseconds at
          a time, then jump by up to 10 ms at each tick (30 jumps in
          300 ms).
        - gettimeofday even goes back, by up to 1.9 ms; MONOTONIC never does.

        In effect, nothing shorter than a tick can be timed alone. retro.c's
        pacing (spin until now_s() >= next) releases frames on ticks: 20,
        20, 10 ms apart at 60 a second.
      - **0xC000308C read 0x9400**, its bit 10 (notaz's vsync flag) set and
        left set: nothing else clears it, so the kernel doesn't take the
        vsync interrupt.
      - **The four bars, by eye** (each frame a whole 24-bit picture copied):
        1. paced by the clock, copied any time (as the emulators do): torn;
        2. a new frame at the vsyncs (60 out of 105.66: shown 1 or 2
           refreshes, 57 and 182 times), copied mid-screen: torn;
        3. copied just after a vsync: fine;
        4. copied into a second picture (0x05640000) and swapped at a vsync
           (layer 1's ADDRESS, then its apply bit): fine.

        **Tearing is what looked bad, not the uneven timing.** A 24-bit
        copy through /dev/mem O_SYNC took about 3.2 ms; started just after a
        vsync, it stays ahead of the scan.
    - **Fifth run** *(2026-12-14, gputest 5)*:
      - **Timer 3 works and was free.** Before: control 0x03, clocks 0, so
        it wasn't running. 261 MHz / 2 / 145 = 900 kHz exactly; 50 ms by
        the system clock read 50.36 ms by it. The refresh by it is
        9.4559 ms, 105.754 Hz, matching the registers' 105.75.
      - **Pacing 60 frames a second** with 3-11 ms of work each and every
        picture swapped at a vsync, against the ideal 71 frames shown for
        1 refresh and 228 for 2:
        - by the system clock: 97 / 176 / 26 (1, 2, 3 refreshes);
        - by timer 3: 89 / 192 / 18;
        - by timer 3, each swap made halfway through the refresh before
          its own: 71 / 228 exactly.

        By eye the three looked alike: no tearing, a slight stagger (the
        1-and-2 pattern itself).
      - **The LCD retimed:**
        - divider 40, VTOTAL 265: 60.12 Hz;
        - divider 20, VTOTAL 266: 119.80 Hz.

        Both measured as worked out, and both looked normal. 120 Hz looked
        smoother for a bar moving every refresh. The registers write
        straight through, nothing else to apply, and putting them back
        returned 105.75 Hz.
- **Screen sync in the emulators** *(retro.c, 2026-12-14, from gputest 3-5;
  the user, on the device: "this has improved SNES a lot already")*. The setting is Screen sync: On, Swap only,
  Off.
  - Three 16-bit pictures: the framebuffer, then +0x26000 and +0x4C000, all
    inside notaz's 600 KB. A picture is swapped in with layer 1's ADDRESS and
    the apply bit, and before each swap the frontend waits for the last one
    to take.
  - now_s() is timer 3's count, with its wraps (79 minutes) placed by the
    system clock; it writes no state, so any thread may call it.
  - Each swap is made halfway through the refresh before its own.
  - "On" retimes the LCD to k x fps, with k = round(105.75 / fps): 60 fps
    to about 120 Hz, 50 to 100, 35 (Doom) to 105. It uses divider 20-24 and
    VTOTAL 262-272 only, and only if the LCD reads as the Caanoo boots it.
    The game then runs at the screen's pace, and the sound's resampler takes
    the queue steering (a third of the old 1.5%).
  - sync_off (via fb16_off, every way out) and emu.gpe's --screen-reset
    (sync_leftovers) put back the address, the LCD timing and timer 3. A
    leftover timer 3 is recognized by our divider.
  - **First device logs** (2026-12-14):
    - The SNES at 119.80 Hz (divider 20, VTOTAL 266) and 100.58 Hz for a
      50 Hz game (24, 264); the GBA at 119.35 (20, 267). The measured
      refresh matched what was worked out every time.
    - Games that fit in 16.7 ms had 0 late pictures in 600. Heavy stretches
      (Mega Man 7, MMX2, FF6 Advance, about 16.5 ms of work) were late for
      most refreshes, because the CPU is the limit.
    - **Lowering VTOTAL mid-frame makes that frame long.** The next
      program twice found layer 1's apply bit still waiting after 60 ms,
      right after the LCD was put back from 120 Hz. The timing is now
      written just after a vsync (lcd_write).
    - **`/dev/ga3d`'s mmap ignores the offset** (the kernel's code,
      2026-12-14): it always maps the 3D registers, page 0xC001A, uncached
      (C and B cleared), for whatever length is asked. Never map anything
      else through it: a longer mapping reaches past the registers into
      other hardware.
    - GPH's cleanup turns MLC layer 1 (the framebuffer, the menu's screen)
      off (CONTROL1 0x4653d020 -> 0x4653d000); the test's register restore
      put it back.
  - Why it may still not help: Mode 7 and other SNES effects change per
    line, and the PS1's CPU, not its drawing, is often the cost. Its use
    would be scaling and smoothing a finished frame (`glDrawTexiOES`), or the
    PS1's triangles (PCSX ReARMed's `gpu-gles` plugin is GL ES 1.1).
- **Where a PS1 frame's time goes** *(profiles, device logs 2026-12-14,
  gpu_unai)*:
  - **Mega Man Legends** (PS1 CPU 33%, Skip lines on): drawing about 30% of
    the CPU (gpuPolySpanFn 11.7%, poly_4bp asm 9.9%, gpuDrawPolyFT 4%,
    fills, tiles, sprites); bgr555_to_rgb565 6% and memcpy 7.3%. 24% of
    the samples were outside the program: the kernel, CD reads.
  - **Spyro:** drawing about 46% (polygon spans 37%, gpuDrawPolyG/GT 7%);
    bgr555_to_rgb565_512_to_320 6.4%, memcpy 5.4%.

  So the 3D chip could take back a third to a half of a 3D game's CPU
  time.
- **GPU test 6: what the PS1 renderer needs** *(device log 2026-12-14)*:
  - **See-through textures work.** RGBA 5551 and 4444 with the alpha test
    (GL_GREATER 0) show what's behind; 565 is opaque.
  - **Blending:** average, B×(1−F) and the alpha blends work. B+F and
    B+F/4 read back 11-14 too bright in red and blue: dithering is on by
    default (GL), so round 7 compares on and off.
  - **No GL_COMBINE:** RGB_SCALE 2 gives no error and changes nothing. The
    PS1's ×2 brightening must come from drawing twice (round 7) or a
    doubled, clamped vertex color.
  - **Reading back is slow.** glReadPixels 320×240 takes 58 ms in RGBA
    and 44 ms in 565 (the library's own read format: GL_RGB, 565).
    glCopyTexSubImage2D of 256×240 takes 59 ms. A renderer must not use
    either per frame.
  - **Where textures go:** each texture is a rectangle in the 2048-wide
    surface, at a tile start for 32×32 and up. A deleted texture's place
    is reused by the next of its size. A 16×16 texture wasn't at a tile
    start. The direct write's check was itself wrong: it sampled a yellow
    square expecting blue. Round 7 checks it again.
  - **A draw call costs about 65 µs of CPU** (15-16 k a second; 500
    single-quad calls take 33 ms a frame). Round 3 drew 4000 triangles in
    one call with 0.7 ms of CPU. So the PS1 renderer must batch: one call
    per run of polygons with the same texture and blend mode.
- **GPU test 7** *(device log 2026-12-14)*:
  - **Dithering (on by default) made the blends wrong.** With
    glDisable(GL_DITHER) all four PS1 blends read back right and
    even.
  - **×2 brightening works by drawing twice**, the second pass added
    (GL_ONE, GL_ONE): 949a94 for 969696.
  - **Writing a texture's memory ourselves works, even before its first
    draw.** The library keeps no copy of its own: a later glTexSubImage2D
    of a corner changes only the corner.
  - **GL's picture:** two 320×240 buffers in the 2D memory's surface, at
    texel (0, 0) (physical 0x06800000) and (0, 256) (0x06900000). Each swap
    flips between them. They're tiled like textures and the right way up
    (checked at four corner pixels only: the order inside a tile wasn't; see
    the PS1 renderer's first device run).
    Reading one 2 bytes at a time took 9 ms (round 8 tries 128 bytes at a
    time).
  - **Batches (2000 textured, colored quads):** all in one call, 4.9 ms of
    CPU (about 2.4 µs a quad; the rest is the GPU, 105 frames a second);
    256 a call 9.0 ms; 64 a call 15.4; 16 a call 18.4. Binding a texture
    between calls costs nothing measurable. Turning blending on and off
    between calls costs about 100 µs each time.
  - Its first run was ended by the watchdog on the results screen (no
    alarm(0) there), not by a crash.
- **GPU test 8: where a batch's CPU time goes** *(device log 2026-12-14;
  2000 textured, colored 16×16 quads)*:
  - **GL's two pictures move between runs.** They were at texels (0, 0) and
    (512, 0) this time, and (0, 0) and (0, 256) in round 7. A program must
    find them each time (clear to a color, scan the tile starts).
  - **Reading a picture 128 bytes at a time takes 2.0 ms** (one pair of
    texels at a time 9.1; glReadPixels 44).
  - **CPU per quad, all in one call:**
    - client arrays as round 7: 2.38 µs;
    - no color array: 2.00; no texture: 1.90;
    - indices (4 vertices a quad): 2.25;
    - short texel coordinates with a texture matrix: 2.09;
    - GL_FIXED positions and no matrices: 3.31 (slower);
    - **a buffer object made once: 0.14 ms a frame in GL calls, about
      0 µs** (it still draws at 105 a second);
    - a buffer object refilled with glBufferData each frame: 4.74.

    So the cost is the library converting our arrays into the
    GPU's own form (glBufferData does the same, slower). It's not the
    drawing.
  - **64 a call: 18.9 ms**, the same with or without blend function
    changes. The many small calls lose the overlap of the CPU's converting
    with the GPU's drawing: the library seems to wait for the GPU
    between calls.
- **GPU test 9: buffer objects** *(device log 2026-12-14)*:
  - **They draw right**, also moved by the modelview matrix. Moving 2000
    quads each frame costs no CPU: **the VR3520F transforms vertices in
    hardware**.
  - **The data is kept as given, in the 1D memory** (shorts, GL_FIXED,
    color bytes unchanged, e.g. at physical 0x060b11c0). glBufferData just
    copies it there. Client arrays are copied the same way at each draw,
    which is the 2.4 µs a quad.
  - **The command stream** is in the 1D memory too (from about
    0x0600a000), padded with 0x40000004 (a no-op). A draw from buffer
    objects reads
    `f008004b 060b11c0 00000004 40000103 060b11e8 00000004 40400300
    060b11d0 00000008 41000105 f0020040 000a0e01`: each array's physical
    address, its stride and a format word (2 shorts 40000103, 4 bytes
    40400300, 2 fixed 41000105). Matrices go in as floats.
  - glBufferData of 12000 2-short positions took 0.11 ms; of 12000 2-fixed
    texture coordinates, 1.03 ms.
- **GPU test 10: vertices written by us** *(device log 2026-12-14)*:
  - **It works.** A buffer object made once with glBufferData, found in
    the 1D memory by a marker in its first vertex, then written by us each
    frame (memcpy), draws the same as the library's own copy. The
    vertices were interleaved, 12 bytes: 2 shorts of position, 2 shorts
    of texel position (texture matrix 1/32), 4 color bytes.
  - Writing 2000 quads (12000 vertices, 144 KB) takes 1.59 ms (91 MB/s).
    Drawing them in one call: 0.8 ms a frame in GL calls, the write
    included.
  - **A draw call still costs 90-130 µs.** 64 a call took 5.1 ms of CPU
    (32 calls), 16 a call 13.2 (125 calls), and 11.0 when not written.
    Round 11 asks whether that is the library's work or waiting for
    the GPU.
- **GPU test 11: a draw call's time** *(device log 2026-12-14; 2000
  quads from our own buffer object)*:
  - **A draw call alone is cheap**: 125 calls of 2×2 quads cost about
    1 µs each.
  - **Binding a texture between calls costs 70-90 µs** (16×16 quads, 4
    textures in turn: 89 µs a call, CPU 99% busy, no sleeps). The library
    seems to spin until the GPU is idle.
  - Without binds, 16×16 quads cost 22 µs a call, and 500 calls of 2×2
    quads 32 µs each. The library may also spin when its command queue
    is full.
  - With 32×32 quads the CPU was idle (the library slept in the swap):
    2000 of them (2 M pixels) in about 19.6 ms a frame, roughly 100 M
    pixels a second.
  - glFinish's time is in whole 10 ms ticks (it sleeps): useless for
    timing the GPU.
- **GPU test 12: what a change between draw calls costs** *(device log
  2026-12-14; 125 calls of 2×2 quads from our buffer object, CPU µs a
  call)*:

  | change | µs a call |
  |---|---|
  | nothing | 6 |
  | binding the same texture | 14 |
  | 2 textures in turn | 43 |
  | 4 textures in turn | 48 |
  | 4 textures in turn, 16×16 quads | 75 |
  | blend func; blend on/off; alpha test on/off | 23 each |
  | matrix | 39 |
  | texturing on/off | 80 |
  | tex env mode | 75 |

  - Without changes, 500 calls cost 33 µs each (16.8 ms a frame), while
    125 calls cost 6 each. So the GPU itself seems to take about 30 µs a
    draw call (the library resends its state with every draw, round 9),
    and the CPU waits once the queue is full. **A frame can't have
    more than about 300 draw calls**, whatever is drawn.
  - **So the PS1 renderer's rules:**
    - texturing always on (untextured polygons use a white texel);
    - tex env always GL_MODULATE ("raw" textures get a white vertex
      color);
    - the alpha test always on;
    - all textures in as few big textures as possible, written by us;
    - vertices written by us into buffer objects;
    - a new draw call only when blending changes (23 µs plus the GPU's
      ~30);
    - matrices set once a frame.
- **The PS1 GPU renderer, stage 1** *(2026-12-14; built and tested under
  qemu, not yet on the device)*. Code in `apps/emu-src/ps1gpu/`; the PS1
  setting Renderer (Software / GPU (test)), each game's own.
  - **Two processes.** `bin/ps1gpu.bin` (glibc, GPH's GL library, off
    screen: glport makes no framebuffer or layer calls) owns GL. The
    emulator starts it with a socket and maps the chip's memory through
    /dev/mem itself: it writes vertices into two buffer objects, texels into
    eight 512x512 RGBA5551 textures, and reads GL's picture straight into its
    output, untiling as it goes. Only a frame's draw calls (texture, blend,
    first, count) go through the socket. If the helper can't start, Unai
    draws, as before.
  - **In the core** (`cores/fix_ps1.py`, on a copy: the clone stays as
    cloned): Unai's renderer_* functions are renamed unai_renderer_*, and
    `ps1gl.c` defines the ones gpulib calls. `libretro.c`'s vout_flip calls
    `ps1gl_vout` first, which can fill the output itself.
  - **Frames.** A frame is sent when drawing starts in another
    screen-sized area (a double-buffered game; decided at the drawing
    command, since E4, the area's size, comes after E3), or a screen-sized
    fill clears one before its area is set, or when its area is shown. The
    picture shown is the newest finished frame for the area on show, one
    frame late. The helper replies after `eglSwapBuffers`, which sleeps
    until the GPU is done (test 11); frame n is in GL's picture n & 1.
  - **Not every drawing area is a frame** (Mega Man Legends, qemu):
    - each frame it moves the area to a small place off the screen (a
      texture drawn on the fly) and back. Sending a frame at each move put
      the 3D world in one GL picture and the HUD in the other, and the
      HUD-only one was shown. A small area elsewhere neither ends the frame
      nor is drawn (stage 1).
    - its mini-map and menu text are drawn with the area narrowed to a
      window inside the frame (a clip). That is the frame: drawn, for now
      unclipped.
  - **Textures** are cached per (texture page, depth, CLUT) in 256x256
    slots, three to a GL texture (the fourth quarter is white, for untextured
    polygons), and converted per 32x32 tile when the frame is sent, only the
    tiles its polygons use. A load into video memory forgets only the tiles
    under it.
  - **Loads into the frame being drawn are drawn in order.** Mega Man
    Legends' CAPCOM logo: each frame a black fill, then the faded logo
    loaded in 16-pixel strips. Written into GL's picture before the frame
    it was black (the fill came after); now each load is an opaque textured
    quad from a slot that reads video memory as a 15-bit page (black kept
    opaque). Frame 300 matches Unai to 15 pixels of 76,800.
  - **No true subtract.** GPH's library has only glBlendFunc: no blend
    equation, no OES_blend_subtract (its only GL extension string is
    GL_OES_matrix_palette; the hardware layer has blend factors only). Test
    7's "subtract reads back right" was B x (1 - F) drawing as designed, not
    B - F. B - F = B x (1 - F/B), so on the dark-to-middling places shadows
    fall, F doubled is close: untextured, the vertex color doubled;
    textured, the texels doubled (their own slots), since the vertex color
    is already at its most. Legends' shadow under Mega Man: invisible as
    B x (1 - F), back with F doubled (red 22 against Unai's 12).
  - **Texture colors over 1.0 are capped.** The PS1 brightens a texture
    by its vertex color / 128, up to 2x; GL's MODULATE stops at 1x (no
    GL_COMBINE). Legends' mini-map squares (0xC0: 1.5x) come out a shade
    darker. Drawing such polygons twice, added (test 7), would fix it.
  - **qemu result** (Legends, PS1GL_SOFT): the intro, the logo, the
    title, the menus and the first 3D ruins match Unai within 1% of the
    pixels (8% color tolerance): polygon edges a pixel apart, the shadow,
    the capped colors. The ruins: about 320-410 polygons and 30-47 draw
    calls a frame, all within the ~300-call limit.
  - **Not yet:** lines, the texture window, the mask bit, a texel's own
    semi-transparency bit, drawing to places that aren't a frame (render to
    texture: skipped and counted), VRAM-to-VRAM copies of drawn pixels,
    and 24-bit movies (shown from video memory, by Unai's path). Textures
    are rewritten while the helper may still be drawing the frame before.
  - **The log** says each 600 pictures: polygons and draw calls a frame,
    the helper's time, texture tiles made, what was skipped.
    `PS1GL_SOFT=1` runs it all without the helper (a software stand-in for
    the chip, for qemu); `PS1GL_TRACE=a,b` prints the commands of pictures
    a to b; `PS1GL_SOFT=2` is dry (nothing drawn, quick), and
    `PS1GL_SOFT_FROM=n` draws only from picture n on.
  - **First device run** *(Mega Man Legends, 740 MHz, 2026-12-14)*: the
    helper started in 0.9 s, drew 889 frames and quit cleanly; the chip took
    0.9-1.1 ms a frame (8.5 at most) for 215-610 polygons in 4-7 draw calls.
    But **the picture's columns came out scrambled** (rows right, the logo's
    letters doubled, the running Servbot a row of narrow copies), and about
    a fifth of the CPU went to converting texture tiles (~100 a frame).
    GPU test 7 had checked GL's picture only at four corner pixels, never
    the order inside a tile, and the qemu stand-in writes and reads the
    same guessed order, so it can't catch this. **The helper now measures
    the order at each start** (four frames: one-pixel stripes coded with
    their column, then their row, read back; then a texture of coded texels
    drawn 1:1) and sends it in its hello (`pic_idx`, `tex_idx`); the
    emulator reads and writes through those tables. It logs what each of a
    tile's 10 address bits holds. `PS1GL_SOFT_ORDER=1` makes the stand-in
    use another order, to test the tables. The device ran Frameskip Auto;
    under qemu with Skip 1 the stand-in still matches Unai within about 1%
    (Legends' intro and title), so skipped frames aren't the cause.
  - **The probe's first try saw nothing drawn** *(device, 2026-12-14)*:
    after each pass and its eglSwapBuffers, picture 0 still held its clear
    color (0078) and picture 1 its own (c060), in every word read: the
    stripes hadn't reached memory yet. So **eglSwapBuffers doesn't wait for
    the drawing to reach memory** (test 11's timing notwithstanding); the
    probe and each frame now call glFinish first. The screenshot of that run
    (the CAPCOM logo) showed each 32-pixel block squeezed to half width and
    shown twice, with alternate rows taking alternate columns: a different
    order inside the tile, possibly plain rows of 32 (row-major) in GL's
    picture.
  - **With glFinish, GL drew right but not where expected** *(device,
    2026-12-14, the probe's dump)*: glReadPixels gave the stripes' exact
    colors, but the columns pass (drawn after two swaps, so into picture 0)
    was in neither picture when read, and the rows pass (expected in
    picture 1) was in picture 0. **GL's picture is row-major inside each
    32x32 tile** (words 0-31 row 0, 32-63 row 1...; tiles 2 KB along x,
    128 KB a band, as guessed): not the textures' 2x2 order. The probe now
    draws each pass twice (into both pictures), reads both, takes the one
    holding it (columns blue 0, rows blue 31), and finds which picture an
    even and an odd frame land in with two marked clears.
  - **The probe works** *(device, 2026-12-14)*: both passes found, GL's
    picture measured row-major (word = x + 32 y inside the tile, every one
    of 76800 pixels as tile (0, 0) says), textures exactly as guessed (2x2
    order); the user: "it looks correct now". The marked clears said an
    even frame lands in neither picture and an odd one in picture 0, yet
    the frames read are right: the first draw after a run of swaps seems
    not to reach memory at once. Left as found (no picture swap).
  - **It was slower than Unai** (work 13.6 ms a frame against 9.2): ~120
    texture tiles made a frame. Under qemu (dry run, Legends' 3D ruins):
    about 2.4 image transfers a picture landed over palettes in use, and
    each one made the whole slot stale, ~70 tiles a frame remade though the
    palette was mostly the same. Each slot now keeps the palette its tiles
    were made with, and a transfer over it only marks it for a look when
    the frame is sent: tiles made 43914 -> 2518 in 600 pictures there
    (intro 51636 -> 11895). Pictures that are rows of 32 are read a row
    of a tile at a time, without a table.
  - **Correct but jittery, with black frames now and then, and triangles
    missing on the title's Servbots** *(device, 2026-12-14)*; 100 frames
    in a row under qemu had none of it, so it's the handover. Now: the
    helper reads a row of each finished frame through GL (glReadPixels)
    and compares it with both pictures in memory, and replies with the one
    holding it (or none: the emulator shows the last picture again); the
    emulator doesn't read a picture a newer frame has been sent into; and
    before textures change it waits for the chip to finish the frame
    before (the stand-in can't show any of this: it draws at once).
  - **That check found the frames went round more than two pictures**
    *(device, 2026-12-14)*: of 2860 Legends frames, 692 were in the other
    picture and 631 in neither; Spyro 99 of 305 in neither. And the
    glReadPixels cost ~10 ms a frame (helper 21-25 ms, from 11-14). So the
    helper no longer swaps at all: it finds the picture GL draws into at
    the end of its start and draws every frame there (a swap also waits for
    the display's ~9.4 ms beat, GPU test 2). The emulator reads a frame
    only while no newer one has been sent, and copies loads in only once
    the frame before is drawn.
  - **Legends' rooms use more than 24 (texture page, palette) pairs a frame**
    (34 in the save state the user sent; the log had thousands of slots
    reused): a slot taken mid-frame gave the polygons before it another
    texture's texels (a rainbow floor on the device). The helper now makes
    as many 512x512 textures as GL gives, up to 32 (96 slots), and the log
    counts slots a frame and slots taken from the same frame.
  - **Spyro showed nothing**: it runs 512 x 240, and the GPU path left any
    mode over 320 wide to Unai, whose video memory GL never fills. Now
    wider or taller modes are drawn into 320 x 240 and stretched when read.
  - **One picture, 32 textures: Legends right and "much better"** *(device,
    2026-12-14)*: 32 textures made, no frame lost or drawn over in 17640
    frames, the room's colors right. But up to 53 slots a frame now spread
    over many textures: 25-95 draw calls a frame (4 before), and the
    helper's CPU 2-7 ms a frame, rising with the calls (each texture change
    spins until the chip is idle, GPU test 11). Work 14.4 ms a frame on
    average (software: 9.2); where it went over 16.7 ms the sound ran dry
    and was topped up with silence: the "crunchy in parts". The saved core
    sound had no clicks of its own. Putting a new slot in the texture of
    the slot drawn before changed nothing under qemu (147 texture changes
    a frame in the save state either way: its 34 pairs interleave), so
    fewer changes needs fewer textures: slots packed by the tiles they use
    (326 tiles fit in 2 textures), not a quarter each.
  - **Reading the picture is the emulator's biggest cost**: memcpy (musl's
    src_aligned) was 20% of the emulator's profile, nearly all
    read_picture (uncached reads, GPU test 2: 12.5 MB/s; a 256x240 picture
    ~10 ms). The way round is showing GL's picture with a display layer
    straight from the 2D memory, as GPH's own GL did (layer 0, block
    memory), with no read.
  - Spyro still came out of video memory (205 of 206 pictures) at 512 wide;
    the log now says why for the first few.
  - Mega Man X5 (2D) flickered; 37 of 461 pictures came from video memory,
    which GL never fills. For 2D games the software renderer is the one.
  - **Direct display** *(2026-12-14, not yet seen on the device)*: the
    user found Legends at 25-30 fps on the GPU path, better than software,
    so on with it. GL's picture is already in the display's block layout
    (64-byte by 32-row blocks, rows 4096 bytes apart: the same as the YUV
    test's window, MEMCONTROL BLOCKDISP on), so layer 1 shows it straight
    from the display array window (its address + 0x20000000, VSTRIDE 4096),
    with nothing read back. The helper makes up to 4 window surfaces and
    never swaps (each keeps one picture); the emulator picks per frame a
    picture not on screen, about to be, or last drawn (preferring the one
    that last held the same place in the PS1's video memory), and GL draws
    the frame where the screen shows it, at the size Screen size gives
    (scaling free). The FPS and messages are written into the picture
    through the window; the HOME menu copies it into our own first. Under
    qemu (the stand-in, the picture copied out of its tiles) it matches the
    read-back path exactly. Renderer GPU (copy) is the old read-back way,
    in case the display can't show GL's pictures.
  - **GL has one surface, three buffers** *(device log 2026-12-14)*: the
    first direct-display build found its second surface's picture in the
    same place as the first's, so it fell back to reading back. From the
    library's code (libopengles_lite.so): `eglCreateWindowSurface` makes one
    GLES_Surface (188 bytes) and hands the same one back after; that one
    has three color buffers (40-byte GLESOAL_Malloc2D records from +8, the
    one drawn in at +4) and a depth buffer (+128). `eglSwapBuffers` =
    glFlush, then BufferSwap: wait for the display, flip, then the next
    buffer ((i + 1) % 3) by `GLESHAL_SetDisplayBuffer(record word 5, word 6
    / 2, word 7, surface word 46)`. Both that and GLESOAL_Malloc2D are
    exported, so the helper now picks a buffer with the same call (no swap,
    no wait for the display) and makes a fourth the way CreateSurface does
    (`GLESOAL_Malloc2D(0, word 42, word 43, 512, 256, record)`). Each
    buffer is found by the tile starts that change between two clears.
  - **The helper's ticks**: Legends' log showed the helper 12-17 ms a frame
    on 1-6 ms of CPU: glFinish waits in GLESOAL_Sleep(0), a whole 10 ms
    tick each, and the emulator waits for the frame before showing it. Now
    the emulator sends the helper SIGUSR1 when it starts waiting, and our
    GLESOAL_Sleep spins (100 µs) until the helper has no frame queued.
    (GPU test 6 found spinning no help, but that was with swaps, which
    wait for the display anyway.)
  - **Direct display works** *(device log 2026-12-14)*: four pictures found
    (0x06800000, 0x06900000, 0x06808000, 0x06a00000), 598-600 of each 600
    shown straight from GL's buffers; Legends "more consistent", work per
    frame 2-5 ms lower. The helper still takes 9-15 ms a frame in 3D (the
    chip's time, then CPU for texture changes).
  - **Images the game puts on show** (Soul Reaver's menus half black,
    Legends' "Now loading" gone; device 2026-12-14): an image transfer
    into a screen area while the game draws elsewhere wasn't in GL's
    picture, and a picture loaded into since its frame was drawn was taken
    from video memory instead, which has none of GL's drawing. Now such
    transfers (on the screen's area or a picture's) are kept, copied into
    the next picture drawn there before its frame, and into the picture on
    show if it is the one loaded into.
  - **Subtract exact** where the chip inverts: B - F = 1 - ((1 - B) + F), as
    three passes of the same untextured triangles: white with
    (ONE_MINUS_DST_COLOR, ZERO), F with (ONE, ONE), white again. Legends'
    fades to black (a subtract quad over the screen) stopped at about a
    third of the picture with B x (1 - 2F). The helper tests the invert at
    its start (a clear, white over it, compared with a clear to the
    inverse); without it, the old approximation. Textured subtract stays
    approximated (an invert pass can't follow the texture's transparency).
  - **The chip inverts exactly** *(device log 2026-12-14)*: white over c305
    with (ONE_MINUS_DST_COLOR, ZERO) gave 3cfa, every bit flipped. The
    first check called it a failure: it compared the 5-6-5 word in 5-bit
    slices at the wrong places. Fixed (the word's bits flipped, or each
    channel within 1 of a clear to the inverse).
  - **Legends' "Now loading"** on the device: a dark gray screen, no text
    (an old faded frame, gray because the fade was still approximated).
    Under qemu the same stretch matches Unai exactly. Each loading frame
    is a black fill of its buffer, then one 4-bit textured rectangle (the
    words, page 640,256, CLUT at 0,241, both loaded just before). Not
    frameskip (that run never skipped). Not found yet; so a screenshot on
    the GPU renderer now writes the next two pictures' commands into the
    log (600 lines at most), to see what the device was given.
  - **The qemu stand-in is not the chip**: it draws what we ask GL for, as
    GL should, so it checks our translation of the PS1's commands, not what
    the chip does; device photos stay the test of that.
  - **With glFinish before each swap the helper takes 12-14 ms a frame**
    (Legends, 255-676 polygons; 0.7-1.1 ms without): that is the chip's own
    drawing time, which eglSwapBuffers hadn't waited for.
- **Sound off only pays in Doom** *(2026-12-13)*: Doom's music is pure extra
  work (the Adlib was 14% of a frame on the device), and the core's own "off"
  player skips it: the Doom player's Music has Off since. In the emulators the
  sound chip's CPU must keep running (games wait on it: SNES SPC700, and PS1
  games read the SPU's state back), and the mixing left is small: SNES
  `MixStereo` 0.7% of Mega Man 7 with Fast sound (device profile). No sound
  off there.
- **Cave Story (NXEngine) quirks** *(qemu, 2026-12-13)*:
  - It reads no buttons until the frontend calls
    `retro_set_controller_port_device`: every mapping starts as "none"
    (RetroArch always calls it; our frontend now does, in `core_cave.h`).
  - It loads only a fixed list of the original's data files into memory
    (`extract-auto/cachefiles.c`); a data mod's new files (Cave Story 4E's
    `e_Mimi` map, its `NpcSwede` sheet) were "not found", and an NPC sheet
    name it doesn't know failed the stage table. `cores/fix_nxengine.py` reads
    unlisted files from the game's folder and takes an unknown sheet as none.
  - Its warnings and errors are compiled out in a release build (`NDEBUG`);
    the fix keeps them, so a mod's missing file shows in `log_cave.txt`.
  - It wrote `settings.dat` into the game's folder (a game on the SD card's
    `roms/`); it goes beside `profile.dat` in `saves/cave/<folder>/` now.
  - No save states (`retro_serialize_size` 0): the HOME menu says so.
  - **Its music stalled the game** *(device, 2026-12-14, Cave Story 4E at
    533)*: the game took 5-12 ms a frame, but every few beats a frame took
    110-450 ms ("fell behind ... clock reset"): the song synth
    (`sound/org.cpp`) made 3 beats at once in `double`, all emulated (no
    FPU): `generate_music` and the soft-float helpers were over half the
    profile. `fix_nxengine.py` makes its loops integer (16.16 phase, x65536
    volume) and `-DMIN_AUDIO_PROCESSING_PER_FRAME` (NXEngine's own, for the
    PSP and PS2) makes one beat at a time. Same sound (51 dB SNR against the
    old synth, qemu); the title's 20 s took 88 profile samples, not 164.
    Rule: on the Caanoo, no `float` or `double` in anything run per sample.
  - **Every enemy stood still** *(device, 2026-12-14)*: NXEngine's AI
    (`ai/*.cpp`, 300-odd functions) registers itself from C++ static
    constructors (`INITFUNC`), which nothing calls by name, so linking
    `libnxengine.a` normally left every AI file out, with no error. It's
    linked with `-Wl,--whole-archive` now (`frontend/build_cave.sh`);
    `tests/test_cave.sh` checks First Cave's critters move. Rule: a core
    that registers things from static constructors needs the whole archive.
  - With both fixes (integer music, the whole archive) the user reports Cave
    Story 4E "works well" on the device *(2026-12-14)*.
  - Loading took 8.4 s on the device: NXEngine makes every sound effect from
    its `.pxt` recipe at the start, in `double` (`sound/pxt.cpp`).
  - A game is a folder (Doukutsu.exe and `data/`), so the frontend's game
    list shows folders for it (`CORE_EXTS` starting with "/": the file a
    folder must hold).
  - For a test, a map script's `<TRA` (jump to a map) as the very first
    command of the entry event was ignored; `<WAI0001<TRA...` works.
  - The PSP release of a data mod (the user's Cave Story 4E) packs the PC
    game's files, under their PC names, in `data.csz` (format in
    `apps/emu-src/tools/make_cave.py`), with the stage table as
    `data/maps.dat`; laid over the freeware game and its stage table patched
    into `Doukutsu.exe` (0x937B0, 95 x 200 bytes), it plays in NXEngine.
- **A log kept in RAM is lost when the Caanoo reboots** (`/usr/ramfs`; the
  launchers copy it to the SD card only when the program ends): the
  emulators' `emu.gpe` now also copies it every 30 s, to
  `logs/log_<system>_live.txt`, removed on a normal end *(2026-12-13, after the
  Chex Quest reboot left no log)*.
- **Cap automatic frameskip.** libretro cores skip drawing while the
  frontend says the sound is short, up to 30 frames in a row (Snes9x 2002).
  When even an undrawn frame takes longer than 16.7 ms (Mega Man 7's
  miniboss), that is about 2 pictures a second, a slideshow, while the
  benchmark (every frame drawn, no pacing) looks fine *(device,
  2026-12-12)*. The frontend allows 2 in a row; past that the game slows
  a little, and the sound queue gets a little silence when it runs low
  (dry, the driver plays old sound). The log's "played ... frames" line
  shows frames and pictures a second for the whole session. A steady
  pattern (draw 1 in 1, 2 or 3) chosen from measured frame costs was tried
  against the uneven rhythm near the limit: the costs move with the
  pattern, so it flip-flopped between 60 and 30 pictures a second, and the
  GBA (cheap skipped frames) got worse; back to skipping when behind.
- **The overclock speeds the memory bus too** (it runs at CPU / 4): the
  screen test's framebuffer copy goes from 233 MB/s at 530 MHz to 347 at
  778. Mega Man 7's miniboss in the SNES benchmark: 21.26 ms a frame at
  530, 16.93 at 778 (x1.26 for x1.47 clock) *(device, 2026-12-12)*.
- **Frameskip pays in some games and not others: let Auto measure it.**
  Skipping saves 30% of a frame in Plok, 5% in Mega Man 7's miniboss
  (device, 2026-12-12); the user couldn't tell when to use it. Auto times,
  while behind only, drawn frames after drawn ones against skip groups
  (skipped frames plus the drawn one ending each: it pays the catch-up),
  keeps checking (a timing frame a second, a trial skip group every
  1.5 s). Default for both systems. **Skip only for a big saving (20%; keep
  skipping down to 15%), starting out drawing all**: a 5% threshold had Plok
  at 780 MHz, where frames grew to 18 ms and skipping saved 11%, drawing 1
  frame in 3, 21 pictures a second for 56 game frames a second, and the user
  found it "way worse" than a game a little slow *(device, 2026-12-12)*.
  **Keep skipping down to 10%, not 15%**: Mega Man Zero's busy rooms at 780
  MHz measured 11-15% saved, so Auto switched between skipping and drawing
  all every few seconds (drawn 15-25 ms a frame, skip groups 14-19 ms: slow
  either way, gpSP's limit) *(device log, 2026-12-13)*.
- **FCEUmm (NES) is CPU-bound on the Caanoo.** Super Mario Bros. at 533 MHz:
  15-18 ms a frame (16.6 is full speed), of it the 6502 and its memory
  handlers (`X6502_Run`, `CartBR`) about 60%, the PPU's `RefreshLine` 14%,
  the picture (the core's palette pass to RGB565, then ours to the screen)
  about 25% *(device log, 2026-12-13)*. The core's `skip` flag skips only the
  palette pass (the PPU still draws, for sprite 0), so frameskip would save
  too little to pass Auto's 20%. Native cachegrind with the Caanoo's caches
  (16 KB, 4-way, 32-byte lines) found about 2.2 M instructions a frame in the
  core: the PPU's tiles about 40%, the 6502 about 35%. Every 6502 access went
  through a 256 KB table of handlers; `cores/fix_fceumm.py` now reads plain
  ROM and RAM pages through a 32-entry page table, and keeps RefreshLine's
  state in locals. The picture and sound stay identical; qemu says 14% faster.
  Inlined, the shortcut grows `X6502_Run` from 30 KB to 48 KB (the
  instruction cache is 16 KB); as a called function, 25 KB but slower under
  qemu. On the device the inlined build took Super Mario Bros. from 15-18
  to 14-15 ms, but Super Mario Bros. 3 stayed at 18-19 *(device,
  2026-12-13)*. **So the NES is QuickNES now**: 2.4x fewer instructions a
  frame than FCEUmm on both games (cachegrind), 0.77 against 1.75 ms under
  qemu, and its frameskip skips the PPU too. FCEUmm stays as
  `nes_fceumm.bin` for what QuickNES can't play (rare mappers, .fds, UNIF):
  `nes.bin` execs it. **Use cachegrind on a native build to find costs and
  to compare cores; qemu counts instructions, not cache misses**
  (`apps/emu-src/tools/cachegrind/compare_nes.sh`).
- **Gambatte (GB/GBC) runs at full speed with room**: Link's Awakening DX,
  10.5 ms a frame at 533 MHz, 8.4 of it the screen at Fit with smoothing
  (5.0 without): the general scaler `row_any` *(device log, 2026-12-13)*.
- **PS1: PCSX ReARMed is the prior art (2026-12-12).** The user's copy is
  notaz's own Caanoo build, r14 (2012-03-04): dynamically linked against the
  firmware's glibc, loads `warm_2.6.24.ko`, sets RAM timings with
  `pollux_set "ram_timings=3,9,4,1,1,1,1"` and remounts the SD without
  `sync` (saves corrupted otherwise). The user's settings (hex in its cfg):
  Caanoo 777-785 MHz, emulated PS1 CPU at 24-35% of its clock (`psx_clock`),
  GPU plugin gpuPCSX4ALL (Unai's), Mega Man Legends 1 and 2 played that way.
  Today's sources (github notaz/pcsx_rearmed and libretro/pcsx_rearmed, both
  updated 2026-12-07) still build for it: `configure` has a `caanoo`
  platform (OSS sound, wARM, `optimize_arm926ej`), and Makefile.libretro's
  `miyoo` target is our CPU (`-mcpu=arm926ej-s`, ARMv5 ari64 dynarec,
  `BUILTIN_GPU=unai`), the way Snes9x 2002 came in. Built that way with our
  musl `mcc` it compiled clean first time (2 warnings) and runs under qemu:
  the recompiler's self-test passes (code buffer in .bss, `mprotect` to
  RWX), Mega Man Legends boots on the HLE BIOS and plays in 3D at 2-3.5 ms
  a frame under qemu (`ps1.bin`, emu-src/README.md). Not yet timed on the
  device.
- **Pseudo-terminals work: `/dev/ptmx` and devpts at `/dev/pts`** (the
  dump: `/dev/ptmx` 5,2 mode 666, `none /dev/pts devpts`, the kernel lists
  `pty` and `pts`). A program can run the firmware's shell on one
  (`posix_openpt`, `TIOCSPTLCK`, `TIOCGPTN`, fork, `setsid`, `TIOCSCTTY`):
  BENCterm does (`apps/bencterm-src`). Its ash does line editing, history
  and Tab completion itself; it wants Backspace as DEL (0x7f). *(firmware
  dump; qemu with the dump's BusyBox, 2026-12-12; device: it works,
  2026-12-13)*
- **Wi-Fi is the RT3070 USB dongle's, set up by `iwpriv`, and it knows WPA2**
  *(firmware dump, 2026-12-13)*. The driver is Ralink's `rt3070sta.ko`
  (in `/lib/modules/2.6.24/kernel/net/wireless/`, with `cfg80211`,
  `iwconfig`, `iwlist`, `iwpriv`); interface `ra0`, 2.4 GHz only (802.11
  b/g/n). Its strings include `WPA2PSK` and `TKIPAES`, so WPA2-Personal with
  AES is supported. There is no `wpa_supplicant`: the driver does WPA
  itself, from `iwpriv ra0 set AuthMode=... EncrypType=... SSID=...
  WPAPSK=...`. The menu's Settings writes those lines to
  `/mnt/ubifs/usr/gp2x/startup0.sh` (the last five profiles rotate through
  `startup0-4.sh`; the internal flash), and the driver reads
  `RT2870STA.dat` there. The saved profile in the dump (the previous
  owner's, 2022) was `AuthMode=WPAPSK EncrypType=TKIP`: WPA1 with TKIP,
  which a WPA2-only or WPA3 router refuses. It won't join WPA3-only or
  5 GHz-only networks, or ones requiring protected management frames.
  `udhcpc`, `ifconfig`, `route`, `ping`, `wget`, `telnet` are there.
  Experiments go in a script on the SD card, never in the flash's profiles.
  The user's settings attempt failed (2026-12-13); why is not yet known.
  **The Caanoo has no Wi-Fi inside**: the dongle (RT3070L) was sold
  separately (French Wikipedia, NamuWiki; 2026-12-14), and our own findings
  agree: the USB host has one port, the external USB-A, and the driver is
  Ralink's USB one. Without the dongle in that port there is no `ra0` and
  the menu's Wi-Fi fails at once; the dongle and a USB keyboard can't be
  plugged in together (no hub tried).
- **No USB Ethernet driver: a USB-to-Ethernet dongle won't work as is**
  *(firmware dump, 2026-12-15)*. The kernel (2.6.24 #114, 14 Jan 2011,
  decompressed from `mtd0.img`) has no `usbnet`, `mii`, `asix`,
  `cdc_ether` or any other USB network driver built in, and
  `/lib/modules` has only the Ralink Wi-Fi one. Loading our own would be
  possible in principle: no module versioning (no `__crc_` symbols),
  vermagic `2.6.24 mod_unload ARMv5`, `insmod` present, and `usbcore` is
  already a module. Modules built from 2.6.24 sources (`mii`, `usbnet`,
  then `asix` for AX88772 dongles or `cdc_ether` for CDC-ECM ones) must
  match GPH's kernel config, or the struct layouts differ and the kernel
  crashes. Realtek RTL8152/8153 dongles (most sold now) have no 2.6.24
  driver at all. The host is full-speed, so about 12 Mbit/s raw at best.
  The other way needs no new code: `g_ether.ko` (CDC Ethernet only, no
  RNDIS) is in the firmware, for the Caanoo as a USB device to a PC, after
  `lf1000_udc.ko`, not while the menu's USB storage mode is on. The device
  side is the EXT port (GPH's own EXT-to-USB-A PC cable, USB 2.0 High
  Speed, per a shop listing), not the USB-A port: an A-to-A cable joins
  two hosts and their 5 V, so never use one. *(untested)*
- **Brightness is one ioctl on `/dev/fb0`** *(firmware dump, 2026-12-16)*.
  GPH's SDL has `SDL_SetLcdChange(mode, value)`: it passes `int[2] =
  {mode, value}` to `ioctl(fb_fd, 0x4008445a)` (`_IOW('D', 0x5a, 8)`), on
  SDL's video fd. The menu's four Brightness steps are mode 3 with value
  30, 35, 40, 50 (`common.ini` `brightness = 1..4`; the dump's is 1, the
  dimmest). The kernel drives the backlight with the chip's PWM duty
  cycle (`MES_PWM_SetDutyCycle`). The menu also calls modes 1 and 0 with
  value 0 (likely the LCD on and off; not traced). Values outside 30-50
  are untested: the kernel's limits weren't found, and GPH may have
  capped it at 50 for battery and heat. *(untested on the device)*
  But GPH's own `libglport.so` (the 3D engine notes above) sends the same
  ioctl as {3, 0} first and {3, 75} last, so every game on GPH's OpenGL ES
  (Deadly Caves, 2012) may set 75, past the menu's top step, or mode 3
  means something more there. Not traced which. *(lead, 2026-12-16)*
  Seen on the device (the user, by eye, 2026-12-16): Deadly Caves kept the
  menu's brightness, so on that path {3, 75} doesn't light the screen past
  the menu's level. Why is still not traced (the kernel may cap or ignore
  it there, or the value means something else). Deadly Caves ran at
  roughly 20-something frames a second (by eye).
  The emulators use it (2026-12-16): Brightness in every system's Picture
  settings shows the system's level from `common.ini` (3 when missing or
  out of range) and sends the same four values only. A change lasts until
  the emulator quits; the system's level is put back at exit (`atexit`; a
  crash or a killed process leaves ours). Saving it would mean writing
  `common.ini` in internal flash, and the user chose to keep the flash
  read-only (2026-12-16). `tests/test_brightness.sh` checks it under
  qemu, where the ioctl fails (the screen is a file). If the menu does not
  set its own level when it starts, a crash leaves ours until the menu's
  Brightness is changed.
- **Tilt sensor and vibration** *(read from a 2012 homebrew game's program,
  Deadly Caves, `deadlyc.gpe`, 2026-12-16; not checked on the device or in
  the dump)*. The "G-sensor" is an accelerometer (tilt, not a gyro): a
  Kionix KXTF9, or the KXTE9 the code also accepts by its `WHO_AM_I`. The
  game opens `/dev/accel`, and also talks to it on I2C bus 0
  (`/dev/i2c-0`) by its register names (`XOUT_L`..`ZOUT_H`, `TILT_POS_CUR`,
  `INT_CTRL_REG1`...). The vibration motor goes through `/dev/isa1200`
  (an ISA1200 haptic driver chip). The game also opens `/dev/mem`. 3D
  games use GPH's OpenGL ES 1.x: `libopengles_lite.so` and
  `libglport.so.0`, with EGL, fixed-point calls (`glRotatex`,
  `glFrustumx`). *(untested)*
- **The Caanoo's RAM chips are not BGA** *(the user, from the board,
  2026-12-16)*: leaded packages, so a swap is ordinary rework. Of its
  128 MB, Linux sees about 84 MB (the rest is kept for video and 3D). A
  Wiz (same chip, said to have 64 MB) could in principle take 128 MB if
  matching chips can be found, but its bootloader sets up the memory
  controller and the kernel's size, so those would need changing too.
  Nobody is known to have done it. *(unverified)*
- **The USB-A port is a USB host, and a USB keyboard works** *(device,
  2026-12-13)*. The port is on the bottom edge. The kernel has the host
  controller (`UBI9032 Test HCD`, one port) and `usbhid` built in; a
  Logitech Unifying receiver (046d:c52b) appeared in
  `/proc/bus/input/devices` as two input devices: the keyboard (`EV=120013`:
  keys, LEDs, kernel key repeat) and its mouse half (`Handlers=kbd mouse1
  event3`). `dmesg`: `usb 1-1: new full speed USB device using UBI9032 Test
  HCD`, then three HID interfaces: Keyboard (`input,hidraw0`), Mouse
  (`input,hiddev96,hidraw1`) and a vendor Device (`hiddev97,hidraw2`:
  Logitech's pairing channel, no input). `/dev` is static, with
  `event0`-`event10` always there: a node with nothing behind it fails to
  open (ENODEV), so a program finds a keyboard by trying the nodes and
  asking each for its keys (`EVIOCGBIT`). Grab it (`EVIOCGRAB`): otherwise
  the kernel's `kbd` handler also types into the console (inittab has only a
  serial getty, so nothing reads it, but Ctrl-Alt-Del and the like go to the
  kernel). The port's power was enough for the receiver. BENCterm uses it
  (works on the device, 2026-12-13). The firmware's main menu also takes
  the keyboard: the arrows move, Enter opens, Esc goes back *(device,
  2026-12-13)*. No video on the USB-A port (a full-speed USB 1.1 host, no display
  drivers). **TV-out** is something else: the menu has a "TV OUT SETTING"
  screen (`imgtvout/`: NTSC/PAL, position) but runs a separate GPH program
  for it, `/mnt/sd/apps/tvout_n35/tvout_n35.gpe`, not in the firmware (the
  dump). Forums (2011): a special cable on the Caanoo's own data connector
  (not USB-A), the headphone jack for the TV's sound; the app also from
  FunGP. *(firmware dump; forums; untested)*
- **NES on QuickNES, on the device** *(2026-12-13)*: Super Mario Bros. 3,
  Mega Man 2, Zelda II at 2.3-2.5 ms of work a frame (screen 1.0) at the
  normal 533 MHz, 9.6 worst: a sixth of the frame. FCEUmm took 18-19.
- **GBA profiles, named** *(device logs, 2026-12-13, 780 MHz)*: the log's
  `profile top` addresses map through `nm -n` on the matching unstripped
  build (`cores/build/gba.elf`; the frontend links first, so any change to
  `retro.c` moves the core's addresses: keep the build that made the log).
  - Fit + Smoothing: `row_4_3` (the 240 to 320 scaler) is the top item in
    every game; Riviera 25% of the samples, with musl's `memcpy` into the
    framebuffer (`less_than_32_left`, `src_aligned`) 12% more and
    `video_refresh` 7%: the picture cost more than the emulation there.
  - Samples in the recompiler's translated code (gpSP's `.jit` section,
    past `etext`) used to be logged as "outside the program"; since
    2026-12-13 the log counts them on their own ("in the game's
    translated code"). In the FF6 log above, most of its 18% "outside" was
    the game's own code.
- **Final Fantasy VI Advance (`BZ6E`) is busy, not waiting** *(PC
  measurements, 2026-12-13, `tools/gbaprof/gbaprof.sh`)*: on the title
  screen it runs about 97,000 GBA instructions a frame (the health warning,
  waiting for a button: 13,800). Half of them are one loop in IWRAM
  (0x030002d8-0x0300039e, ARM code): the game's own software sound mixer
  (8-bit samples, interpolated, two volumes, four samples packed a word).
  There is no busy-wait loop to skip, so a `gba_over.h` idle-loop entry
  cannot help it. The recompiler is not misbehaving either: under qemu, 0
  RAM translation flushes a frame (no self-modifying code), next to no
  new code after the first second, and about 1,800 block lookups a frame
  (ARM 1,150, Thumb 650). On the device (780 MHz) frames it skipped cost
  11.8-14.3 ms and drawn ones 17.5-18.5: the emulated CPU alone nearly
  fills the 16.7 ms.
- **`tools/gbaprof/gbaprof.sh ROM FRAMES [FROM TO]`**: gpSP's interpreter
  built for the PC, counting every GBA instruction: instructions a frame,
  the hottest addresses over a frame range, screenshots (`SHOTS`), IWRAM
  and EWRAM dumps (`DUMP`, `DUMPAT`) for disassembling RAM code
  (`arm-none-eabi-objdump -D -b binary -marm --adjust-vma=0x03000000`),
  button presses (`INPUT="A:300-305"`). `DRC=1` runs the Caanoo build with
  its recompiler under qemu and counts RAM flushes, code translated and
  block lookups. For a game that does have an idle loop: the hot address
  that runs hundreds of times a frame in a few instructions, polling.
- **USB keyboards and pads in every app: `apps/common/usbin.h`** (2026-12-13).
  One header-only file, included by the emulators, the MIDI player,
  BENCterm (pads only; it types with keyboards itself) and MATCH FILED.
  Everything becomes Caanoo buttons by position, so each app's handling and
  the emulators' button mapping work unchanged. What it rests on:
  - **DirectInput pads and keyboards** are input devices (usbhid): tried
    once a second at `event2`-`event15` (never 0 and 1, the Caanoo's own),
    only `BUS_USB` ones (`EVIOCGID`), grabbed. A pad: `ABS_X`/`ABS_Y` or a
    hat, and buttons in 0x120-0x13f (the kernel numbers HID buttons from
    0x120 for a joystick, 0x130 for a gamepad: index = code - 0x120). Makers
    order the buttons differently, so the layout is learned once (the
    emulators' Settings, "USB controller") and kept per vendor:product in
    `usbpads.txt` at the card's root, for every app.
  - **XInput (Xbox 360) pads have no kernel driver** (no `xpad`; `dmesg`
    registers only `hiddev` and `usbhid`). `usbfs` is there as a driver but
    not as a filesystem (`/proc/filesystems` has no `usbfs`), and `/` is
    read-only yaffs2. But the kernel gives USB devices char major 189
    (`/proc/devices`: `189 usb_device`; `/dev/usb1` is 189,0, the root hub),
    minor (bus-1)*128 + address-1, and `/usr/ramfs` is a writable ramfs. So:
    sysfs (`/sys/bus/usb/devices/1-1:1.0`, class ff/5d/01) gives the
    address, `mknod` in `/usr/ramfs`, open, `USBDEVFS_CLAIMINTERFACE`, and
    interrupt URBs (`SUBMITURB`, `REAPURBNDELAY`: never blocks) read the
    20-byte reports. *(firmware dump; untested on the device: no XInput
    pad tried yet)*
  - Unknowns for the device: the port's power for a pad (a wired 360 pad can
    draw up to 500 mA), and whether the XInput path works as planned.
  - The apps disagree on "open" and "back" (emulators B/Y, the MIDI player
    A/B): `usbin_enter_back()` points a keyboard's Enter and Backspace at
    the app's own. Start is HELP I and Select HELP II everywhere, as the
    emulators' defaults (HELP I is the games' Start). BENCterm's grab ends when it quits, so the menu gets the keys back.
- **NES and Game Boy: libretro FCEUmm and Gambatte, `miyoo` builds
  (2026-12-12).** No Caanoo builds of either to start from (the user had
  none); both have handheld targets for our CPU: FCEUmm's Makefile `miyoo`
  platform (`-mcpu=arm926ej-s`), Gambatte's `-DDINGUX` (RGB565, the cheaper
  `cc` resampler). Gambatte is C++ that uses header-only parts of the C++
  library: our musl `mcxx` builds it with libstdc++'s headers in front of
  musl's and a small runtime of our own (`toolchain/cxxrt.cpp`). Under qemu
  both are light (1.2-2.3 ms a frame; GBA and SNES ran about 8x slower on
  the device), so 533 MHz should be plenty. Not yet run on the device.
- **A static program's C library can be replaced by a core's variable of the
  same name.** FCEUmm's `jyasic.c` has a global `void (*sync)(void)`; linked
  statically with musl, the linker took it for `sync()`, and the frontend's
  `sync()` after writing a battery save jumped into the pointer's bytes
  (Zelda II crashed on quit under qemu; Super Mario Bros., no battery, never
  called it). Fixed by renaming it at compile time; `check_elf.sh` now
  fails any program with a data symbol named like a musl function.
- **ARMv5 has no unaligned loads, so a 4-byte `memcpy()` is a call** unless
  GCC can see both sides are 4-byte aligned. Code that reads pixels four at
  a time with `memcpy(&w, p, 4)` (the portable way, which is one instruction
  on x86 and ARMv6+) costs a `memcpy` call each: FCEUmm's PPU spent about a
  quarter of Super Mario Bros.' time there. An `aligned(4), may_alias`
  `uint32_t` typedef makes it one load (3.7 -> 2.3 ms a frame under qemu).
  Look for `memcpy` near the top of a core's profile.
- **What DrPocketSnes 7.2.0 does that we didn't (Ghidra, 2026-12-12).**
  Its menu's "Audio Performance hack" sets `Settings.APUEnabled` and
  `CPU.APU_APUExecuting` to 3 (code at 0xad6a8 in `pocketsnes.gpe`, option
  byte 0x33 of its options block): notaz's mode, still in Snes9x 2002
  (`asm_APU_EXECUTE(3)` at H-blank end), where the sound CPU runs once a
  scanline and the main loop skips it. libretro.c always sets 1. Ours now as
  the "Fast sound CPU" setting (`S9xSoundHack`). The user's saved options had
  it on for most games. Its sound rates are 22050, 32000 and 44100 Hz (a
  float table; the user's choice 44100), so it doesn't save time with a lower
  rate (we mix at 32040). Snes9x4C is plain Snes9x 1.39 in C with the
  standard sound switches (`-soundskip`, `-soundsync`, `-noecho`...).
- **Snes9x 2002's sound-CPU idle skip (`SPC700_SHUTDOWN`) doesn't pay.**
  libretro's copy has it switched off and had lost the code that notes where
  the SPC700 waits (Snes9x 1.39's `S9xAPUGetByte(Z)`), so it could never
  fire; restored (`cores/fix_snes_asm.py`, only with `-DSPC700_SHUTDOWN`) it
  fires, the picture and sound come out byte-identical, but the speed goes
  both ways: Kirby's Avalanche 8% faster, Mega Man 7's miniboss 28% slower
  *(qemu benchmark, three runs each, 2026-12-12)*. Left off. The main CPU's
  idle skip (`CPU_SHUTDOWN`) is on. Speed hacks for every game don't exist:
  SNES Advance's SuperDAT (`snesadvance.dat`, which we read) is the list
  there is, and Plok isn't in the user's copy (device log, CRC BBD678F6).
- **(Superseded) Snes9x 2002: frameskip doesn't pay.** A skipped frame costs nearly a
  drawn one and the drawn one after it costs more: 13 ms a frame drawing
  all, 14 skipping every other (Mega Man 7, 780 MHz). Auto got stuck at 20
  pictures a second where the benchmark drew all 60 in 15.4-17.5 ms a
  frame *(device, 2026-12-12)*. The SNES default is Off. (Doubtful: those
  runs came while the clock was stuck at 778 and the auto runs also
  changed clock; the SNES benchmark now times Off against Skip 1 at 780.)
- **The Caanoo kernel caches ordinary memory write-back** (`cachepolicy`
  default; its ARM926 setup has no write-through switch) and boots with
  `mem=86M`: Linux has 0-86 MB, and the framebuffer (0x05600000) is the
  "upper memory" above it *(from the dump's kernel, 2026-12-12)*.
- **Photos: `/mnt/sd/photo`.** The menu's photo viewer looks there (and
  in `/mnt/nand/photo`); its program refers to `.png`, `.jpg`, `.bmp`,
  `.gif`. The firmware's own screen capture writes
  `/mnt/sd/capture_HHMMSS.bmp` *(from gp2xmenu, 2026-12-12)*. Our
  emulators' screenshots go to `photo/` as PNG.
- **The emulators' files live at the SD card's root** (the user,
  2026-12-12): `roms/<system>/`, `saves/<system>/`, `bios/`, `photo/`; one
  app, BENCO Emulators (`game/emu/`), with a system list first.
- **wARM (notaz's kernel module) only helps code that draws into the
  framebuffer.** DrPocketSnes's one use: `warm_change_cb_upper(C|B, 1)`
  after mapping four 320x240 16-bit buffers, making the screen memory
  cached, since its renderers draw straight into it. Our frontends draw
  into ordinary memory and burst-copy each row (about 0.4 ms a frame at
  778), so it has little left to give them *(from its program,
  2026-12-12)*.
- **When the emulation falls behind, play more of the game's own sound, not
  silence.** Silence top-ups when the queue ran low were the crackle the
  user heard (Plok at 780 MHz, 23 ms a frame: 128 top-ups in 10 s;
  device, 2026-12-12); PocketSNES's sound plays on while it lags. The SNES:
  Snes9x's `S9xMixSamples` asked for more (from half the usual queue back
  to three quarters): the voices play on and the game runs a little slower.
  gpSP has no such mixer: still silence.
- **Measure the sound's real rate only while the queue stays full.** A
  measure across save-state loads and a "fell behind" (the queue ran dry,
  the device stopped taking sound) read 21427 Hz for 22050; resampling to
  it made the sound crunchy *(device, 2026-12-12, gpSP)*.
- **Write the framebuffer in bursts, from a cached buffer.** Converting an
  SNES picture (256x224) straight into the mmapped framebuffer took 4.99 ms;
  converting each row into a small cached buffer and `memcpy`ing it took
  2.52 ms; the copy alone 0.81 ms (320x240: 0.85 ms, 271 MB/s) *(device,
  2026-12-12, screen test)*. Scattered word stores to the framebuffer are
  slow; memcpy's bursts are not. The frontend's 1:1 path does this now (the
  scaled paths already did). The conversion (RGB565 to BGR, about 16 cycles a pixel) is
  most of what's left: lookup tables were slower (2.98 ms against 2.52).
- **Scale by converting each source pixel once** *(2026-12-13,
  cachegrind on a PC bench of the old and new code, ARM926 caches)*: the
  scaled paths make each source row into screen bytes (B,G,R) once; an
  output row that repeats a source row is copied, or with smoothing is the
  byte-by-byte average of the two finished rows (`AVG8`, on whole words),
  and a doubled pixel is the average of its two converted neighbours. The
  old code blended in RGB565 and converted every output row again.
  Instructions a frame, old against new: GBA Fit 0.82 M / 0.71 M sharp,
  1.10 M / 0.83 M smoothed; GB Full 0.56 / 0.53 sharp, 1.21 / 0.82
  smoothed; SNES about 4% less. Sharp output is identical; smoothed colors
  are the exact average now (red and green: 124 where RGB565 gave 120).
- **No hardware stretch for the games** *(POLLUX databook Rev 0.91,
  chapter 20 "Multi Layer Controller", 2026-12-13; not tried on the
  device)*. The display controller (MLC) has two RGB layers (our
  framebuffer is RGB layer 1: notaz's `plat_pollux.c` in
  `cores/pcsx_rearmed/frontend` writes its HSTRIDE/VSTRIDE/ADDRESS at
  0x405c/0x4060/0x406c through `/dev/mem`, and the second MLC's at
  +0x400 for TV-out) and one video layer. Only the video layer scales
  (MLCHSCALE/MLCVSCALE, ratio = (source-1) * 2048 / (destination-1)), and:
  - its one format in the book is **YUV 4:2:0, separate planes, in "2D
    block" addressing** (64x32 blocks in 4096x4096 segments, addresses
    0x2xxxxxxx, the memory controller's display array area set up first):
    color at half the resolution each way, so colors bleed into their
    neighbours on pixel art;
  - **scaling up is bilinear only** ("Nearest neighbor scaling up is not
    supported"): the whole picture blurs, not just the doubled pixels;
  - nothing on the Caanoo sets it up for us, and a mistake in the display
    registers can leave the screen stuck (see the 16-bit rule below).
  Cheaper to write (240x160 YUV is 58 KB against 204 KB of stretched
  RGB), but it would look worse than the software Smoothing.
  - **Display Test app** (`apps/apps/disptest`, source
    `apps/emu-src/tests/disptest.c`, PC check `tests/test_disptest.sh`)
    tries it. **On the device it works** *(2026-12-13, v1: all five
    pictures showed, and the display came back as it was; v2 the same day,
    six steps, with the user's photos in `disptest screenshots/`: every
    step showed as meant)*. Registers
    (databook): primary MLC at 0xC0004000, secondary (TV-out) +0x400;
    video layer LEFTRIGHT2 0x74, TOPBOTTOM2 0x78, CONTROL2 0x7C (bit 15
    line buffer power, 14 sleep off, 5 enable, 4 dirty: apply at the next
    vsync), VSTRIDE 0x80, ADDRESS Y/Cb/Cr 0x8C/0x90/0x94 (0x2 + segment +
    y << 12 + x), VSTRIDECB/CR 0x98/0x9C, HSCALE/VSCALE 0xA0/0xA4 (bit
    28 bilinear); MLCCONTROLT 0x00 bits 9:8 the video layer's priority,
    bit 3 dirty; MLCCLKENB 0x3C0; MEMCONTROL (16 bits) 0xC001480A, bit 0
    BLOCKDISP. It puts the YUV picture at physical 0x05800000 (past
    Linux's `mem=86M` and the framebuffer at 0x05600000), written through
    the display array window 0x25800000 so the memory controller does the
    block layout. What its log found *(device, 2026-12-13, 533 MHz)*:
    - As the firmware leaves it: MLCCONTROLT 0x00000c02 (pixel buffer on,
      MLC on, priority 0: the video layer already on top), screen size
      0x00ef013f; only RGB layer 1 on: CONTROL1 0x4653d020 (format 0x4653,
      24 bpp), HSTRIDE 3, VSTRIDE 960, ADDRESS 0x05600000, 0x0000013f /
      0x000000ef its corners (right and bottom inclusive). RGB layer 0 and
      the video layer off, HSCALE/VSCALE at 0x800, hue registers
      0x40000040. The secondary MLC (TV-out) is off: CONTROLT 0x00000100.
      MLCCLKENB 0x0000000b.
    - MEMCONTROL 0x03e3: **BLOCKDISP is on**. A write through the window
      at (x 64, y 1) lands at linear offset 2112 = 2048 + 64: the
      databook's 64x32 blocks, exactly. Writing through the window hides
      the layout; Y rows read back right.
    - Cost of a 240x160 frame for the video layer: RGB565 to YUV 4:2:0
      4.20 ms (plain C, multiplies), copying it into the uncached window
      0.81 ms. That is not cheaper than the emulators' software Fit as it
      stands; the conversion would need tables or assembly to pay.
    - v2 *(device, 2026-12-13)*: with lookup tables the conversion takes
      2.91 ms (4.19 plain; the two differ by at most 1 of 255), the copy
      0.90 ms: **3.8 ms a frame for the hardware way against 2.31 ms
      (sharp) or 2.89 ms (smoothed) for the emulators' software Fit**. The
      hardware stretch costs more CPU, not less, so the emulators keep
      scaling in software. Hardware Fit (320x213 at y 13: HSCALE
      0x100005fe, VSCALE 0x10000600), Full (VSCALE 0x10000552) and 1:1
      (240x160 at 40,40, scale 0x800) all showed; Y rows read back through
      the window: 0 of 160 differ.
    - **Overlays over the video layer work**: priority set so the video
      layer is under RGB layer 1 (MLCCONTROLT 0x00000c0a while it ran) and
      layer 1's black made see-through, text drawn in the framebuffer
      (a caption, "60 fps", "State 1 saved") showed on top of the stretched
      picture. With the firmware's priority 0 the video layer covers the
      framebuffer (step 3: no caption). Everything was put back on exit
      (CONTROLT, CONTROL2 0x00000010, exit code 0).
- **Never switch the framebuffer to 16 bits a pixel through the driver.**
  FBIOPUT_VSCREENINFO
  with RGB565 is accepted (the driver reports 16 bpp, line 640, the same
  smem_start 0x05600000 and length 230400), but: copying was slower (1.82 ms
  for half the bytes), the picture showed about 149 rows (95 KB) away from
  where the driver said the screen starts, and switching back to 24 bits
  hung the display: the screen froze, and even the power-off screen didn't
  show; a power-off and on fixed it *(device, 2026-12-12)*. Snes9x4C uses a
  16-bit SDL screen, so SDL does something more (or the menu re-sets the
  display).
- **16 bits a pixel through the display controller's registers, as notaz
  does** *(PC tests only, 2026-12-13; not yet run on the device)*. notaz's
  Caanoo/Wiz emulators (`cores/pcsx_rearmed/frontend/plat_pollux.c`,
  `pollux_changemode`; PicoDrive's `vid_pollux.c`) never ask the driver:
  they write RGB layer 1's HSTRIDE (0xC000405C) = 2, VSTRIDE (0x4060) = 640
  and the format in CONTROL1's (0x4058) top half = 0x4432 (RGB565; 0x4653
  is the boot's 24-bit BGR), with bit 4 set to apply it at the next vsync;
  the address (0x406C) stays. The emulators do that now (`fb16_on` in
  `retro.c`), only when the registers read exactly as the Caanoo leaves them
  (0x4653d020-style control, 3, 960, the driver's address), and check the
  write by reading back. Put back (screen cleared, then 3, 960, the old
  control) on quit, crash, SIGTERM/INT/HUP and before every exec; a run that
  finds 0x4432/2/640 takes it for one of ours left behind, and `emu.gpe` ends
  with `--screen-reset`. A file `config/screen24` in `game/emu/` keeps 24.
  Why: every core draws RGB565, so a 1:1 picture becomes a `memcpy` of its
  rows instead of a conversion (17 cycles a pixel, about 2.5 ms of an SNES
  frame at 530 MHz) and the screen gets two thirds of the bytes. Unknown
  until the device runs it: whether the copy keeps the 24-bit mode's speed
  (the driver-switched try measured 1.82 ms, slower); the speed test app
  logs "the picture to the screen" for both modes.
  **On the device** *(2026-12-13)*: the menus and games look normal at 16
  bits, and Final Fantasy VI Advance's busy state ran at 60 frames a second
  in the speed test (no sound). The user saw the third run "all
  pixellated and messed up" and took it for a fault; taken then for the
  switch back not having applied. Later, described as "blown up,
  pixellated, and wrong colors": the speed test's runs 3 and 4 are Fit with
  smoothing (240 stretched to 320, every third pixel doubled and blended)
  and the user plays at 1:1, so most likely that look, not a fault (every
  run's start logged the layer correctly at 24 bits; unconfirmed whether
  runs 3 and 4 looked alike). Since then each
  switch also sets MLCCONTROLT's bit 3 (as notaz does), waits up to 60 ms
  for layer 1's dirty bit to clear, and logs what it reads back; a 24-bit
  run that finds the layer left at 16 bits puts it back before drawing.
  With that, every run's start read 4653d020/3/960 again and the third run
  looked right *(device, 2026-12-13)*. **Measured (speed test, 600 frames
  of a save state, frameskip off)**: Final Fantasy VI Advance at 739 MHz,
  1:1: 22.95 ms a frame at 24 bits (the picture 1.66 ms), 22.17 at 16 (1.06);
  Fit with smoothing: picture 2.56 -> 1.61 ms. Mega Man 7 at 530 MHz, 1:1:
  31.07 -> 29.79 ms (picture 2.85 -> 2.00); Full with smoothing: 32.32 ->
  30.27 (picture 4.51 -> 2.73). So 0.6-1.8 ms a frame saved, 3-6%. The 16-bit
  1:1 picture is still slow for a copy (SNES: 114 KB in 2.0 ms at 530 MHz,
  57 MB/s, where a ready 24-bit row copied at 271): most of it is reading
  the core's picture back from memory, or the controller slowing writes at
  16 bits (the driver-switched try also measured slow copies); unknown which.
  Whole-run times move about 1 ms between runs of the same work (Fit at 16
  bits came out 1.2 ms slower than at 24 though its picture took 0.95 ms
  less), so a whole-frame difference under ~1 ms is noise. gpSP built
  `-O2 -flto`: 21.40 ms against 22.17 (within that).
- **Don't `memcpy` straight from a core's picture to the screen** *(device
  logs, 2026-12-13, 740 MHz, 16-bit screen, 1:1)*: musl's `memcpy`
  (`src_aligned`) was 36% of Super Metroid's samples, the picture up to
  7.0 ms a frame (114 KB: 16 MB/s), 12% of Final Fantasy VI Advance's (3.6
  ms in play, against 1.03 in the speed test). The 24-bit path never did
  this: it reads the core's rows into a cached row and writes that out. Most
  likely the ARM926 handles cache-missing reads interleaved with writes to
  the (uncached, buffered) screen badly; how badly moves with the game.
  Since then 1:1 goes through a 4 KB cached block: rows read in, then
  written out (`RETRO_DIRECT16=1` keeps the straight copy; the speed test
  times both). Not yet measured on the device.
- **Mega Man 7's miniboss at 55-60 frames a second** *(the user, device,
  2026-12-13, by the FPS counter in play)*, with the block copy, 740 MHz,
  Frameskip Auto, Transparency On, Fast sound On, Fast sound CPU On, Less
  slowdown Off, Speed hacks On (its intro: about 42). The same spot measured
  29.5-35.8 ms a frame at 530 MHz earlier that day. Transparency stays on:
  most games need it (Super Metroid's tiles go wrong without it, the user).
- **Super Mario Kart needs its speed hacks** *(device log, 2026-12-13, 740
  MHz)*: with them (10 applied) 7.6 ms a frame over its first 600 frames;
  with Speed hacks and Fast sound off (its own settings) 22.6 ms, 140 sound
  top-ups from the core. That second run then froze the whole Caanoo (no
  CRASH line: the live log stopped mid-race, the next session began
  afresh), on a bench supply wired to the battery contacts at 4.2 V. Cause
  unknown: the overclock under full load, a voltage dip from the leads, or
  both. An emulator crash would have been logged.
- **Benchmark runs of the same work vary by several ms** *(device,
  2026-12-13, a second speed test)*: Mega Man 7 at 530 MHz, 1:1, 16-bit:
  29.79 ms one day, 29.48 the next, while 24-bit went 31.07 -> 35.83, and
  Full with smoothing came out slower at 16 bits than at 24 (34.13 against
  32.34) though its picture took 1.96 ms less. The picture's own time is
  steady (2.77-2.85 / 1.65-2.00 ms): trust that, and repeat a whole-frame
  comparison before believing a difference under ~3 ms.
- **The FPS counter counted frames, not time, whenever `RETRO_FRAMES` was
  set** (the tests' repeatable mode), so the speed test showed "60 fps"
  while Mega Man 7 ran at 33 a second *(device, 2026-12-13)*. Benchmarks
  time it now; normal play always did.
- **Profile-guided builds with the toolchain's libgcov** *(PC, 2026-12-13)*:
  `-fprofile-generate` links against `arm-none-eabi`'s `libgcov.a`, built
  for newlib; with musl it needs only one thing more, newlib's
  `_impure_ptr` (it finds stderr at word 3 of `struct _reent`): `retro.c`
  gives one under `-DPGO_GEN`. It can't make folders, so the folder must
  exist; `GCOV_PREFIX_STRIP=64` drops every folder of the object's path and
  the files land flat under `GCOV_PREFIX`. An exec skips the exit handlers:
  `__gcov_dump()` first. The using build must be the same source: the
  dump call's arc counts, so it calls an empty `__gcov_dump` in a file of
  its own (`tools/pgo_stub.c`; in the same file it would be inlined before
  the counts are read: "control flow ... does not match its profile data").
- **`register range not in ascending order`** warnings in the SNES link
  (37 of them, from LTO) are all Snes9x 2002's `memset32` (`asmmemfuncs.h`):
  every register in those `stm` lists holds the same fill value, so the
  order the assembler stores them in can't matter. Harmless.
- **Snes9x4C** (SiENcE, 2010; Snes9x ~1.39 in C, SDL 1.2, dynamically
  linked against the firmware's libraries) asks SDL for a **16-bit screen**
  (its picker's `config.txt`: `screendepth=16`); see the rule against
  switching to 16 bits above. Its picker also
  pointed at `game/Emul_pocketsnes/roms/`: PocketSNES was on that card once.
- **DrPocketSnes 7.2.0** (Bitrider, 2011, the Caanoo release; folders
  `Emul_pocketsnes`, `Emul_pocketsnes_Fast` on the user's old card) is the
  codebase libretro's Snes9x 2002 comes from (ours reports "7.2.0"). On the
  Caanoo it runs the **ARM assembly CPU and APU cores** (the ones that no
  longer build in libretro's copy), loads notaz's **wARM** kernel module
  (`warm_2.6.24.ko`, r2: changes cache/buffer bits of memory regions,
  `/proc/warm`), sets the **CPU clock** from its menu (through `/dev/mem`),
  and uses SNES Advance's speed-hack list (`snesadvance.dat`). Two builds:
  "compatible" and "fast" *(from its files)*.
- **They also profile themselves**: 100 samples a second of CPU time
  (`ITIMER_PROF`, skipping menus and the wait for the next frame); on quit
  the busiest code goes to `log.txt` ("profile top:"), and
  `apps/emu-src/tools/profile.sh log.txt <elf>` sums it by function. Under
  qemu the program runs about 8 times faster than on the Caanoo (Kirby's
  Avalanche: 1.5 ms a frame against 12), so qemu's figures only show where
  time goes, not how much.
- **The sound driver plays whole 32 KB fragments**: on close, a half-filled
  one is played out with leftovers from earlier sounds, a noise burst *(device:
  noise after the System Test's tones and beep)*. Write silence to the end of
  the fragment before closing (System Test and MATCH FILED do) *(device:
  no noise after the fix)*.
- **The sound driver plays old sound when it runs dry.** If the program
  stops writing while `/dev/dsp` is open (a pause, a slow save with `sync`
  on the card), or closes it mid-fragment, it plays what is left in its
  buffer: noise *(device: quitting a game in the GBA emulator, which saved
  before closing the sound; then opening its HOME menu, which closed the
  sound after 2 KB of silence that didn't end on a fragment boundary)*.
  So never leave old sound in the buffer: keep feeding silence while paused
  (at the playing level, ~8 KB), and before anything slow or closing, write
  a whole buffer of silence ending on a fragment boundary. Let the extra
  silence play out before going on, or the sound lags the picture. The
  driver accepts 16 fragments of 2 KB (`SETFRAGMENT 0x10000b`) *(device: GBA
  emulator log)*, but **closing it plays noise** however much silence came
  first, on 2 KB or 32 KB boundaries *(device: quitting the GBA emulator,
  twice)*, while an open device fed silence never has. **Fix: silence, then
  `SNDCTL_DSP_RESET` (0x5000), then close**: the driver accepts the reset and
  the noise is gone *(device: "sound: reset ok", no noise, 2026-12-12)*.
  Programs using the default fragments (System Test, MATCH FILED) close
  quietly after a 32 KB pad.
- **Slow card writes outlast any silence queued ahead** (a 416 KB save state
  plus `sync`: about a second), so a thread keeps feeding the sound while
  they run *(device: noise after saving a state before the thread; quiet
  with it)*.
- **Sleep granularity is coarse** (likely HZ=100): 30 × `nanosleep(16.7 ms)`
  took 898 ms, worst 13.3 ms late *(device)*. Don't pace 60 Hz with sleeps
  alone; pace on blocking sound writes or sleep short and spin.
- **Speed** *(device)*: BogoMIPS 264.6 (533 MHz ARM926EJ-S, "AESOP_POLLUX");
  a 2-instruction integer loop body runs ~87 M iterations/s, about 5.6×
  slower than qemu on this PC; one soft-float multiply-add ~200 ns.
  MemTotal 84 MB, ~42 MB free and ~35 MB cache with the menu gone.
  MATCH FILED's frame takes ~12 ms of work on the device (1.3 ms in qemu).
- Test native programs under `qemu-arm-static` with the screen, input and
  sound pointed at files (`apps/matchfiled-src/test.sh`). This PC has binfmt
  set up, so the device BusyBox can run ARM programs from a `.gpe` too.
- Launch through a shell `.gpe` that runs the binary and then `exec`s the
  menu: if the program crashes, the menu still comes back.

- **A failing SD card looks like "card inserted, nothing on it"** *(device,
  2026-12-13: the user's SanDisk 32 GB, SD32G, made 10/2021)*: the menu saw
  the card but loaded no theme, games or apps. In this PC's built-in SD slot
  (`mmcblk0`) sector 0 read as junk (no partition table) and the whole FAT32
  filesystem one sector later than its header says (boot sector at 8193,
  hidden sectors 8192); a Windows PC's card reader read the same card
  normally. Another card worked in the Caanoo at once. Copy everything off
  through the reader that still works and replace the card. The Display Test
  was ruled out: it had not run since the last good copy. Imaging it in the
  PC's slot crawled at about 0.35 MB/s: the kernel logged "Timeout waiting
  for hardware interrupt" around 1.1 GiB in, the card accepting each read
  (status 0x900: transfer state, ready, no error bits) but sending no data
  for 10 s. The slot ran it at UHS-I SDR104, 1.8 V (Host ctl2 0x804b). A
  dying card can stall without setting a single error flag. It came with
  the second-hand Caanoo, made 10/2021, history unknown.
  Later the same day the full image stopped with a read error at 2.6 GB
  (102 timeouts), yet put back in the Caanoo the card worked again, and
  Windows copied it at normal speed. So "dying card" is not proven: the
  failures were all in the PC's slot at its fastest mode, which the
  Caanoo's slow slot never uses. The card may only fail at high speed, or
  the slot's driver may not get along with it. A full read in a USB card
  reader settles it. The two FAT copies differed by 1,319 bytes, which
  points to cut-short writes. *(PC and device, 2026-12-13)*

## The menu (`/usr/gp2x/gp2xmenu`)

- Startup: `/etc/profile` runs `./gp2xmenu --boot`. *(firmware)*
- **Autorun** *(firmware: read from the menu's code; BENCO Themes uses it,
  still untested on the device)*: if `/mnt/sd/autorun.ini` exists, the menu
  reads `[autorun] enable` (default 1) and `runonce` (default 1), and
  `[info] path`. With `enable` set and (`runonce=0` or `--boot`), it runs
  `/mnt/sd/<path>` if executable. Without the ini it falls back to
  `/mnt/sd/autorun.gpu`. There's no `--disable-autorun`. A hook must finish
  by starting the menu **without** `--boot`, or it loops. `--boot` also runs
  `/root/start.sh boot` (harmless).
- **Skin overrides** *(firmware)*: before drawing the wallpaper and list
  background, the menu checks for `/mnt/ubifs/usr/gp2x/main_bg.png` (320×240)
  and `list.png` (320×187, RGBA). It uses them if they exist, and otherwise
  falls back to the stock `/usr/gp2x/imgmain/main_bg.png` and
  `/usr/gp2x/imgcommon/list.png`. Deleting the overrides restores stock.
- **There's no stock theming app.** Skin Maker, on our SD card, is homebrew.
  It `cp -f`s images over the two override files, which writes the internal
  flash (from an earlier reading of its script).
- **Hidden skin system** *(firmware)*: the menu also understands a `[skin]`
  section (`use=`, `name=`, default `Default.gps`) in `common.ini` and skin
  packages in `/mnt/nand/skin/`. No menu option exposes it, and this Caanoo's
  `common.ini` has no `[skin]` section. Turning it on means writing
  `common.ini` in internal flash, so we don't use it.
- Settings live in `/mnt/ubifs/usr/gp2x/*.ini`. `startup0.sh` to `startup4.sh`
  there are saved Wi-Fi profiles (with passwords), not boot hooks.

### Menu images and font

*(firmware, device)*

- Images: `/usr/gp2x/img*/`, all flat folders: `imgmain` (main menu, 953 KB),
  `imgcommon` (shared list parts), `imgtitle`, `imgsetting`, `imgmusic` (2.2 MB),
  `imgmovie`, `imgphoto`, `imgebook`, `imgpopup`, `imgadvice`, `imgwireless`,
  `imgset_locale`, `imgflash`, `imgtvout`.
- Sounds: `/usr/gp2x/run.wav`, `/usr/gp2x/key_move.wav`.
- Font: `/usr/gp2x/HYUni_GPH_B.ttf` (has Korean and Chinese; most fonts don't).
- **Animated PNGs**: `imgmain/menu_*_loop.png`, `imgmusic/visual_1..5.png`,
  `imgwireless/searching.png`. A still image in their place gives a black
  screen instead of the menu *(device, 2026-12-10)*. ImageMagick keeps only
  frame 1: recolor frame by frame (`skins/benco/apng_recolor.py`). Detect with
  `strings | grep acTL`.
- Main-menu labels (`menu_<name>_font{L,M,S}.png`, 98×37, 82×21, 52×16) are
  left-aligned; the menu clips anything past the left edge while the icons
  slide. Keep words at the left of their picture.
- **List file names use the theme's font**: Explorer and Music both show
  BENCO's Terminus *(device, photos 2026-12-11; an earlier note that Music
  kept the stock font was wrong)*. The menu's text routine also calls a bitmap
  font built into `/usr/lib/libunicodefont.so` *(firmware)*; most likely it
  fills in characters the TTF lacks, such as Korean and Chinese with
  Terminus *(untested)*. Their colors are fixed in every list
  *(device: BENCO and stock photos, 2026-12-11)*:
  - normal rows: **mid gray-blue**. It fades toward the bottom of the screen
    in photos, because this LCD's mid-tones shift with viewing angle;
  - the selected row: **white**;
  - the Apps list: **black**.

  So a list background must be **light**, about as bright as the stock
  `list.png` (#E0E0E0). BENCO's dim green (#8aa878) made the names vanish;
  its light LCD green (#cdeab0, same brightness as stock) fixes it. Selection
  bars must be dark enough for white.
- The screen is a TN-style LCD: colors, especially mid-tones, look different
  from above and below. Judge contrast from the stock look, not one photo.
- The music player screen is drawn from `imgmusic` (background, equalizer
  bars, controls) plus shared parts from `imgcommon` (top bar, progress bar,
  clock digits). Theming only the shared parts left the player half BENCO,
  half stock *(device, 2026-12-11)*, so BENCO now themes `imgmusic` too (its
  whole folder goes to RAM: 1.4 MB as recolored). The five equalizer
  backgrounds `visual_1..5.png` are 6-frame animated PNGs, 320×144; the
  player draws album art over them.
- The player writes the **song title in black** on `imgmusic/top_bar.png`, at
  about x 34–153, y 10–22, with the SD icon at ~x 199 *(device, 2026-12-11)*.
  A dark top bar hides it: BENCO puts a light plate behind the title only
  (x 31–195), keeping the right side dark for its light clock and icons.
  How the player handles titles too long for the plate is untested.

## Themes (BENCO Themes)

How the app works, and why. *(firmware, tests; not yet confirmed on the
device after the 2026-12-11 fix)*

- A theme is copied into RAM (`/usr/ramfs/bencothemes`) and laid over the real
  paths with `mount -o bind`. Nothing on flash changes; a restart undoes it.
- A folder under `/usr/gp2x/` is copied whole (stock files plus the theme's)
  and mounted as one. Anything else, including the two skin overrides in
  `/mnt/ubifs/usr/gp2x` (which also holds settings and Wi-Fi), is mounted file
  by file. Never mount over that whole folder.
- RAM cost stays while games run: BENCO is 4.8 MB (3.4 MB before it themed
  the music player), of which the font is 2.6 MB. Changing one image in `imgmain` copies the whole folder (~1 MB).
- **A themed folder can be in use while the app runs**: after the music
  player, `umount /usr/gp2x/imgmusic` failed as busy, although the menu itself
  had quit *(device, 2026-12-11; which program holds it is not known yet, the
  log now names it)*. Turning a theme off must not depend on every unmount
  succeeding: the engine falls back to `umount -l` (lazy: the stock folder is
  back at once, the holder keeps the old copy until it closes it). BusyBox
  1.12 has `umount -l` and `fuser`.
- "Apply at boot" is an `autorun.ini` on the SD card. The boot hook has a
  safe mode: if the menu doesn't come up after a themed boot, the next boot
  skips the theme and removes our `autorun.ini`. Another program's autorun is
  never touched.

## Where things are

- Firmware backup: `apps/device backup/dump/` (`rootfs.tar`, `userdata.tar`:
  private, see rule 7)
- Apps for the SD card: `apps/apps/` (BENCO Themes, BENCO MIDI, Button Probe, DumpOS, Display Test, the emulators' speed lab `emubench` and `emutrain`);
  games: `apps/game/` (MATCH FILED, GBA (gpSP), SNES (Snes9x)). Each mirrors the card folder
  of that name.
- BENCO Themes sources, tests and guide: `apps/themes-src/`
- BENCO skin art: `skins/benco/`
- MATCH FILED (game port) sources and tests: `apps/matchfiled-src/`
- Emulators (musl toolchain, libretro cores, frontend, tests): `apps/emu-src/`
- BENCO MIDI (player, synth, tests): `apps/midi-src/`; sample songs for the
  card's `midi/` folder: `apps/midi/`
- Stick nub and topper: `stick/`
- Port covers: `covers/`
