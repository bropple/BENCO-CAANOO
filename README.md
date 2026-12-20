<p align="center">
  <img src="docs/BENCO_Logo_README.png" alt="BENCO Holdings" width="420">
</p>

# BENCO-CAANOO

[![license: MIT](https://img.shields.io/badge/license-MIT-78b946)](LICENSE)

Apps for the GPH Caanoo, a handheld from 2010 that was left with an analog
stick, a 533 MHz ARM9, a 3D chip few programs ever used, and a menu. It now
also has an emulator frontend, a terminal, a MIDI player, a menu theme engine
and a game.

<p align="center">
  <img src="docs/emu-systems.png" width="320" alt="BENCO Emulators: the system list">
  <img src="docs/emu-ps1.png" width="320" alt="a PlayStation game in BENCO Emulators">
</p>

**[Download a build](https://github.com/bropple/BENCO-CAANOO/releases/latest)**:
one zip. Unzip it at the root of the SD card; the apps appear in the
Caanoo's own menu. No games, BIOS files or WADs are included. Bring your own.

Everything here was built on a PC, tested under qemu, and then tested on one
Caanoo, by copying files to its SD card and reading the logs it wrote back.
Nothing writes to the Caanoo's internal flash. Take the card out and the
Caanoo is as it was.

---

## The apps

| | where on the card | |
|---|---|---|
| **BENCO Emulators** | `game/emu/` | NES, Famicom Disk System, Game Boy and Game Boy Color, Game Boy Advance, Super Nintendo, Master System, Game Gear, SG-1000, Genesis, PlayStation, Doom and Cave Story, in one app with one menu. [MANUAL.pdf](docs/MANUAL.pdf) explains every setting. |
| **BENCO: MATCH FILED** | `game/matchfiled/` | A puzzle shooter. Sort three or more. The floor is not clear until you do. |
| **BENCO MIDI** | `apps/bencomidi/` | Plays MIDI files through a soundfont, on the Caanoo's speaker. A General MIDI soundfont is built in; bring a bigger one if you like. |
| **BENCterm** | `apps/bencterm/` | A terminal with an on-screen keyboard, BusyBox 1.38 and nano 9.3. A USB keyboard works too. |
| **BENCO Themes** | `apps/bencothemes/` | Themes for the Caanoo's own menu. They live in RAM, and nothing is written to the internal flash. Without the SD card, the Caanoo starts stock. [THEMES-GUIDE.pdf](docs/THEMES-GUIDE.pdf) shows how to make one. |

<p align="center">
  <img src="docs/matchfiled.png" width="260" alt="MATCH FILED">
  <img src="docs/bencomidi.png" width="260" alt="BENCO MIDI playing a song">
  <img src="docs/bencterm.png" width="260" alt="BENCterm with its keyboard">
</p>

---

## BENCO Emulators

One app for every system, with one HOME menu, save states, screenshots,
favorites, and settings per system and per game. Game lists can be names or a
grid of pictures: your own screenshots, or box art that `game/emu/boxart.py`
fetches from a computer (`BOXART.txt` says how, on Windows, macOS and Linux). Each system runs as its own
program (`game/emu/bin/`), so a crash in one emulator does not take the
others with it.

| system | emulator | |
|---|---|---|
| NES, Famicom Disk System | QuickNES, FCEUmm | QuickNES plays nearly everything at full speed. What it can't play goes to FCEUmm by itself. |
| Game Boy, Game Boy Color | Gambatte | |
| Game Boy Advance | gpSP | ARM recompiler. A BIOS file is optional. |
| Super Nintendo | Snes9x 2002 | Super FX, SA-1, DSP-1 and 2, C4, S-DD1 and S-RTC work. Not the SPC7110, the Seta chips or the Super Game Boy. |
| Master System, Game Gear, SG-1000, Genesis | PicoDrive | Cyclone and DrZ80, the ARM-assembly CPUs. |
| PlayStation | PCSX ReARMed | Ari64's recompiler. 2D games and many 3D games run. |
| Doom | PrBoom | Your WADs. Music by Adlib, or by soundfont through BENCO MIDI's synth. |
| Cave Story | NXEngine | The freeware PC version, one folder per copy. |

<p align="center">
  <img src="docs/emu-menu.png" width="320" alt="the HOME menu">
  <img src="docs/emu-settings.png" width="320" alt="the PlayStation's settings">
</p>

**The PlayStation's 3D chip.** The Caanoo has a 3D chip that GPH's own
software barely touched. The PlayStation's Renderer setting can hand the
drawing to it (`GPU (test)`): much faster in 3D games, still a test, and
some 2D screens come out wrong. `Software` is the default, and the one to go
back to. [DESIGN_RULES.md](DESIGN_RULES.md) has everything learned about the
chip, including the parts GPH never documented.

**When a game runs badly**, page 10 of the manual has a table of what to
try, in order. Each system writes a log to `game/emu/logs/`. Send the log
with a question.

---

## The BENCO menu theme

BENCO Themes comes with no themes. The BENCO theme recolors the Caanoo menu's
own images, and those are GPH's, so they are not handed out here. Every
Caanoo already has them. To make the theme from yours:

1. In BENCO Themes, press **X** on the Stock card. The menu's files are
   exported to `apps/bencothemes/kit/stock/` on the card.
2. Copy that folder to a computer with ImageMagick 7 and Python 3.
3. In this repository, with `STOCK_FROM=/path/to/stock` set:
   `bash skins/benco/build_theme.sh`, then `bash apps/themes-src/build.sh`
   (which checks the theme against the same stock files). The theme is now
   in `apps/apps/bencothemes/themes/benco/`. Copy that folder to the card's
   `apps/bencothemes/themes/`.

The result is the same theme, image for image.

---

## Building

Everything is cross-compiled on Linux. The Caanoo's glibc 2.7 is too old for
a modern compiler, so every program is built static against musl and carries
its own C library.

Needs: `arm-none-eabi-gcc`, `make`, Python 3, ImageMagick 7,
`qemu-arm-static` for the tests, `7z` and `xz` for a release.

```sh
apps/emu-src/toolchain/build_musl.sh     # once: musl 1.2.5, SHA-256 checked
apps/emu-src/toolchain/mcc -O2 -o prog prog.c   # then: like gcc, for the Caanoo
```

**The emulator cores** are not in this repository. Clone each one into
`apps/emu-src/cores/<name>/` at the commit it was built from. The build
scripts patch a copy (`cores/fix_*.py`) and never the clone.

| name | repository | commit |
|---|---|---|
| fceumm | https://github.com/libretro/libretro-fceumm | `fb919fb` |
| gambatte | https://github.com/libretro/gambatte-libretro | `b14881d` |
| gpsp | https://github.com/libretro/gpsp | `5819380` |
| nxengine | https://github.com/libretro/nxengine-libretro | `fd1c068` |
| pcsx_rearmed | https://github.com/libretro/pcsx_rearmed | `73926073` |
| picodrive | https://github.com/libretro/picodrive (`--recurse-submodules`) | `1890c29` |
| prboom | https://github.com/libretro/libretro-prboom | `ab781e6` |
| quicknes | https://github.com/libretro/QuickNES_Core | `26bb785` |
| snes9x2002 | https://github.com/libretro/snes9x2002 | `6ffbf9e` |

Then each core and each emulator:

```sh
bash apps/emu-src/cores/build_ps1.sh         # one per core: build_*.sh
bash apps/emu-src/frontend/build_ps1.sh      # one per system -> apps/game/emu/bin/
```

The other apps each have one script, and write into `apps/game/` or
`apps/apps/`, as they go on the card:

```sh
bash apps/matchfiled-src/build.sh
bash apps/midi-src/build.sh
bash apps/bencterm-src/extra/build_tools.sh && bash apps/bencterm-src/build.sh
bash apps/themes-src/build.sh
```

**The PS1 GPU helper and the GPU tests** (`apps/emu-src/ps1gpu/`,
`apps/gputest-src/`) link against the Caanoo's own OpenGL ES library, which
is GPH's and is not here. Point `ROOTFS=` at a dump of your own Caanoo's root
filesystem (a tar).

**Tests** run every program under qemu against a made-up SD card:
`apps/emu-src/tests/test_*.sh` (with test ROMs built from source by
`build_tests.sh`), `apps/matchfiled-src/test.sh`,
`apps/midi-src/tests/test.py`, `apps/bencterm-src/tests/test.py` and
`apps/themes-src/test.sh` (`DEVICE_SH=1` runs it with the Caanoo's own
BusyBox, which is the run that counts).

The two PDFs in `docs/` are built from `apps/emu-src/manual/` and
`apps/themes-src/guide/` with BENCO's own layout tools, which are not
public. The words are in each folder's `words.py`.

---

## Layout

```
DESIGN_RULES.md       every finding about the Caanoo, and the rules that came of it. Read it first.
apps/emu-src/         BENCO Emulators: frontend/, ps1gpu/ (the 3D chip), cores/ (patch and build
                      scripts), toolchain/ (musl), tests/, tools/, manual/
apps/matchfiled-src/  MATCH FILED (and the bitmap font the other apps share)
apps/midi-src/        BENCO MIDI (TinySoundFont and TinyMidiLoader in third_party/)
apps/bencterm-src/    BENCterm, and the BusyBox and nano build
apps/themes-src/      BENCO Themes: the engine's builder, its tests, the guide
apps/gputest-src/     GPU tests, and the OpenGL ES port layer the PS1 renderer uses
apps/probe-src/       the hardware probe
apps/common/          USB controller input, shared by the apps
apps/apps/, apps/game/  the launchers and READMEs, where they go on the card
skins/benco/          the BENCO menu theme's recipe
art/                  the apps' pixel art
publish/              make_release.sh: how a release's two files are made
docs/                 the pictures here, the two PDFs
```

---

## Status

Working, with one known gap:

- The PlayStation's GPU renderer is a test. In some games, 2D screens drawn
  between 3D scenes come out wrong. A screenshot taken while one is on
  screen writes what the chip was asked to draw into the log. That is the
  way to report one.
- Everything was tested on one Caanoo. Other units may run hotter or cooler
  at the CPU speeds offered. 780 MHz is too fast for some.
- The Caanoo has an analog stick where a d-pad should be. BENCO Emulators
  takes a USB controller (Settings, Buttons). For platformers and fighting
  games it is the better way to play.

---

## License

BENCO's own code is MIT. See [LICENSE](LICENSE).

The emulator cores keep their own licenses, one program each: GPL-2.0
(QuickNES, FCEUmm, Gambatte, gpSP, PCSX ReARMed, PrBoom), GPL-3.0
(NXEngine), and non-commercial licenses for Snes9x 2002 and PicoDrive.
BENCterm carries BusyBox (GPL-2.0) and nano (GPL-3.0). Every release
includes an archive with the exact source of each of them. [NOTICE](NOTICE)
has the full list and what each asks of anyone passing a build on. Each
app's `licenses/` folder on the card has the texts.

Not affiliated with GPH, or with anyone else named here.

The floor is clear.
