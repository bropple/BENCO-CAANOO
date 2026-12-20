# Emulators for the Caanoo (work in progress)

Goal: current versions of the NES (FCEUmm), Game Boy and Color (Gambatte),
GBA (gpSP), SNES (Snes9x 2002), Master System and Genesis (PicoDrive) and
PS1 (PCSX ReARMed) emulators, Doom (PrBoom) and Cave Story (NXEngine), which have had a decade of work since their last
Caanoo builds and already run on handhelds with the same CPU core: the older
Miyoo family (New BittBoy, PocketGo, Powkiddy Q90/V90; Allwinner F1C100s,
ARM926EJ-S, 32 MB), the `miyoo` platform in libretro Makefiles. Not the
Miyoo Mini, which is a Cortex-A7.

## Toolchain

The firmware's glibc 2.7 is too old for a modern compiler, so programs are
built **static against musl** and carry their own C library.

```
apps/emu-src/toolchain/build_musl.sh   # once: downloads musl 1.2.5 (SHA-256 checked), builds it
apps/emu-src/toolchain/mcc -O2 -o prog prog.c   # like gcc; adds musl when linking
```

`mcxx` compiles C++ the same way (no C++ library: no exceptions, RTTI or
thread-safe statics; link with `mcc`). `MCXX_STL=1 mcxx` puts GCC's
libstdc++ headers ahead of musl's, for code that uses header-only parts of
the C++ library (`<algorithm>`, `std::string`...); `toolchain/caanoo_stl.h`
gives them newlib's ctype names, and `toolchain/cxxrt.cpp` (compile it in)
supplies `new`/`delete`, `std::string` and the `__throw_*` functions
(they print and abort). `mcc` is `arm-none-eabi-gcc` (ARMv5TE, soft-float, 32-bit enums) with musl's
headers and libraries. musl has no Linux kernel headers: define the few
ioctls a program needs (see `tests/systest.c`).

**Thread-local variables:** `arm-none-eabi-gcc` is built without TLS, so
`__thread` compiles to "emulated TLS", and libgcc's version shares one copy
between all threads. `toolchain/emutls.c` replaces it with a per-thread
version on musl's pthread keys; `mcc` links it into every program.

**Atomics:** ARMv5 has no LDREX/STREX, so GCC compiles `__sync_*` builtins
to library calls, which a Linux toolchain's libgcc has (on the kernel's
"kuser" helpers) and the bare-metal one hasn't. `toolchain/atomics.c` does
them the same way (the compare-and-swap at 0xffff0fc0; the Caanoo's kernel
has kuser helpers version 3); `build_musl.sh` makes `libsync.a` of it and
`mcc` links it, so only programs that use them carry it (PrBoom's
libretro-common, 2026-12-13).

## The manual

`manual/` builds `game/emu/MANUAL.pdf`, a 12-page booklet in the BENCO house
style (as BENCO Themes' guide): `words.py` holds every word, `build.py` the
layout (BENCmag's `floor/house.py`), `figures.sh` the screenshots (the real
emulator under qemu on a made-up SD card; a Legends save state for the PS1
picture: `my-games/saves/ps1/legends.st3`, used when there, or `ST3=`).
It needs BENCmag beside this repo and a BENCO design system
checkout as `$BENCSITE`: one with `benco-design-system/brand/` (the wordmark
and the flag; `kde/`'s copy lacks them, and the PDF then shows broken pictures
without an error). A shallow read-only clone of BENCsite in a scratch folder
does (2026-12-20). Check it with BENCmag's `tools/check.py`.

## Tests

`tests/systest.c`, packaged as the **System Test** app (`apps/apps/systest/`):
memory, the 60 Hz clock, threads and TLS, running generated code (what a
recompiler does), the screen, buttons and `/dev/dsp` (it beeps), and a few
speed figures. It writes `log.txt` in its folder. Under qemu on a PC:
`SYSTEST_NO_DEVICES=1 qemu-arm-static -r 2.6.24 systest.bin`.

## BENCO Emulators: one app

All the emulators ship as one menu entry, **BENCO Emulators** (`apps/game/emu/`,
`game/emu.ini`, the user's request, 2026-12-12; the separate GBA, SNES and
benchmark apps are in `apps/retired/`):

- `emu.gpe` runs any of the programs with `--systems FILE` (the system
  list, `pick_system` in retro.c: the systems whose `bin/<id>.bin` is in
  the app folder, A to Z by name, each with its number of games), then `bin/<id>.bin` for that system's
  game list; Y there exits 3 and the script shows the systems again.
  Messages go to `/usr/ramfs` while a system runs, then to
  `logs/log_<id>.txt` (the first run of a session replaces it, later ones add).
- The player's files are at the SD card's root (`RETRO_ROOT`, set by the
  script from the app's folder, default `/mnt/sd`): `roms/<id>/`,
  `saves/<id>/`, `bios/` (the libretro system folder: `gba_bios.bin`;
  also `snesadvance.dat`), `photo/` (the Caanoo photo viewer's folder).
  The app folder (`game/emu/`, the user's request, 2026-12-13: "cfgs in a
  folder, doom assets in a folder"): `emu.gpe`, its pictures and README at
  the top; `bin/` the programs (the build scripts write there); `config/`
  `settings_<id>.cfg`, `systems.cfg` (the last system), `favorites.cfg`;
  `doom/` chex.deh and chexdeh.txt; `logs/` the logs. A program moves
  those cfgs from the app folder itself into `config/` when it starts
  (`config_move_old`, unless `config/` has one; `tests/test_profiles.sh`,
  `tests/test_systems.sh`), and `emu.gpe` moves old `log_*.txt` into
  `logs/`.
- **Defaults**: every system starts at Screen size 1:1, Smoothing off (the
  user's request, 2026-12-13). Saved settings keep their values; Restore
  defaults brings a system back.
  `apps/roms/` holds our test games in that layout.
- **A game's own settings** (the user's request, 2026-12-13: SNES and PS1
  games differ a lot): `saves/<system>/<game>.cfg`, every setting and
  button, loaded over the global ones when the game starts (so the
  next-start ones, CPU speed and region, count too). A game's Settings has
  "Settings for" above Screen size (it still opens on Screen size): This
  game starts from the values shown, All games deletes the file and puts the
  global values back. Meanwhile the global values are kept apart (`gset`,
  `gmap`), so `settings_<id>.cfg` keeps its own and `last`. Not under
  `RETRO_BENCH`. `tests/test_profiles.sh` (Game Boy, two names for one test
  program).
- **Screenshot** in the HOME menu: the core's last picture at its own size,
  as `photo/<game> NNN.png` (8-bit RGB, stored deflate: no zlib). Both
  cores keep that picture in a buffer of their own until the next frame.
- **Save sound** in the HOME menu (last, so the tests' row counts hold):
  the last 10 s of the core's own sound (its rate) and of what the game
  loop gave the driver (22050 Hz, silence top-ups included) as
  `logs/sound_<system>_NNN_{core,out}.wav`; the log gives each one's loudest
  sample and how many hit full scale.
- `tools/art_emu.sh`: icon and banner, Harold (the user's gpSP picture).
- **Favorites** (`config/favorites.cfg`, shared by every system:
  `<system>/<file name>` a line). X on a game list stars a game (sorted
  first). The system list (`pick_system`) puts a Favorites row first when
  any are on the card; its list (`pick_favorite`) writes the system and the
  game's path to the choice file on two lines, and `emu.gpe` runs
  `<system>.bin --favorite PATH`. "Game list" in that game exits 4
  (`EXIT_FAVORITES`), and `emu.gpe` runs the system list with
  `--favorites`, which opens the favorites list straight away.
  `tests/test_favorites.sh` runs the real `emu.gpe` with stand-in programs
  through all of it.
- **The system list scrolls** (2026-12-13, the user's find on the device:
  with Favorites and seven systems, PlayStation was drawn over the footer).
  Seven 26 px rows fit between the title and the footer (`SYS_ROWS`); with
  more, the list follows the bar and the footer's right shows the place
  (`3/8`). `tests/test_systems.sh`: eight rows, down to PlayStation and
  back, the footer left clear, B on the last row.
- **Photos, the menu effect, grid game lists** (2026-12-20; the first two
  ported from the RG34XXSP's launcher, `rg34xxsp_re/src/common/ui.h` and
  `photos.h`; the grid the tester's request, the user's design, mockups in
  `mockups/`). Code in `frontend/photos.h` and `frontend/grid.h`.
  - **Photos** (HOME menu, after Screenshot; every row below it moved
    down one, and the tests that count rows with it): this game's
    `photo/<game> *.png`, newest first; A makes one the game's grid picture,
    X then B deletes. PNGs are read by our own inflate (stored, fixed and
    dynamic blocks) and filters, every color type and depth, not
    interlaced, up to 1 Mpixel; small ones shown in whole steps, big ones
    averaged down.
  - **Menu effect**: `game_menu` grabs the screen, the first menu picture
    comes through 9 steps (a line of light widening, then the box opening,
    bright at first), and Resume closes it in 8 (`fx_*`). Steps are paced
    like menu frames but don't count as test frames (`RETRO_FX_DUMP=dir`
    writes each); in tests they don't feed sound either.
  - **Wipes** (`slide_next`, `slide_run`): a step into a screen (a
    system's games, Favorites, Settings, Photos) slides it in from the right
    in 12 steps, a step back from the left, on the next whole-screen
    `present`. The system list and a game list are different programs, and
    the screen is cleared between them (the 24/16-bit switch, left alone):
    the one leaving writes its picture to `RETRO_PIC` (emu.gpe:
    `/usr/ramfs/emu_screen`, none without the RAM disk), the next starts
    with `RETRO_SLIDE=1` or `-1` and slides from it (`slide_save`,
    `slide_load`). So on the device the screen goes black while the next
    program loads, as before, then the old list shows and slides away.
    `tests/test_slide.sh`.
  - **Settings, All systems** (after Restore defaults, which leaves them):
    Game lists (Names, Screenshots, Box art) and Menu effects (the menu's
    and the wipes), in
    `config/emu.cfg` (`game_lists=`, `menu_effect=`; `RETRO_LISTS`,
    `RETRO_FX` for a run).
  - **Tiles**: `art/<system>/<game>.shot` (96x72 box) written from each
    screenshot unless the player chose one (flag 1), `.box` (64x86) by
    `game/emu/boxart.py` on a PC. "BTL1", w, h, flags, 3 zero bytes,
    RGB565. The grid reads only these (14 KB at most each), never a PNG,
    so a page of 8 is quick on the device.
  - **The grids**: Screenshots 3 x 2 with names, Box art 4 x 2 without;
    each mode falls back to the other tile, then a plain tile with the
    name. Favorites too. A Settings change from the list (HELP I) takes
    effect when Settings closes.
  - **`boxart.py`** (Python 3 standard library only): identifies each ROM by
    CRC32 against libretro-database's No-Intro DATs (SNES copier headers
    left out), a GBA game code, a PS1 disc serial from SYSTEM.CNF (raw or
    ISO sectors; .cue, .m3u), else by name against the thumbnail repo's
    file list (GitHub's tree API: two requests a system), else
    `art/boxart_names.txt` by hand. Follows libretro-thumbnails' git
    symlinks; prefers the plain release, USA, World, Europe, Japan, then
    English, then the first revision (a "Rev 1" ranked below another
    region once: Tetris on the Game Boy came out as the Japanese one).
    With no card given it uses the card it is on (`../..`); errors (no
    roms/, no internet, macOS python.org's missing certificates) are
    plain sentences, and a double-click on Windows waits for Enter at the
    end. `game/emu/BOXART.txt`: how to run it on Windows, macOS, Linux.
    Tried 2026-12-20 on a made-up card: the user's Legends .img by
    its serial, Cave Story by name, the rest by name, by hand and (with a
    stand-in DAT entry: no commercial cartridge ROM here) by CRC and game
    code.
  - `tests/test_photos.sh` (the viewer, three PC PNGs of different kinds
    checked pixel for pixel, A, delete, the effect's steps),
    `tests/test_grid.sh` (both grids, fallbacks, scrolling, Favorites, the
    setting).
- **USB keyboards and pads** (`../common/usbin.h`, DESIGN_RULES.md; the
  user's request, 2026-12-13): `input_poll` keeps the Caanoo's own buttons
  in `dev_keys` and adds `usbin_poll()`'s each frame, so the lists, menus
  and the button mapping take them as Caanoo buttons. Settings has a "USB
  controller" row (`ROW_PAD`, `pad_setup`): a DirectInput pad's buttons
  asked for by place, saved to `usbpads.txt` at the card's root.
  `tests/test_usb.sh`: a keyboard, a pad with its default and a saved
  layout, and the setup screen, from event files (`USBIN_KBD`,
  `USBIN_PAD`); `../common/test_usbin.sh` decodes XInput reports on the PC.
  XInput is not yet tried on the device.
- **The 16-bit screen** (2026-12-13, after "improve GBA and SNES emulation,
  by any means necessary"): `fb16_on` switches the display controller's
  layer to RGB565 through its registers, as notaz's Caanoo emulators do
  (DESIGN_RULES.md: the driver's way hung the display once). Every core
  draws RGB565, so 1:1 is a `memcpy` of the core's rows and the scaled
  paths (`video_refresh16`, `row16_*`) work in 565, blending with `AVG16`
  (each field's low bit dropped: within one 565 step of the exact average).
  Menus stay 24-bit in `ui_buf`; `present` makes their rows 565; `fill` and
  `text` draw in either depth (`cv_bpp`). Off with `config/screen24`, and in
  tests unless `RETRO_FB16=1` (the dump expands 565 as the 24-bit paths do).
  `--screen-reset` puts a screen left at 16 bits back (`emu.gpe`'s last
  line). `tests/test_fb16.sh`: GBA and SNES at every size, sharp and
  smoothed, and the HOME menu, 24-bit against 16-bit: identical sharp,
  within one step smoothed and in the menus. Not yet run on the device.
- **The speed lab** ("Emu Speed Test", `../apps/emubench`, and "Emu
  Training", `../apps/emutrain`, in the Caanoo's apps menu: a folder each,
  as the launcher wants; `tools/build_lab.sh` makes their programs). Speed Test runs `RETRO_BENCH` on save state 1 of each
  system's last game, 600 frames: 24-bit (`RETRO_SCREEN24=1`) against
  16-bit, 1:1 and the big size with smoothing (`RETRO_SET` can now set
  `scale`), the GBA core built `-O2 -flto` (`GBA_TAG=o2lto`), and the
  trained builds when they're there; `bench: the picture to the screen` is
  new. Training is the GBA and SNES built `-fprofile-generate`
  (`tools/pgo.sh gen`): the player plays; libgcov adds the branch counts up
  in `emutrain/counts/<sys>/`. Back on the PC, `tools/build_lab.sh
  COUNTS_FOLDER` builds `gba_trained.bin` and `snes_trained.bin` with
  `-fprofile-use -fprofile-partial-training`. Under qemu both kinds pass
  `tests/test_gba.sh` and `test_snes.sh` (`GBA_BIN`, `SNES_BIN`). Why it
  should pay here: the ARM926 has no branch prediction (every taken branch
  refills the pipeline) and 16 KB of instruction cache; the counts let GCC
  make the hot paths fall through and keep them together. gpSP's
  recompiled code doesn't change, its C does (memory, video, sound).
- **Brightness** (every system's Picture settings, 2026-12-16; not yet
  tried on a Caanoo). The system's own: GPH's SDL sets it with
  `ioctl(fb, 0x4008445a, {3, value})`, and the menu's four steps are 30,
  35, 40, 50 (`common.ini` `[display] brightness = 1..4`, 3 when missing or
  out of range). The row starts at the system's level; a change is sent at
  once and the system's level is sent back at exit. Nothing is saved:
  common.ini is on the internal flash, read and never written (the user
  chose that over saving it there, 2026-12-16). `RETRO_COMMON_INI` points
  at another common.ini (the test's). `tests/test_brightness.sh`.
- **Screen sync** (every system's Picture settings; On to start with,
  2026-12-14). The Caanoo's LCD refreshes at 105.75 Hz and pictures used
  to be copied into it while it showed them (tearing), paced by a clock
  that moves in 10 ms steps. Now:
  - each picture goes into one of three 16-bit pictures and is swapped
    in at a vsync, halfway through the refresh before its own;
  - the time comes from timer 3 (900 kHz);
  - On also sets the LCD's rate to a whole number of refreshes a frame
    (about 120 Hz for 60 fps) and lets the sound resampler absorb the
    difference.

  Off is the old way. Tests and benchmarks (RETRO_FRAMES) run without it;
  the GPU test app's rounds 3-5 found it all (DESIGN_RULES.md).

## GBA: gpSP

```
apps/emu-src/frontend/build_gba.sh    # -> apps/game/emu/bin/gba.bin
apps/emu-src/tests/test_gba.sh        # under qemu: picture, buttons, sound, menus, states, game list,
                                      #   screenshot, the system list, Y back, a crash
apps/emu-src/tools/art_gba.sh         # the old app's icon and banner (into apps/retired/)
```

- `cores/gpsp/`: `git clone --depth 1` of https://github.com/libretro/gpsp
  (commit 5819380). `cores/build_gpsp.sh` compiles it with the `miyoo`
  platform's flags and the recompiler, into `cores/build/gpsp/libgpsp.a`
  (the full 10 MB code cache: the Caanoo has the memory).
- `frontend/retro.c`: a small libretro frontend, linked statically with the
  core. Screen `/dev/fb0` (1:1, Fit or Full, optional smoothing), buttons
  `event1` (remappable), sound 16-bit stereo 22050 Hz resampled from the
  core's rate (linear, the step's fraction in 15 bits: in 16, a jump of
  more than half the range overflowed 32 bits, crackle on loud sound; found
  2026-12-13 after "PS1 games have sound that is now overdriven") and never left to run dry (menus and slow saves feed it
  silence; closing pads it, then resets the driver), timing by the clock (sleep the bulk,
  spin the last ms) with gpSP's automatic frameskip when behind. A game list
  from `roms/` (long names scroll), a HOME menu (4 save-state slots,
  settings, reset, game list, quit; hold HOME to quit), `settings.cfg`.
  Menus draw off-screen and copy to the screen only when they change.
  A loading screen with a bar: the frontend offers gpSP its file functions
  (libretro VFS v2), sees every read of the ROM and draws the progress.
  The user guide is `apps/game/emu/README.txt`.
- The core's own parts (settings, buttons, core options, picture sizes) are
  in `frontend/core_gba.h`; the rest of `retro.c` is shared with the SNES.
- `tests/gba_test/`: our own tiny GBA program (color bars, a box the
  buttons move, a tone that follows it), so the tests need no game.

## SNES: Snes9x 2002

```
apps/emu-src/frontend/build_snes.sh   # -> apps/game/emu/bin/snes.bin
apps/emu-src/tests/test_snes.sh       # under qemu: screen sizes, smoothing, buttons, sound, a state, quit
apps/emu-src/tools/art_snes.sh        # the old app's icon and banner (into apps/retired/)
```

- `cores/snes9x2002/`: `git clone --depth 1` of
  https://github.com/libretro/snes9x2002 (commit 6ffbf9e).
  `cores/build_snes.sh` compiles it with the `miyoo` platform's choices:
  the ARM-tuned renderer (`ARM_ASM`), the C 65816 and SPC700 cores,
  `LAGFIX`, into `cores/build/snes9x2002/libsnes.a`. GCC 14 calls some of
  its function-pointer assignments errors (`int32` against `uint32`
  arguments, the same on ARM): they are warnings here.
- **Its inline assembly is fixed at build time** (`cores/fix_snes_asm.py`,
  on a copy in `cores/build/snes9x2002/src/`, list in `asm_fixes.txt`): it
  changes registers it declares as inputs, which GCC 14 at `-O3` takes at
  their word; loop pointers drifted and Kirby's Avalanche crashed after
  about 28 s (2026-12-12). Those operands become read-write, and every
  statement gets a `"memory"` clobber. The test ROM turns on color math so
  every line goes through the loop that crashed: the unfixed core dies on
  frame 1.
- Crashes are logged (pc, registers, code addresses on the stack); the
  unstripped programs are kept as `cores/build/gba.elf` and `snes.elf` for
  `arm-none-eabi-addr2line -f -e cores/build/snes.elf <address>`.
- A sampling profile goes to the log on quit; `tools/profile.sh log.txt
  cores/build/snes.elf` sums it by function. Mega Man 7 under qemu: the
  core's tile drawing with transparency, its main loop and screen update
  lead. The Full scaler was 15% until it got its own 256 -> 320 row.
- The core's ARM assembly CPU cores (ASM_CPU, ASM_SPC700, from PocketSNES).
  Every platform in the core's Makefile has them off. Findings (2026-12-12):
  - They only failed to assemble because they `.include "x.s"` while the
    files are `x.S` (fine on a case-insensitive disk): `cores/build_snes.sh`
    makes lowercase copies. The offsets they use into the C `SCPUState`
    are in `os9x_65c816_common.S` and all 48 match the compiler's
    `offsetof` (`os9x_65c816_mac_gen.h` has an older, wrong list, unused).
  - `apu.c` defines a placeholder `Spc700JumpTab_15`; with ASM_SPC700 it
    must be `extern` (a PATCHES entry in `fix_snes_asm.py`).
  - `SNES_ASM=cpu` (the assembly 65816 with the C SPC700, built as
    `snes_asmcpu.bin` with `SNES_TAG=asmcpu`): passes `tests/test_snes.sh`;
    Mega Man 7 and Kirby's Avalanche under qemu give the same pictures and
    sound as the C build (identical for hundreds of frames, then a few
    frames of timing drift); a C build's save state loads and continues
    identically. **No faster on the Caanoo** (2026-12-12, Mega Man 7's
    miniboss, 778 MHz, the same state and picture at the end): 16.77 ms a
    frame against the C build's 16.46. Not shipped.
- Where Mega Man 7's miniboss spends a frame (device profile, 2026-12-12,
  the same at 530 and 778 MHz): S9xMainLoop (the 65816 and SPC700, inlined)
  16%, DrawTile16 9%, video_refresh (our 565 -> 24-bit copy) 9%, memory
  reads 6%, sound mixing 3.5%, libc memcpy 4%. The 1:1 conversion is 41
  instructions per 4 pixels; two 256-entry tables compile no shorter, and
  the measured 17 cycles a pixel is mostly memory stalls.
  - `SNES_ASM=1` (the assembly SPC700 too): Kirby's Avalanche's sound
    clips hard after 11 s (13,835 clipped samples a second): not used.
- The same frontend, built with `-DCORE_SNES` (`frontend/core_snes.h`):
  Screen size 1:1 (256×224), 8:7 (292×224, square pixels) or Full (320×240,
  a TV's 4:3; the default). 512-wide and 448-high frames count as half.
  The core wants the game in memory, so the frontend reads it, through the
  loading bar. Default buttons by position (the Caanoo's X top, A left,
  B right, Y bottom: the user, 2026-12-12); a `settings.cfg` holding the
  first version's guessed defaults is moved to these (`mapver`).
  The user guide is `apps/game/emu/README.txt`.
- `tests/snes_test/make_rom.py`: our own tiny SNES program, assembled by a
  few lines of Python (no 65816 assembler installed): HDMA stripes on the
  top half, the bottom half colored by the button held, color math on (adding 0).
- **Build variants and a benchmark** (2026-12-12): `SNES_TAG=o2 SNES_OPT=-O2
  frontend/build_snes.sh` builds `snes_o2.bin` (in `OUTDIR`, else
  `game/emu/bin/`; the GBA has the same: `GBA_TAG`, `GBA_OPT`) from
  `cores/build/snes9x2002-o2` (`SNES_BIN=` makes `tests/test_snes.sh` test it).
  Mega Man 7 on the device, save state at the miniboss, every frame drawn,
  1:1: **-O3 20.73 ms a frame, -O2 26.26, -Os 22.33, -O2 -flto 20.07**, so
  `-O2 -flto` is the default now. Of those 20 ms, about 4 go to writing the
  picture to the 24-bit screen.
- **Speed hacks** (`core_patch_rom` in `core_snes.h`): the frontend patches
  the ROM in memory before the core gets it, from the user's own
  `bios/snesadvance.dat` on the SD card (SNES Advance's list, as PocketSNES used it):
  the line whose first field is the CRC32 of the ROM without its header;
  its last field is `offset=bytes,...` in hex. Most patches put opcode 42
  (WDM) on a busy-wait branch, which Snes9x 2002's `Op42` treats as "skip
  to the next event, then branch". Snes9x's own Shutdown already catches
  simple loops (Mega Man 7's `LDA $00D4; BEQ`: ~2% under qemu), so the gain
  depends on the game. `RETRO_SET="key=value,..."` overrides settings for
  one run without saving them (the benchmark runs hacks on and off).
- **Fast sound CPU** (`core_started` in `core_snes.h`, `S9xSoundHack` added to
  the core by `cores/fix_snes_asm.py`): PocketSNES's "Audio Performance hack"
  (notaz's). The SNES sound CPU runs once a scanline, at H-blank end, instead
  of between every main-CPU instruction, and `S9xMainLoop` takes its loop
  without the sound CPU. Applied after a game loads, a reset, a state load
  (a state puts the core back to the normal way) and when the settings close.
  Under qemu: Kirby's Avalanche 1.54 -> 1.49 ms a frame, Mega Man 7's
  miniboss about the same; Mega Man 7's sound nearly identical (correlation
  0.998), Kirby's the same music about half a second earlier (boot timing).
  Off by default until it's timed on the device.
- **SNES defaults since 2026-12-13**: Fast sound, Fast sound CPU and 740 MHz
  (Mega Man 7's miniboss at 55-60 frames a second with them, the user).
- **Fast sound split** (2026-12-14, the user: Final Fantasy II goes wrong
  with it): settings `sndrate` (32 / 22 kHz, next start), `echo` and
  `sndsmooth` (On / Off, at once: `S9xFastSound(no_echo, no_smoothing)`),
  defaulting to Fast sound's three; an old `fastsound=` sets all three
  (`core_old_setting`, `CORE_HAS_OLDSET`). `tests/test_snes.sh` checks the
  defaults, an old `fastsound=0` and a mix.
- **Fast sound** (2026-12-13, setting `fastsound`, next start): the core
  mixes at 22050 Hz, the Caanoo's rate (none to resample), with no echo and
  no sample smoothing. `cores/fix_snes_asm.py` adds `S9xFastSound` to
  `soundux.c` (`Settings.DisableSoundEcho`, which `S9xSetEchoEnable`
  honors, and `InterpolatedSound`; `core_started` calls it after loads,
  resets and state loads) and patches `libretro.c`, now compiled from a
  copy in `cores/build/snes9x2002/libretro/` (its `../src/` includes then
  find the fixed headers): `AUDIO_SAMPLE_RATE` becomes a variable, set from
  the `snes9x2002_fast_sound` option as the game loads. Snes9x 1.39's mixer
  takes any rate (PocketSNES offered 22050). The test game makes no sound,
  so `tests/test_snes.sh` checks the rate and the length only.
- **CPU speed** (both emulators, `clk_set` in retro.c): overclocks the
  Caanoo as PocketSNES does (see DESIGN_RULES.md), before the sound opens;
  the log shows the PLL0 value, a timed loop before and after (does the timer
  move with the clock?), and "sound plays at N Hz" after 8 s of play; more
  than 1% off 22050 and the resampler aims at the measured rate.
- `RETRO_GBA_PC=1` (tests, GBA): the interpreter instead of the recompiler,
  and the profiler's ticks log the GBA program counter's most common values:
  how to find a game's busy-wait loop for `gba_over.h`. Final Fantasy VI
  Advance (BZ6E, not in the table) has none in its intro: its time goes to
  a routine in IWRAM (0x030002fc-0x0300034c, likely its sound mixer).
- When the sound queue drops below half its usual 90 ms (the game running
  slow), `core_more_sound` asks the core for more of its own sound back to
  three quarters: the SNES's `S9xMixSamples` (gpSP: none, so silence when it
  nearly runs dry, as before). The log's "game frame" lines count both.
  `RETRO_MORE_SOUND=n` (tests) asks for n more core frames every frame;
  with Mega Man 7's intro under qemu, 50% more sound kept the same
  loudness and share of sound as without.
- Frameskip Auto (the default for both) skips only where it pays, 20% of a
  frame or more (15% to keep at it; it starts drawing all): it times
  drawn frames against skip groups while behind and logs its verdict
  ("frameskip: drawn N ms a frame, skipping M: ..."). Tested in real time
  under qemu with `RETRO_DRAW_COST_MS` (drawn frames slower: skips, full
  speed) and `RETRO_FRAME_COST_MS` (every frame slower: draws all).
- Frameskip Auto skips when behind, at most 2 frames in a row (the cores
  allow 30: a slideshow when the emulation can't keep up even without
  drawing). A steady-pattern version flip-flopped on the device; see
  DESIGN_RULES.md. `RETRO_DRAW_COST_MS` makes drawn frames slower, to test
  frameskip under qemu.
- "SNES benchmark" (retired 2026-12-12 with the one-app move:
  `apps/retired/snes_bench/`, still pointing at the old `game/snes/`; a menu entry
  shows only when its `.ini` has a folder of the same name) runs a screen test
  (`RETRO_SCREENTEST=1`: how fast the picture reaches the framebuffer, several
  ways; the 16-bit mode test is gone, it hung the Caanoo), then plays save state 1 of the last game for 1200 frames
  (`RETRO_BENCH=1`, frameskip off, no input, no srm save). Results go to
  `game/snes_bench/bench.txt`. The benchmark always runs at 1:1, whatever the settings
  say. It logs a CPU speed probe before and after (a timed loop: a
  different number between runs means a different CPU clock, e.g. one left
  by PocketSNES, which sets the clock in hardware until a reboot) and
  fingerprints of the state loaded and of the last picture (the same pair:
  the same emulated work). 1:1 output, converting into a cached row then `memcpy`ing it: 2.5 ms,
  against 5.0 ms converting straight into the framebuffer.

## PS1: PCSX ReARMed

- **Core:** libretro PCSX ReARMed (`cores/pcsx_rearmed`, a git clone of
  https://github.com/libretro/pcsx_rearmed, r26, 2026-12-07), built by
  `cores/build_ps1.sh` with its own `Makefile.libretro` and its `miyoo`
  platform (the same ARM926EJ-S: `-mcpu=arm926ej-s`, Ari64's ARMv5
  recompiler, the Unai software GPU). One CPU core: no threads (recompiler,
  GPU, SPU, CD in line), no physical CD, not position-independent. Into
  `cores/build/pcsx_rearmed/libpcsx.a`; `frontend/build_ps1.sh` links it with
  `retro.c -DCORE_PS1` (`core_ps1.h`) into `game/emu/ps1.bin`. The recompiler
  flushes with `__clear_cache`, which `mcc` sends to `caanoo_clear_cache`; the
  build checks the program calls it.
- **The disc:** the core opens it itself (`need_fullpath`), through the
  frontend's file functions. `.cue`, `.img` (with `.ccd`, `.sub`), `.chd`,
  `.pbp`, `.iso`, `.bin`... The game list hides a `.bin` with a `.cue` of
  the same name, and "(Track N)" files (`list_skip` in retro.c).
- **BIOS:** "Auto" uses a real one from `bios/` (scph1001.bin and the like)
  when there is one, else the core's HLE BIOS, which booted Mega Man Legends.
- **Memory card 1** is the core's libretro-managed card: the frontend's
  `.srm` (128 KB), written on quit like the other systems' saves. Card 2 off.
- **Options** (`option()` in `core_ps1.h`): RGB565 out (what the frontend
  draws), hi-res halved, dithering off, fast lighting;
  settings for frameskip, the PS1 CPU clock (`psxclock`: auto is 57%), Sound
  smoothing (the SPU's interpolation: Off, the core's own default on ARMv5,
  sounded "overdriven" to the user in Mega Man X5, 2026-12-13; Simple to
  start with, Gaussian, Cubic),
  reverb, skip lines, the recompiler speed hacks (`nosmccheck`,
  `gteregsunneeded`, `nogteflags`), BIOS and CPU speed (default 740 since 2026-12-13; 780 before, which crashed
  and rebooted the user's Caanoo in Doom).
- **Renderer** (`renderer`, each game's own; from the next start): Software
  is Unai, as always; GPU (test) is the 3D chip, its pictures shown by the
  display straight from the chip's memory; GPU (copy) the same, read back
  and copied (the way before 2026-12-14); `emu-src/ps1gpu/` (the
  helper `bin/ps1gpu.bin` and `ps1gl.c`, linked into `ps1.bin`; how it works
  in DESIGN_RULES.md, "The PS1 GPU renderer"). The core is built from a copy,
  `cores/build/pcsx_rearmed/src`, changed by `cores/fix_ps1.py`.
- **qemu (2026-12-12), Mega Man Legends (user's own disc, kept off the
  card's files):** boots on the HLE BIOS, intro, title, New Game, the
  first ruins in 3D all draw right; sound plays. Every frame drawn (the
  game draws 30 a second): 1.3-1.9 ms a frame in the intro, 2-3.5 ms in
  the 3D ruins. On the device, untimed; GBA and SNES ran about 8x slower
  there than under qemu.

## NES: QuickNES and FCEUmm, and Game Boy / Color: Gambatte

```
apps/emu-src/frontend/build_nes.sh    # -> apps/game/emu/bin/nes.bin (QuickNES), nes_fceumm.bin
apps/emu-src/frontend/build_gb.sh     # -> apps/game/emu/bin/gb.bin
apps/emu-src/tests/test_nes_gb.sh     # under qemu: sizes, buttons, turbo, sound, battery save
apps/emu-src/tests/test_nes_fallback.sh   # nes.bin hands what QuickNES can't play to nes_fceumm.bin
```

- **QuickNES** (`cores/quicknes`, a git clone of
  https://github.com/libretro/QuickNES_Core, 26bb785, 2026-07-06) is the NES:
  `nes.bin`. FCEUmm was too slow: Super Mario Bros. 3 at 533 MHz took 18-19
  ms a frame (16.6 is full speed), Super Mario Bros. 14-15 even after the
  changes below *(device, 2026-12-13)*. On a native build under cachegrind,
  QuickNES runs 2.4x fewer instructions a frame on both games, with fewer
  cache misses; under qemu 0.77 ms a frame against 1.75 (SMB3). C++:
  `cores/build_quicknes.sh` (its `miyoo` flags, `MCXX_STL=1 mcxx`). It has
  about 60 mappers, the common ones, but not 0's cartridge RAM (no NROM game
  has a battery: the test ROM is MMC1), Disk System or UNIF.
- **Frameskip:** QuickNES asks `GET_AUDIO_VIDEO_ENABLE` whether to draw, and
  a skipped frame skips the PPU's drawing too (FCEUmm's skip only skipped
  its palette pass). The frontend answers with Auto's choice (or Skip 1, 2);
  under qemu Skip 1 takes 32% off SMB3's frame time.
- **The hand-over:** `nes.bin`'s list shows .nes, .fds, .unf and .unif.
  `.fds`/`.unf`/`.unif`, or a game QuickNES won't load, go to
  `nes_fceumm.bin` by `exec` (`fallback()`, the same process: emu.gpe gets
  its exit code), with `--favorite` if started from Favorites. Its "Game
  list" execs `nes.bin` (`CORE_LIST_BIN`). Both headers have the same
  settings, so `settings_nes.cfg` is shared; battery saves (8 KB at $6000)
  are the same file; save states are each core's own.

- **FCEUmm**, now `nes_fceumm.bin` (`cores/fceumm`, a git clone of
  https://github.com/libretro/libretro-fceumm, fb919fb, 2026-11-22):
  `cores/build_fceumm.sh` asks its Makefile for the `miyoo` platform's
  sources and flags (`make print-*`), drops `-fPIC`, and compiles them with
  `mcc` in parallel into `cores/build/fceumm/libfceumm.a`. Two changes:
  - `src/ppu.c` is patched on a copy (`cores/fix_fceumm.py`): its 4-byte
    pixel `memcpy()`s become aligned 32-bit loads and stores. On ARMv5 GCC
    calls `memcpy` for each (no unaligned loads), about 15,000 times a
    frame; Super Mario Bros. under qemu went from 3.7 to 2.3 ms a frame,
    with the same pictures and sound, byte for byte.
  - `src/boards/jyasic.c` is compiled with `-Dsync=jyasic_sync`: its global
    function pointer `sync` took the place of the C library's `sync()` in
    the static program, and the frontend's save on quitting jumped into it
    (Zelda II crashed; games without a battery never call it).
    `toolchain/check_elf.sh` now fails any program with a variable named
    like a C library function.
- **Gambatte** (`cores/gambatte`, a git clone of
  https://github.com/libretro/gambatte-libretro, b14881d, 2026-11-27): C++.
  `cores/build_gambatte.sh` compiles its sources with `MCXX_STL=1 mcxx`
  and `-DDINGUX -DVIDEO_RGB565` (its handheld settings), and
  `toolchain/cxxrt.cpp`, into `cores/build/gambatte/libgambatte.a`.
- The frontend, with `-DCORE_NES` (`frontend/core_nes.h`) or `-DCORE_GB`
  (`frontend/core_gb.h`): the screen sizes (NES 1:1, 8:7, Full; Game Boy
  1:1, Fit 264x240, Full), a few core options as settings, turbo on
  libretro's X and Y (the Caanoo's A and X, as on the GBA), and the rest of
  the options fixed in `option()` (low-quality NES sound at 32 kHz,
  Gambatte's cheaper `cc` resampler, no link cable or rumble).
- **Our test programs:** `tests/nes_test/make_rom.py` (6502) and
  `tests/gb_test/make_rom.py` (SM83, Color only), each assembled by a few
  lines of Python: the whole screen one color, from the buttons; a tone;
  a battery save with a marker, read back on the next start.
- **qemu (2026-12-12), the user's own games (kept off the card's files):**
  Super Mario Bros. 2.3 ms a frame, Zelda II 4.3 (before the PPU patch),
  Pokemon Yellow 1.5, Link's Awakening DX 1.2. A frame has 16.7 ms; the
  device ran GBA and SNES about 8x slower than qemu, so both should run
  at full speed at 533.

## Master System and Genesis: PicoDrive

```
apps/emu-src/frontend/build_sega.sh   # -> apps/game/emu/bin/md.bin, sms.bin
apps/emu-src/tests/test_sega.sh       # under qemu: buttons, sound, battery save, sizes, a state round trip
```

- **Why PicoDrive** (the user's request, 2026-12-13: the Master System and
  the Genesis; anything more is extra): notaz wrote it for the GP2X, and it
  still has a GP2X/Wiz/Caanoo build (`platform/gp2x`, `vid_pollux.c`). Its
  68000 (Cyclone) and Z80 (DrZ80) are ARM assembly. One core plays the
  Genesis, Master System, Game Gear and SG-1000 (and Sega CD and 32X, left
  out of the lists). No N64: the Caanoo's ARM9 has no floating point, and
  nobody has an N64 emulator on the GP2X, Wiz or Caanoo.
- `cores/picodrive/`: `git clone --depth 1 --recurse-submodules` of
  https://github.com/libretro/picodrive (1890c29, 2026-09-26; Cyclone
  3ac7cf1). `cores/build_picodrive.sh` runs its own `Makefile.libretro`,
  `miyoo` platform (ARMv5TE, arm926ej-s, `LOW_MEMORY`, every ARM assembly
  part on, the SVP and SH2 recompilers), on a copy of the sources in
  `cores/build/picodrive/src`: the Makefile generates files next to the
  sources (Cyclone.s, `pico/pico_int_offs.h`). `STATIC_LINKING=0` (the core
  brings its own libretro-common file and PNG code; with 1 it expects
  RetroArch's) and `STATIC_LINKING_LINK=1` (an archive anyway). It builds
  with `-flto`.
- **Two traps generating Cyclone** (its 68000 is written by a program run on
  the PC): run from the Makefile, the generator gets our `CC`/`CXX`
  (command-line make variables reach every sub-make) and is built for ARM;
  the script builds it first with the PC's gcc. And `CFLAGS` must go in the
  environment: on make's command line it replaces the Makefile's
  `CFLAGS += -DCONFIG_FILE=...`, so Cyclone came out with its own default
  settings instead of PicoDrive's `cpu/cyclone_config.h`, and the link failed
  on `Op6602` (the idle-loop patcher's opcodes, exported only with
  PicoDrive's settings). The script checks Cyclone.s exports it.
- The frontend, with `-DCORE_MD` or `-DCORE_SMS` (`frontend/core_sega.h`):
  one core, two programs and folders (`roms/md`, `roms/sms`), each with its
  own settings. `CORE_EXTS` narrows the game list to cartridges (the core
  also lists CD images). The core opens the game itself (`need_fullpath`,
  from `LOW_MEMORY`), through the frontend's file functions: the loading bar
  works. Sound at 22050 Hz by default (the Caanoo's own rate: no
  resampling); 44100 is a setting. Frameskip Auto is the core's own "auto"
  driven by the frontend's `audio_status_cb` (skips only where it pays, as
  for the GBA); no fixed skips. Drawing defaults to "Good" (one pass a line;
  "Fast" draws the frame at once, wrong in games that change colors or
  sprites mid-frame). Buttons by position: the Genesis's A, B, C round the
  bottom of the Caanoo's diamond (A, Y, B); the Master System's 1 and 2 on
  Y and B (and A and X).
- **Our test programs:** `tests/md_test/make_rom.py` (68000, its words
  written out) and `tests/sms_test/make_rom.py` (Z80, a few lines of
  assembler): the whole screen one color from the buttons, a PSG tone, a
  battery save with a marker. The Genesis's SRAM is on odd bytes, and
  PicoDrive saves it as the cartridge has it (16 KB, the marker at bytes
  1, 3, 5, 7). The Master System's Pause is its own interrupt (NMI): the
  program keeps it as a flag. States: 679 KB (Genesis), 75 KB (Master
  System).
- **DrZ80's block input was one byte off** (fixed in `cores/fix_drz80.py`,
  which `build_picodrive.sh` runs on the build's copy after each rsync).
  `INI`, `IND`, `INIR` and `INDR` moved HL before storing the byte read, so
  it landed at HL+1 (HL-1). Phantasy Star saves the tile map under each
  window with `INI` (its routine at $3AA6) and writes it back on closing:
  the user's find on the device, 2026-12-13, holes and garbage in a dungeon
  chest's text box. A save state showed the tile map itself wrong (dungeon
  tiles in the window, no priority bit), the VDP's read buffer and
  PicoDrive's port code right, and the store order the cause. PicoDrive's
  upstream (irixxxx/picodrive) has fixed it; libretro's master hadn't. The
  fix takes upstream's order and flag sum, not its extra undocumented-flag
  helpers. `tests/sms_test` reads "BENC" back from VRAM with INI, INI, INIR
  and turns magenta if it's wrong (it does with the old DrZ80). A save state
  made on the old build keeps the damage the game already saved.
- **On the device** (2026-12-13): Master System and Genesis run well
  (Genesis games at 60 frames a second, a few skipped). Zero Wing had no
  sound, but its file is a known bad dump (`[b1]`).

## Doom: PrBoom

```
apps/emu-src/frontend/build_doom.sh   # -> apps/game/emu/bin/doom.bin
DOOM_WADS=<folder with doom.wad, doom2.wad> apps/emu-src/tests/test_doom.sh
                                      # under qemu: title, a new game from Doom's menu, music,
                                      # sizes, a state round trip, Doom II's title
```

- **The user's request** (2026-12-13): a Doom core for "all the typical
  WADs (doom1, doom2, chex, etc)". libretro PrBoom
  (https://github.com/libretro/libretro-prboom, ab781e6, 2026-11-22) knows
  Doom, Ultimate Doom, Doom II, Final Doom, Freedoom, Chex Quest and Heretic,
  add-on WADs, DeHackEd and the Boom/MBF/MBF21 extensions. Its 2026 rewrite
  (over 1,000 commits since May: Heretic, Hexen, truecolor and HDR, dynamic
  lights, render threads) is heavy for this CPU in places; the version
  before it (93c8e7a, 2025-12-13) is leaner but doesn't route `chex.wad`
  (PWAD magic) and has none of the later fixes. We build the current one,
  with its extras off (core options, `core_doom.h`).
- `cores/build_prboom.sh`: its own Makefile, `platform=unix`, a static
  archive, no threads, no FluidSynth, on a copy of the sources
  (`build/prboom/src`). Three traps: `CFLAGS` on make's command line
  replaces the Makefile's own (include paths): it goes in the environment;
  libretro-common includes `<linux/falloc.h>`, which musl doesn't bring (its
  `<fcntl.h>` has the constants): an empty stand-in in `build/prboom/inc`;
  and the Makefile leaves `retro_dirent.c` out of static builds (RetroArch
  brings its own): the script builds it with the Makefile's rules and adds it.
- **The Adlib music cost more than the game** *(qemu profile, Doom's demo,
  2026-12-13)*. The rewrite emulates the OPL2 chip at its own 49716 Hz and
  resamples every output sample through a 32-tap float filter: with no FPU,
  over half the program's time (`OPL_Resample_Frame` 19%, `__aeabi_fadd`
  15%, `__aeabi_l2f` 12%; 7.5 ms a frame under qemu). `cores/fix_prboom.py`
  (run on the build's copy after each rsync) keeps the same filter in Q15
  integers with 64-bit sums: 3.2 ms a frame, and the music is the same
  (85 dB apart, no sample more than 4 of 32768 off). What's left is the chip
  itself (dbopl, about a third of the time; `sc55_run` in a profile is
  dbopl's code just past that symbol) and drawing (a few %).
- **35 frames a second.** The core's own config defaults to
  `uncapped_framerate` 3 (60, interpolated frames between Doom's 35 tics):
  nearly twice the drawing. `core_started()` sets `movement_smooth` from the
  Frame rate setting (35 by default) and calls `M_ChangeFramerate()`, as the
  core's own menu does; it tells the frontend the new timing.
- The frontend (`-DCORE_DOOM`, `frontend/core_doom.h`): `roms/doom/*.wad`,
  `saves/doom/` (states; Doom's own saves and `prboom.cfg` in a folder per
  game). `prboom.wad` (the core's data: menus, fonts) is built into the
  core: nothing ships beside `doom.bin`. The core's
  "Classic" pad: buttons in `core_doom.h` (B fire, Y use, A run, X next
  weapon, L/R strafe, HELP I menu, HELP II map). Full (320x240, Doom's 4:3)
  by default. Doom's own Save Game works with buttons (a slot is named
  SAVED). States: about 200 KB.
- **WADs:** a PWAD is paired with an IWAD of its kind found in the same
  folder (ExMy: doom.wad...; MAPxx: doom2.wad...). `chex.wad` (PWAD magic,
  a complete game) is paired with `doom.wad` when that is there, alone
  otherwise; both give the same frames *(qemu, 2026-12-13)*. The loading bar
  doesn't move (the core reads WADs itself, not through the frontend's
  file functions): Doom II's 14 MB is about 3 s from the card.
- Under qemu (2026-12-13, the user's doom.wad, doom2.wad, chex.wad): all
  three start, play and save.
- **On the device** *(2026-12-13, 780 MHz, Doom's demo, E1M1, E1M2)*: full
  speed, 14-22 ms of work a frame on average (of 28.6), the worst about
  39 ms (a single frame). Profile: floors 14%, walls 8% (the drawing about
  35% in all), the frontend's picture to the screen and copies 15%, the Adlib
  music 14% (its integer resampler 7%, the chip 6%). At 533 it would be
  about 28 ms: CPU speed defaulted to 780 for Doom (740 since: 780 crashed
  the user's Caanoo, DESIGN_RULES.md). (qemu's 3.2 ms had
  predicted 26 ms at 533: qemu was about 9 times faster here.)
- **The first try didn't start** (2026-12-13): `emu.gpe` runs only the
  systems in its own `case` list, and "doom" wasn't in it: the script quit
  to the Caanoo's menu, with no log. `tests/test_systems.sh` now checks that
  every system in retro.c's list is in the script's.
- **Turn speed** (the user: "way too low", 2026-12-13): the core's
  `G_ScaleMovementToFramerate`, which `M_ChangeFramerate` runs (from the
  frontend at each start too), set half of Doom's turn speeds (320 a tic,
  not 640: 61 degrees a second walking, not 123), at 35 and at 60 frames a
  second. `fix_prboom.py` makes it Doom's own; the Turn speed setting
  (after Buttons) multiplies it by 1.5 or 2 (`core_started`, after
  `M_ChangeFramerate`). The log has the speeds ("turn speeds a frame").
  `tests/test_doom.sh`: 105 frames of stick right in E1M1 come back to the
  same view (one whole turn; two at 2x).
- **Chex Quest** (the user: "the chapters are still DOOM, and the pickups
  say bullets", 2026-12-13): chex.wad has a PWAD header and was played over
  doom.wad (the core pairs a PWAD with a nearby IWAD first). `fix_prboom.py`:
  a PWAD with a whole game's lumps (PLAYPAL, COLORMAP, PNAMES, TEXTURE1,
  STBAR, GENMIDI, ENDOOM) is played alone; with chex.wad as the IWAD,
  `chex_quest` is set and the game follows chex.exe as Chocolate Doom does:
  no episode menu, the end after E1M5, no drops from monsters. Its words,
  and some things and frames, come from Simon Howard's `chex.deh`
  (`frontend/chex/`, from idgames `themes/chex/chexdeh.zip`, "You may do
  anything you like with this file"), shipped in the app folder: the
  frontend names it (`caanoo_chex_deh`, `doom/chex.deh` in the app folder)
  and the core uses it when no `chex.deh` is beside chex.wad. The automap then reads "E1M1: Landing
  Zone". `tests/test_doom.sh` (with chex.wad in DOOM_WADS) checks it, and the
  HOME menu's Reset game (the core's `retro_reset` ends the game: the
  title, after Doom's melt).
- **Chex Quest 2 and 3** (the user's files, 2026-12-13). `chex2.wad` is an
  add-on with no palette, and its ExMy maps sent it to doom.wad: it is now
  paired with `chex.wad` from its folder, and gets Chex Quest's rules and
  `chex.deh` (its title, "Choose difficulty: Easy does it...", zorch,
  "E1M1: Landing Zone"). `chex3.wad` (Chex Quest 3, for ZDoom: DECORATE,
  MAPINFO, LANGUAGE, three episodes) already played alone with the core's
  ZDoom support, but pickups read "Picked up a clip": ZDoom builds it on
  its Chex Quest definitions, so it now gets `chex.deh` too, then its own
  LANGUAGE strings again on top (`caanoo_base_deh`, d_main.c). Its
  monsters drop nothing (ZDoom's Chex monsters have no DropItem; neither
  does its DECORATE). Its level names start with the map ("E1M1: Landing
  Zone"), so the automap no longer shows "E1M1: E1M1: ..." (hu_stuff.c).
  `chex_quest` (one episode, the E1M5 end) stays off for it. Heretic and
  Hexen need no patch (DeHackEd is Doom's; the core knows both games), and
  HACX carries its own DEHACKED lump. `tests/test_doom.sh` checks Chex
  Quest 2 and 3 when they are in DOOM_WADS.
- **Crunchy sound** (the user: "the music gets a bit crunchy", Chex Quest,
  2026-12-13): the core adds the effects at full scale and clamps, so busy
  rooms clipped. A soft limiter (straight to 20000, then bending toward
  32767; `soft_limit` in the core's mixer, the Adlib's output and the
  soundfont mix) replaces each clamp; under qemu no sample reaches full
  scale now. Big rooms at 740 MHz still take about 30 ms a frame (28.6 is
  full speed); the soundfont costs 1-2 ms more there than the Adlib.
- **View size** (the user, 2026-12-13, after the slow big rooms: "can you
  make the doom view a bit smaller, then?"): this core keeps only two view
  sizes (Doom's Screen Size shows or hides the status bar; `screenblocks`
  is 0 or 1). `fix_prboom.py` brings back Doom's screen sizes 9 and 8: the
  Emulation row View size (100%, 90%, 80%; 90% to start with) sets
  `caanoo_view_shrink`, `R_ExecuteSetViewSize` makes the view that share of
  the whole one (320x168 with the status bar: 288x150, 256x134; 320x200
  without: 288x180, 256x160), and `R_RenderPlayerView` fills the border
  black and draws the view through a moved origin (`drawvars` topleft; all
  the renderer's drawing is relative to it, the skybox scratch too). The
  status bar, the full-screen HUD and Heretic's weapon height asked "is the
  view the whole screen?" by its height: they read the unshrunk height
  (`caanoo_view_h`) now. 90% draws about 20% fewer pixels, 80% about 36%; not yet timed
  on the Caanoo (the log's ms a frame will tell). `tests/test_doom.sh`
  checks the default and the 80% border.
- **Strife** (the user: "so Strife doesn't load", 2026-12-13): PrBoom has
  no Strife game code (only a reader for Strife-style dialogue lumps,
  `p_conversation.c`, for ZDoom mods). strife1.wad's MAP01-MAP34 made the
  core take it for Doom II, and the load failed on Doom's missing monsters
  and sprites. `core_refuse` (a new frontend hook, `CORE_HAS_REFUSE`; NULL
  by default) now stops it before the core tries, with a line on the
  screen: strife1.wad, strife0.wad, voices.wad by name, or a WAD with
  Strife's ENDOOM (ENDSTRF) or an IWAD with its global conversations
  (SCRIPT00). Playing it would take a port of Chocolate Strife.
  `tests/test_doom.sh` checks both ways with stand-ins.
- **Reset game restarts the player** (the user, 2026-12-14): PrBoom's
  `retro_reset` is only Doom's End Game, so `core_doom.h` defines
  `CORE_RESET_RESTARTS` and the frontend execs itself on the same WAD
  (checked under qemu with chex.wad: "reset: starting ... again", a fresh
  load, play goes on).
  Every system restarts the same way when a "Next start" setting changed
  since the game began (`tests/test_reset.sh`, the Game Boy test program).
- **Soundfont music** (the user's idea, 2026-12-13): Doom's music through
  BENCO MIDI's synth (`apps/midi-src/src/synth.c`, integer TinySoundFont)
  in place of the Adlib. The Music setting lists "Adlib", up to four
  `.sf2` files and "Off" (2026-12-13: the core's own "off" player, no music
  made at all, as the old standalone Chex Quest port; last, so a saved Adlib
  or soundfont keeps its number). The soundfonts are BENCO MIDI's folder (`apps/bencomidi/`) first, then
  `midi/soundfonts/`, each by name (`core_init`, before the settings are
  read: the row's count and default come from what's there; a soundfont is
  the default when there is one). How it fits together:
  - The core's own "libretro" MIDI player (`midi_player` 4 in this build;
    `core_started` sets it, or 1, the Adlib, or 0 for Off, at each start,
    and restarts the song; Doom's own menu changes it only until then)
    writes raw MIDI through
    `RETRO_ENVIRONMENT_GET_MIDI_INTERFACE`. Its writes all carried
    `delta_us` 0, so a frame's events would start together (up to 29 ms
    off): `fix_prboom.py` times each from the start of the frame's music
    chunk, which is rendered once a frame with the frame's sound.
  - `core_doom.h` turns the bytes into messages, queued with their times,
    and `core_mix` (called after `retro_run`, on the frame's sound after the
    resampler) renders the synth up to each event, plays it
    (`player_midi`, new in synth.c), and adds the music to the effects. So
    it renders at the device's real rate (`out_rate`, 21427 Hz measured, not
    22050: `player_set_rate`, else the notes are ~50 cents sharp), as cheap
    as in BENCO MIDI. 64 voices, 48 sounding at most.
  - The soundfont loads when `retro_init` asks for the MIDI interface,
    before the WAD, with the loading bar; not if its size plus 48 MB is
    more than the free memory (the WAD, the cache, the core).
  - The log reports every minute: the synth's ms a frame (average, most),
    voices, events, and any that missed their frame.
  - qemu: 0 events missed their frame. `tests/test_doom.sh` checks the
    default soundfont, the music, and the third choice.

## Cave Story: NXEngine

```
apps/emu-src/cores/build_nxengine.sh  # the core (from cores/nxengine, a clone of
                                      # libretro/nxengine-libretro), fixed by fix_nxengine.py
apps/emu-src/frontend/build_cave.sh   # -> apps/game/emu/bin/cave.bin
apps/emu-src/tests/test_cave.sh       # under qemu, on the freeware game in the clone's
                                      # datafiles/: the folder list, the buttons, the save
                                      # folder, states refused, a mod's new map and NPC sheet
python3 -I apps/emu-src/tools/make_cave.py OUT [PSP_FOLDER]
                                      # OUT/roms/cave/Cave Story/ (the freeware game) and,
                                      # from a PSP release's data.csz, the mod beside it
```

- **The user's request** (2026-12-13): Cave Story, as the "Cave Story 4E"
  mod (the fourth ending, where everyone is saved). The user's copy is a PSP
  release (its EBOOT's picture reads "Cave Story 4E"); `make_cave.py` lays
  its files over the freeware game and patches its stage table into a copy
  of `Doukutsu.exe`. The games stay on the user's machine and card, never in
  the apps.
- **A game is a folder**: `roms/cave/<name>/Doukutsu.exe` with `data/`; the
  list shows the folder names (`CORE_EXTS` "/Doukutsu.exe"), and the saves
  go in `saves/cave/<name>/` (NXEngine's `profile.dat` and `settings.dat`), so
  a mod's save never meets the original's. No save states.
- **Buttons**: B jump (OK in menus), Y fire (back), X map, L/R weapons,
  A and HELP I inventory, HELP II NXEngine's options. Fixed 320x240, 60 Hz,
  22050 Hz sound: Screen size and Smoothing have one choice each and are
  left out of Settings.
- **`fix_nxengine.py`**: buttons need `retro_set_controller_port_device`
  (called in `core_started`); a mod's files NXEngine's fixed list doesn't
  have are read from the game's folder (logged: "read ... from the game's
  folder"); an unknown NPC sheet in the stage table is taken as none;
  warnings and errors stay in the log; `settings.dat` beside the save. See
  DESIGN_RULES.md.
- **Music stalls fixed** (device log, 2026-12-14): the song synth made 3
  beats at once in emulated `double`, 110-450 ms frames every few beats.
  Now integer, one beat at a time (DESIGN_RULES.md); the same sound under
  qemu (51 dB SNR).
- **Enemies stood still** (device, 2026-12-14): the AI registers itself
  from static constructors and a plain link from `libnxengine.a` dropped
  it all; `--whole-archive` now (DESIGN_RULES.md). The test jumps from New
  game into First Cave and checks the critters move.
- **Checked under qemu** (2026-12-13): the title, New game and the opening
  in both games; 4E's own ending map (`e_Mimi`, stage 76) reached by a
  scratch script edit, drawn and played. Not yet run on the device.
