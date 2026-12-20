BENCO Emulators for the Caanoo
==============================

NES (QuickNES, and FCEUmm for the games QuickNES can't play), Game Boy and
Game Boy Color (Gambatte), Game Boy Advance (gpSP), Super Nintendo (Snes9x
2002), Master System and Game Gear, Genesis (both PicoDrive),
PlayStation (PCSX ReARMed), Doom (PrBoom) and Cave Story (NXEngine) in one
app.

The NES has two emulators. QuickNES plays nearly every game and is fast
enough for all of them at the normal CPU speed. A game it can't play (a
rare cartridge type, Famicom Disk System .fds) goes to FCEUmm by itself:
slower, but it plays almost everything. Both use the same settings and
battery saves; save states made in one don't load in the other.

Your files go in folders at the SD card's root (the app makes them):
  roms/nes/     .nes games, .fds Famicom Disk System disks (unzipped)
  roms/gb/      .gb or .gbc games (unzipped)
  roms/gba/     .gba games (unzipped)
  roms/snes/    .sfc or .smc games (unzipped)
  roms/sms/     Master System .sms, Game Gear .gg and SG-1000 .sg games
                (unzipped)
  roms/md/      Genesis / Mega Drive .md, .gen, .smd or .bin games
                (unzipped; not Sega CD or 32X)
  roms/ps1/     PlayStation discs: .cue with its .bin files, .img with
                its .ccd and .sub, .chd or .pbp (one folder for all; the
                list shows each disc once)
  roms/doom/    Doom's WAD files: doom.wad, doom1.wad (shareware),
                doom2.wad, tnt.wad, plutonia.wad, freedoom1.wad,
                freedoom2.wad, chex.wad, heretic.wad; add-on WADs too,
                next to the game they need
  roms/cave/    Cave Story: one folder a game, holding Doukutsu.exe and
                its data/ folder (the freeware PC version, or a mod made
                from it); the list shows the folders' names
  saves/nes/  saves/gb/  saves/gba/  saves/snes/  saves/sms/  saves/md/
  saves/ps1/  saves/doom/  saves/cave/
                the games' saves and states
  bios/         optional: gba_bios.bin (your own GBA BIOS dump),
                snesadvance.dat (the SNES speed-hack list), your own
                PS1 BIOS (scph1001.bin and the like), disksys.rom (needed
                for Famicom Disk System games), gb_bios.bin and
                gbc_bios.bin (Game Boy boot logos, if you have them)
  photo/        screenshots, where the Caanoo's photo viewer finds them
  art/          small pictures for the grid game lists (see "Game lists
                as pictures"): art/<system>/<game>.shot from your
                screenshots, art/<system>/<game>.box box fronts that
                boxart.py puts there

This folder (game/emu/):
  emu.gpe, emu.png, title_emu.png, README.txt   the app itself
  MANUAL.pdf    the manual: every setting, and what to try when a
                game runs badly
  bin/          the emulators (nes.bin, gb.bin, doom.bin...)
  config/       settings_<system>.cfg, favorites.cfg, systems.cfg, emu.cfg (made
                as you go; ones left in this folder by an older version
                are moved here)
  doom/         Doom's own files: chex.deh and its chexdeh.txt
  boxart.py     for a PC: puts box fronts on the card (see "Game lists
                as pictures")
  BOXART.txt    how to run boxart.py on Windows, macOS and Linux
  logs/         log_<system>.txt (see the end)
To update from a version without these folders, copy the new folder over
the old one, then delete the old .bin files and prboom.wad, chex.deh and
chexdeh.txt from this folder itself (not from bin/ or doom/).

The system list
  Stick up/down, B chooses, HOME quits. Each system shows how many games
  it has, A to Z. The last system used is picked when it opens. Favorites,
  when you have any, is the first row.

The game list
  Stick up/down, L/R a page (hold to keep going), B starts, X makes it a favorite (or not), Y
  back to the systems, HELP I settings, HOME quits. Long names scroll. The
  last game played is picked when it opens. Favorites come first, with a
  star.

Game lists as pictures
  Settings, All systems (the last rows): Game lists picks Names (the list
  above), Screenshots or Box art, for every system's list and Favorites.
  Screenshots: 6 at a time, each game's picture with its name under it.
  Box art: 8 at a time, box fronts, the chosen game's name underneath.
  The stick moves (up/down a row), L/R a screenful; the other buttons as
  in the list.
  A game's screenshot picture is its newest screenshot, until you choose
  one in Photos (HOME, Photos, A on it): then that one stays. Box fronts
  come from boxart.py on a PC (below). In either mode, a game with only
  the other kind of picture shows that; one with none shows its name.
  boxart.py: with the SD card in a computer that has Python 3 (nothing
  else to install), run it from the card (on Windows, double-click it):
      python3 /path/to/card/game/emu/boxart.py
  BOXART.txt, beside it, says how step by step on Windows, macOS and
  Linux. It works out which game each file in roms/ is (from inside the file
  where it can: the cartridge's checksum, a GBA game's code, a PlayStation
  disc's serial number; else from its name), fetches its box front from
  libretro-thumbnails (free box art, on the internet), and writes a small
  picture in art/. --dry-run only says what it would do; --redo replaces
  pictures already there; --system snes does one system. It lists the
  games it couldn't find (also in art/boxart_report.txt). Name those by
  hand in art/boxart_names.txt, one a line, the system and file as in
  roms/, then = and the box art's name, e.g.
      gb/My odd name.gb = Tetris (World) (Rev 1)

Favorites
  The favorite games of every system in one list, each with its system.
  B starts one, X takes it out (its star goes hollow; it stays shown until
  you leave), Y back to the systems, HOME quits. "Game list" in the menu of
  a game started from here comes back here. They're kept in
  config/favorites.cfg.

The menu (HOME, in a game)
  Resume, Save state, Load state (4 slots: stick left/right picks one),
  Screenshot, Photos, Settings, Reset game, Game list, Quit, Save sound.
  B chooses, Y goes back. It comes on as an old TV's picture did, and goes
  the same way (Settings, All systems: Menu effects turns that off). The menu shows when the slot was saved. Saving
  over a state, or loading one, asks first: B again to go ahead.
  Screenshot saves the game's picture, at its own size (NES 256x224, Game
  Boy 160x144, GBA 240x160, SNES 256x224, Master System 256x192, Genesis
  320x224, PS1 usually 320x240, Doom 320x200), as photo/<game> 001.png,
  then 002 and so on.
  Photos shows this game's screenshots, newest first (handy for
  remembering where things are): stick or L/R to the next, B hides the
  line at the bottom, A makes it the game's picture in the Screenshots
  game list, X deletes it (B to confirm), Y back to the menu. It reads
  PNG pictures put in photo/ by a PC too, if their names begin with the
  game's name and a space. Screenshots are filed by the game's name
  alone: two games of the same name on different systems (Tetris on the
  Game Boy and the NES) share their screenshots here.
  Save sound keeps the game's last 10 seconds of sound, for finding crunchy
  or crackling sound: logs/sound_<system>_001_core.wav (as the emulator
  made it) and logs/sound_<system>_001_out.wav (as it went to the speaker),
  then 002 and so on.
  Reset game: if you changed a setting marked "Next start" (CPU speed,
  Speed hacks...), the emulator starts again on the same game, so it takes
  hold; otherwise the game resets. Doom always starts its player again on
  the same WAD (its saves stay).
  HOME held for 1 second, anywhere in a game: save and quit.

Saves
  saves/<system>/<game>.srm    the game's own save (PS1: memory card 1),
                               written when you quit
                               or go to the game list. Quit from the menu
                               or by holding HOME, not with the power
                               switch, or the save is lost.
  saves/<system>/<game>.st1-4  save states.
  saves/doom/<game>/           Doom's own saves (its menu's Save Game:
                               B on a slot names it SAVED, B again saves)
                               and its own settings (prboom.cfg).
  saves/cave/<folder>/         Cave Story's own save (profile.dat, the
                               game's save points) and its settings
                               (settings.dat).
                               Cave Story has no save states.

Buttons (the defaults; change them in Settings)
  GBA                          SNES (its buttons in the same places: the
                               Caanoo has X at the top, A left, B right)
  Stick   d-pad                Stick   d-pad
  B       A                    B       A
  Y       B                    Y       B
  A       Turbo A              X       X
  X       Turbo B              A       Y
  L, R    L, R                 L, R    L, R
  HELP I  Start                HELP I  Start
  HELP II Select               HELP II Select

  NES and Game Boy (as the GBA)
  Stick   d-pad                X       Turbo B
  B       A                    L, R    Turbo B, Turbo A
  Y       B                    HELP I  Start
  A       Turbo A              HELP II Select

  Genesis (A, B, C round the bottom of   Master System and Game Gear
  the diamond, left to right)
  Stick   d-pad                        Stick   d-pad
  A       A                            Y, A    1
  Y       B                            B, X    2
  B       C                            L, R    1, 2
  X       Y                            HELP I  Pause (Game Gear: Start)
  L, R    X, Z
  HELP I  Start
  HELP II Mode
  X, Y, Z and Mode only do something with Controller set to 6 buttons.

  PS1 (its buttons in the same places: Triangle top, Square left)
  Stick   d-pad                L, R    L1, R1
  X       Triangle             HELP I  Start
  A       Square               HELP II Select
  B       Circle               L2 and R2 have no button of their own:
  Y       Cross                give them one in Buttons if a game needs it

  Doom
  Stick   move and turn        L, R    strafe left, right
  B       fire                 HELP I  Doom's menu
  Y       use (doors, switches)
  A       run (hold)           HELP II the map
  X       next weapon
  In Doom's menus B (or Y) chooses and HELP I leaves. Also in Buttons:
  Strafe (hold: the stick strafes), Last weapon, Always run, Turn around.
  Turning starts slowly (for fine aim), then goes at Doom's own speed,
  twice that while running; Settings, Turn speed (after Buttons) makes it
  1.5x or 2x.

  Cave Story
  Stick   move, look up, down      L, R    weapon back, next
  B       jump (in menus: OK)      HELP I  inventory
  Y       fire (in menus: back)    HELP II the game's Options
  X       the map system           A       inventory

Settings (each system has its own, in config/settings_<system>.cfg:
settings_nes.cfg, settings_gb.cfg and so on). Every system starts at Screen
size 1:1 (pixels as the game made them) with Smoothing off; Restore
defaults puts a system back there.
  A game's own settings: in a game's Settings (HOME, Settings), the top
  row "Settings for" (stick up from Screen size) picks All games or This
  game. This game starts from the settings shown, and everything you
  change then (CPU speed and buttons too) is for that game only, kept in
  saves/<system>/<game>.cfg and used every time it starts. All games
  drops them: the game uses the system's settings again. Handy for SNES
  and PS1 games that need their own CPU speed or speed hacks.
  Brightness (every system's Picture settings, under Screen sync): the
  Caanoo's own screen brightness, the one its menu sets, in the same four
  steps (1 dimmest, 4 brightest). It starts at the menu's level and a
  change shows at once, but it is not saved: the menu keeps its setting
  in the Caanoo's internal memory, which the emulators never write. So
  quitting puts the menu's level back, and the next game starts at it
  again. To change it for good, use the Caanoo menu's own Brightness.
  New and not yet tried on a Caanoo.
  All systems (the last rows, the same in every system, kept in
  config/emu.cfg; Restore defaults leaves them be): Game lists (Names,
  Screenshots, Box art: see "Game lists as pictures"), Menu effects (the
  HOME menu coming on as an old TV did, and screens sliding in: into a
  system's games, Favorites, Settings or Photos from the right, back from
  the left; On or Off).
  NES   Picture: Screen size (1:1; 8:7, square pixels; Full, the shape a
        TV showed), Smoothing, Show FPS
        Emulation: Frameskip, Hide edges (the top and bottom 8 lines, which
        TVs hid), Colors (four NES palettes), No flicker (shows more than 8 sprites
        on a line: less flicker, but a few games glitch), CPU speed
        After the buttons: Turbo speed
  GB    Picture: Screen size (1:1; Fit, as large as keeps its shape; Full),
        Smoothing, Show FPS
        Emulation: Game Boy colors (for original Game Boy games: green,
        gray, or Game Boy Color colors where it has them), Color
        correction (Color games as on a Game Boy Color's screen), Frame
        blending (mixes frames as the slow screen did: some games flicker
        on purpose to fake more sprites or see-through), CPU speed
        After the buttons: Turbo speed
  GBA   Picture: Screen size (1:1, Fit, Full), Smoothing, Show FPS
        Emulation: Frameskip, Frame blending, Color correction, BIOS
        (Auto, Built-in, Yours: bios/gba_bios.bin), CPU speed
  SNES  Picture: Screen size (1:1; 8:7, square pixels; Full, the shape a
        TV showed), Smoothing, Show FPS
        Emulation: Frameskip, Transparency (Off is faster but some effects
        go wrong), Sound filter (softer treble, like a real SNES), Sound
        rate (22 kHz mixes fewer samples than the SNES's 32; from the
        next game start), Echo (the SNES's reverb) and Sound smoothing:
        Off is a bit faster for each, and 22 kHz with both off (the
        old "Fast sound") is how they start; a game that goes wrong
        with that may take one of them. Fast sound CPU (on to start
        with) (PocketSNES's audio speed hack: a little faster, but a
        few games' sound or timing may go wrong), Less
        slowdown (a faster SNES CPU: the game's own slowdown goes, but the
        Caanoo has more to do, and it can break games), Speed hacks, CPU
        speed
  SMS   Picture: Screen size (1:1; Fit, as large as keeps its shape, for
        the Game Gear; Full), Smoothing, Show FPS
        Emulation: Frameskip, Region (Auto, US, Japan, Europe: 50 Hz),
        FM sound (the Japanese FM unit: richer sound in the games that
        use it), LCD ghosting (Game Gear: blends frames as its screen
        did), No flicker, Sound quality (22 or 44 kHz), CPU speed
  MD    Picture: Screen size (1:1; Fit; Full, the shape a TV showed),
        Smoothing, Show FPS
        Emulation: Frameskip, Region, Controller (3 or 6 buttons: a few
        old games misbehave with 6), Drawing (Accurate, Good, Fast: Fast
        is quickest but some games draw wrong), No flicker, Sound
        quality, CPU speed
  PS1   Picture: Screen size (Full, the shape a TV showed; 1:1),
        Smoothing, Show FPS
        Emulation: Renderer (Software; GPU (test): the Caanoo's 3D chip
        draws, a test, each game's own, from the next start; GPU (copy):
        the same, its pictures copied to the screen, slower, if GPU (test)
        shows a wrong picture), Frameskip,
        PS1 CPU speed (lower is less work for the
        Caanoo, but too low and games misbehave), Sound smoothing (Off is
        fastest but harsh; Simple, the default; Gaussian, as a real PS1;
        Cubic, the clearest), Sound reverb, Skip lines
        (every 2nd line: faster, stripy), Speed hacks (recompiler
        shortcuts, can break games), BIOS (Auto: yours from bios/ if
        there, else the built-in one), CPU speed (740 to start with)
  DOOM  Picture: Screen size (1:1 and Fit, 320x200 with bars; Full,
        Doom's own shape), Smoothing, Show FPS
        Emulation: View size (100%, 90%, the default, or 80%: the 3D
        view smaller, in a black border, as Doom's own smaller screen
        sizes were: less to draw, so faster in big rooms), Frame rate
        (35, Doom's own; 60 draws in-between
        frames: smoother, twice the work), Cache size (8, 16 or 24 MB for
        pictures and sounds: big maps stutter less with more), Music
        (Adlib, a soundfont, or Off: see below), CPU speed (740 to start
        with)
        Doom's own Options menu (HELP I) has the rest: sound and music
        volume, messages, and so on.
  All   Picture: Screen sync. On (to start with): no tearing, and the
        screen's own rate set to a whole number of refreshes a frame
        (120 Hz for a 60 Hz game, 2 each; 100 for 50 Hz; 105 for Doom at
        35, 3 each), so every frame shows for the same time. Swap only:
        no tearing, the screen at the Caanoo's own 105.75 Hz (frames
        show for one refresh or two: a slight stagger). Off: as before
        (pictures copied into the screen while it shows: tearing).
        Buttons: what each Caanoo button does, USB controller (see
        below), Restore defaults

USB keyboards and controllers (the big USB port on the bottom)
  Everything works by place: a controller's buttons press the Caanoo
  button in the same spot (top is X, left A, right B, bottom Y), so the
  Buttons settings apply to them too. Plug in, unplug, any time.
  Keyboard: arrows move, Enter chooses (B), Backspace goes back (Y), Esc is
  HOME. In a game: S, A, X, Z are the top, left, right and bottom buttons
  (X, A, B, Y), Q and W are L and R, Space is HELP I (Start), Right Shift
  HELP II (Select). Page Up/Down are L/R too: a page in the lists.
  Xbox 360 style (XInput) controllers: ready as they are. The D-pad or
  left stick moves, LB/RB are L/R, Start is HELP I, Back HELP II, the
  Guide button HOME.
  Other controllers (DirectInput): makers number their buttons
  differently, so teach it once: Settings, USB controller, B, then press
  what it asks for (Y skips one). The layout goes in usbpads.txt at the
  card's root, and every BENCO app uses it. Until then it guesses:
  buttons 1-4 left, bottom, right, top; 5/6 L/R; 9 HELP II, 10 HELP I.
  The port gives limited power: a controller with lights or rumble, or a
  keyboard with a hub, may not work.

CPU speed (next game start): 533 is the Caanoo's normal speed; 600 to 780
overclock it. Heavy games need it: Mega Man 7's boss fights run at full
speed at 780 (20.3 ms a frame at 533, 16.2 at 780; a frame has 16.7). The
normal speed comes back when you quit. Too fast for your Caanoo: it may
crash, freeze or even restart it; switch it off and on, and pick a lower
speed. 740 is between 700 and 780: 780 crashed and restarted one Caanoo,
so the PS1, Doom and the SNES start at 740, and a speed of 780 saved before 740 came
became 740. 780 is still there to pick.

The screen: the emulators switch the Caanoo's screen to 16 bits a pixel
while they run (the way the games draw, so less work every frame) and back
to 24 when they end. If the picture ever looks wrong, put an empty file
named screen24 in config/ and they'll leave the screen at 24 bits.

Frameskip: leave it on Auto (the default). It skips drawing only when the
game falls behind and skipping makes it a lot faster: it times that as
you play. Where it would only gain a little (Plok's busy parts, Mega Man
7's boss fights) it draws every picture and the game runs a little slower
instead, which plays better than a choppy picture. The SNES's sound plays
on either way.

Speed hacks (SNES): put snesadvance.dat (from PocketSNES, or SNES Advance)
in bios/. With "Speed hacks" On (the default), a game on its list gets its
busy-wait loops patched as it loads. Off, if a game misbehaves. The log
says "speed hacks: N applied" or "none listed for this game".

SNES special chips: Super FX (Star Fox, Yoshi's Island), SA-1 (Super Mario
RPG), DSP-1 (Pilotwings, Super Mario Kart), DSP-2, C4 (Mega Man X2/X3),
S-DD1 (Star Ocean) and S-RTC. Not the SPC7110, Seta chips or the Super
Game Boy.

PS1 games: new, and not yet timed on a Caanoo; PS1 is a lot for it. Start
at CPU speed 740 (the PS1 default; 780 if yours is steady there) and Frameskip Auto; if a game is still slow, try PS1 CPU speed
45% or 40%, then Skip lines. The built-in BIOS runs most games; a few
need your own in bios/.

NES and Game Boy games are light work: they run at full speed at 533.

Master System and Genesis games: new, and not yet timed on a Caanoo.
PicoDrive was written for the GP2X, a slower machine, so most should run
at full speed. If a Genesis game is slow: Drawing Fast, then a higher CPU
speed. Virtua Racing (its own chip) is the heaviest.

Doom: pick a WAD in the game list:
an add-on WAD finds the game it needs in roms/doom/ (Doom II for MAPxx
maps). It plays at full speed at CPU speed 780, and mostly at 740 (its
default); at 533 it is too slow.
Chex Quest (chex.wad): played on its own, even with doom.wad beside it, as
chex.exe played it: no episode menu, it ends after the fifth level, monsters
drop nothing, and its own words (zorch, flemoids, the level names) from
chex.deh in doom/ here (Simon Howard's patch; chexdeh.txt). A chex.deh
beside chex.wad in roms/doom/ is used first.
Chex Quest 2 (chex2.wad, an add-on): put it beside chex.wad; it is played
over chex.wad with the same rules and words.
Chex Quest 3 (chex3.wad, made for ZDoom): played on its own, all three
episodes, with chex.deh under its own words; monsters drop nothing.
Heretic and Hexen (heretic.wad, hexen.wad) need nothing extra: the player
knows them itself.
Strife (strife1.wad) is not one this player can run: it is a game of its own
on Doom's engine (its own monsters, people to talk to, inventory), which
PrBoom doesn't have. It says so instead of trying.
In big rooms Chex Quest (and Doom) can drop below full speed at 740: View
size 80% draws less still, and the Adlib costs a little less than a
soundfont. (Doom's own Screen Size, in its Options menu, only shows or hides
the status bar here.)
Doom's music: Settings, Music. Adlib is an emulated Adlib card, as on a DOS
PC. The others are soundfonts (.sf2), played by BENCO MIDI's synth: the ones
in BENCO MIDI's folder (apps/bencomidi/, its TimGM6mb) and in
midi/soundfonts/, the first four by name. With one there, Doom starts with
BENCO MIDI's own. It loads at the start, before the WAD (a big soundfont
takes a while). With no soundfont, or one too big for the memory left, it is
the Adlib. Off (the last choice) plays no music at all, only the sound
effects: the fastest. If a level slows down with a soundfont, try the Adlib,
then Off.

Cave Story: the freeware PC version (Doukutsu.exe with its data/ folder) in
a folder of its own in roms/cave/, named as you want it listed: roms/cave/
Cave Story/Doukutsu.exe. Data mods (new maps, scripts, pictures) work the
same way, each in its own folder: Cave Story 4E is roms/cave/Cave Story 4E/.
Not Cave Story+ (Nicalis's version: other files) and not mods that change
the program itself (code patches, beyond the stage table). It runs at 533.
Loading takes about 8 s: it makes its sound effects then. Save at the game's
save points (the floppy disks); each folder has its own save, so a mod never
overwrites the original's. A profile.dat from a PC (or the PSP release) can
go in saves/cave/<folder>/.

logs/log_<system>.txt (log_nes.txt, log_gba.txt...) has each system's messages
from this session, including how many milliseconds each frame took. It is
written when the game ends; while it runs, logs/log_<system>_live.txt gets a copy
every 30 seconds. After a freeze or a reboot, that one has what happened.
Each game's part of the log ends with "the whole run": how long frames
took and whether the sound ran short, even for a run of a few seconds.
The log from the session before is kept as logs/log_<system>_old.txt, so a
problem from last time isn't lost when you start the app again.

Moving from the old GBA (gpSP) and SNES apps: move game/gpsp/roms/* to
roms/gba/, game/gpsp/saves/* to saves/gba/, game/snes/roms/* to
roms/snes/, game/snes/saves/* to saves/snes/, and gba_bios.bin and
snesadvance.dat to bios/. Their settings.cfg can be copied to config/ as
settings_gba.cfg and settings_snes.cfg. Then the old folders and their
.ini files can go.

Built from libretro QuickNES (GPLv2; Shay Green's Nes_Emu), libretro
FCEUmm (GPLv2), libretro Gambatte (GPLv2; sinamas and
the Gambatte team), libretro gpSP (GPLv2), libretro Snes9x 2002
(non-commercial Snes9x license), libretro PicoDrive (non-commercial
MAME-style license; notaz, Dave, irixxxx and contributors; the Cyclone
68000 by FinalDave and notaz) and libretro PCSX ReARMed (GPLv2; notaz, Ari64's
recompiler, Unai's GPU, the PCSX and PCSX-Reloaded teams) and libretro
PrBoom (GPLv2; the PrBoom and Boom teams, id Software's Doom source) and
libretro NXEngine (GPLv3). Source: https://github.com/bropple/BENCO-CAANOO
(licenses/ here says which license covers which program).
chex.deh: Simon Howard's Chex Quest patch (idgames themes/chex/chexdeh.zip;
"You may do anything you like with this file"), as it came.
