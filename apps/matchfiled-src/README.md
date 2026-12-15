# BENCO: MATCH FILED for the Caanoo

A port of the browser game `original/benco-match-filed.html` to the GPH
Caanoo. The rules, numbers, sounds and look follow the original function by
function (`src/game.c` is laid out in the same order). What changed for the
Caanoo:

- **Screen**: the 260 × 310 playfield is drawn at 240/310 scale (201 × 240)
  on the left of the 320 × 240 screen; the score, roster and laser-sight
  state sit in a panel on the right. Text is Terminus (the BENCO theme's
  font), from `tools/mkfont.py`.
- **Controls**: stick left/right turns the aim (faster the further it's
  pushed), L/R nudge it, A or B fires, X toggles the laser sight, HELP shows
  how to play (and pauses), HOME quits to the menu. Name entry: stick
  up/down changes the letter, left/right the slot, A confirms.
- **Leaderboard**: `leaderboard.txt` in the app folder instead of a cookie.
  Written once per entry, as a new file then renamed.
- The bomb's fuse is drawn whole; the original's piece canvas clipped it.

## How it's built

There was no Caanoo toolchain here, and the Caanoo's glibc 2.7 is too old to
link against with a modern compiler. So the game began as a **static ARM
program with no C library**: `src/rt.c` starts it, makes the Linux system
calls itself (ARM EABI), and carries its own memory, string and math
functions. Since USB keyboards and pads (2026-12-13: `src/usb.c`, which
includes `../common/usbin.h`) it links musl, the toolchain the emulators
brought (`../emu-src/toolchain/mcc`): built with `-DRT_LIBC`, `rt.c` leaves
the start-up (and `abort`) to musl and keeps the rest. Keep
`-ffreestanding`: without it gcc turns `rt.c`'s own `memset` loop into a
call to `memset`, itself, and the game hangs at start.
`src/plat.c` talks to the hardware: `/dev/fb0`, `/dev/input/event1`,
`/dev/dsp` (OSS). Nothing in the firmware is used, so nothing in it can be
the wrong version.

```
apps/matchfiled-src/build.sh          # -> apps/game/matchfiled/matchfiled.bin
apps/matchfiled-src/test.sh [DIR]     # plays it under qemu-arm, 10 checks (2: USB)
apps/matchfiled-src/tools/art.sh SHOT # icon and banner (SHOT: a test screenshot)
```

Needs `arm-none-eabi-gcc` (Arch: `arm-none-eabi-gcc`), the emulators' musl
(`../emu-src/toolchain/build_musl.sh`, which `build.sh` runs), `qemu-arm-static`,
ImageMagick, Python 3.

USB keyboards and pads (`plat_input`): their Caanoo buttons join the
stick's: a D-pad or arrow key is a full push of the stick; Enter is B (fire),
Esc HOME.

The Caanoo's CPU has **no floating-point unit**: every float operation is a
library call of roughly 100 instructions. Keep floats out of anything done
per pixel or per sample. (A float-per-pixel dashed line once cost half a
frame.) The log prints the frame time every 10 seconds.

## Testing

`test.sh` runs the real ARM binary under `qemu-arm-static`, with the screen,
buttons and sound pointed at files through environment variables
(`src/plat.h` lists them). It plays a scripted game to the end (help screen,
laser sight, a few hundred shots, game over, a name), then runs the launcher
script `matchfiled.gpe` under the Caanoo's own BusyBox from the firmware
backup, checking HOME returns to the menu and the log reaches the card.

Not yet seen on the device: the framebuffer ioctls, `/dev/dsp`, and the speed
at 533 MHz. The game logs all three to `log.txt`.

## On the SD card

It's listed under **Games**: copy `apps/game/matchfiled/` and
`apps/game/matchfiled.ini` to the card's `game/` folder (`/mnt/sd/game`,
which the menu reads the same way as `apps/`).
