# Every word in the emu manual, and nothing else. build.py is layout only.
# Strings may carry inline HTML (<i>, <b>, <code>); words that go through e()
# in build.py (titles, cover lines, the letter) are plain text.
#
# Facts here come from the app (game/emu/README.txt, the settings tables in
# emu-src/frontend/core_*.h) and DESIGN_RULES.md. Check against those when
# either changes.

TITLE = 'EMU'
LINE_L = 'THE MANUAL'
LINE_R = 'FOR THE GPH CAANOO'
SUB = 'Ten systems in one app. What every setting does, and what to try when a game runs badly.'
RUNHEAD = 'BENCO EMULATORS &middot; THE MANUAL'

COVER_LINES = [
    ('Ten systems', 'NES to PlayStation, Doom and Cave Story.'),
    ('One menu', 'HOME, in any game.'),
    ('Every setting', 'What it does, and what it costs.'),
    ('Too slow?', 'Page 11, in order.'),
]

LETTER = [
    'This is the manual for emu, the BENCO emulator app for the Caanoo. One app plays the NES, the Game Boy and Game Boy Color, the Game Boy Advance, the Super Nintendo, the Master System and Game Gear, the Genesis and the PlayStation, and runs Doom and Cave Story.',
    'Games go on the SD card. You bring your own; none come with the app. Everything else the app makes itself the first time it runs: folders, settings, saves.',
    'Most games run well as they are. Most of what follows is for the ones that don’t: which setting to change, in which order, and what it trades away.',
    'The last page is the one to keep open.',
]
LETTER_SIGN = 'R. Triy, Chief Actuarial Officer'

NEED_TITLE = 'WHAT YOU NEED'
NEED = [
    'A Caanoo, and an SD card with emu on it (<code>game/emu/</code>).',
    'Your own games, copied onto the card (page 03).',
    'For a few systems, your own BIOS file (page 03).',
]
KEYS_TITLE = 'EVERYWHERE'
KEYS = [
    ['Stick', 'move'],
    ['B', 'choose, start'],
    ['Y', 'back'],
    ['HOME', 'the menu (in a game); quit (in a list)'],
    ['HOME, held', 'save and quit, from any game'],
]

CONTENTS = [
    ('Where things go', 'The SD card’s folders, one per system'),
    ('The lists', 'Systems, games, favorites'),
    ('Pictures', 'Grids, box art, Photos'),
    ('The HOME menu', 'States, screenshots, quitting'),
    ('Every system’s settings', 'Size, sync, frameskip, CPU speed, buttons'),
    ('Each system’s own', 'NES to Genesis'),
    ('The PlayStation', 'Its settings, and the 3D chip'),
    ('Doom and Cave Story', 'WADs, music, folders'),
    ('When a game runs badly', 'What to try, in order'),
]

# ---------------------------------------------------------------- 01
WHERE = dict(
    kicker='01 · WHERE THINGS GO', title='ON THE CARD',
    lede='Games, saves and BIOS files go in folders at the SD card’s root. The app makes the folders the first time it runs; put the games in them.',
    tree='''<b>roms/</b>          your games, one folder a system
  nes/  gb/  gba/  snes/  sms/  md/
  ps1/  doom/  cave/
<b>saves/</b>         saves, states, a game’s own
               settings: one folder a system
<b>bios/</b>          BIOS files, if you have them
<b>photo/</b>         screenshots
<b>game/emu/</b>      the app
  bin/         the emulators
  config/      settings, favorites
  logs/        what happened, per system''',
    table_head=['folder', 'what goes in it'],
    table=[
        ['roms/nes', '<code>.nes</code>, and Famicom Disk System <code>.fds</code> (needs <code>bios/disksys.rom</code>)'],
        ['roms/gb', '<code>.gb</code> and <code>.gbc</code>'],
        ['roms/gba', '<code>.gba</code>'],
        ['roms/snes', '<code>.sfc</code> and <code>.smc</code>'],
        ['roms/sms', 'Master System <code>.sms</code>, Game Gear <code>.gg</code>, SG-1000 <code>.sg</code>'],
        ['roms/md', 'Genesis and Mega Drive <code>.md</code>, <code>.gen</code>, <code>.smd</code>, <code>.bin</code> (not Sega CD or 32X)'],
        ['roms/ps1', 'a <code>.cue</code> with its <code>.bin</code> files, an <code>.img</code> with its <code>.ccd</code> and <code>.sub</code>, a <code>.chd</code> or a <code>.pbp</code>'],
        ['roms/doom', 'WAD files: <code>doom.wad</code>, <code>doom2.wad</code>, <code>freedoom1.wad</code>... and add-on WADs beside them'],
        ['roms/cave', 'one folder a game, holding <code>Doukutsu.exe</code> and its <code>data/</code> folder'],
    ],
    body=[
        '<b>Unzipped.</b> Games go in as they are, not in <code>.zip</code> files. The list shows a disc once, however many files it has.',
        '<b>BIOS files</b> are optional. <code>gba_bios.bin</code> (the Game Boy Advance; a built-in one is used without it), <code>scph1001.bin</code> or another PS1 BIOS (a built-in one runs most games), <code>disksys.rom</code> (Famicom Disk System games need it), <code>snesadvance.dat</code> (the SNES speed-hack list, page 08).',
        '<b>Saves</b> are written to <code>saves/&lt;system&gt;/</code> when you quit or go back to the list. Quit from the menu or by holding HOME, not with the power switch, or the save is lost.',
    ],
    note='The app brings the folders. The games are yours to bring.',
)

# ---------------------------------------------------------------- 02
LISTS = dict(
    kicker='02 · THE LISTS', title='PICK A GAME',
    lede='emu opens on the system list. Each system says how many games it has. Pick one, then a game.',
    fig_sys=('figures/shots/systems.png', 'The system list. Favorites, when you have any, is the first row.'),
    fig_list=('figures/shots/gamelist.png', 'A game list. The star is a favorite; favorites come first.'),
    keys_head=['press', 'the system list', 'a game list'],
    keys=[
        ['Stick up, down', 'move', 'move'],
        ['L, R', '', 'a page (hold to keep going)'],
        ['Stick left, right', '', 'move, in a grid of pictures (page 05)'],
        ['B', 'open it', 'start the game'],
        ['X', '', 'make it a favorite, or not'],
        ['Y', '', 'back to the systems'],
        ['HELP I', '', 'the system’s settings'],
        ['HOME', 'quit', 'quit'],
    ],
    body=[
        '<b>It remembers.</b> The last system you used is picked when the list opens, and the last game you played in a game list.',
        '<b>Favorites</b> gathers the starred games of every system in one list, each with its system. X there takes a game out; its star goes hollow until you leave. A game started from Favorites goes back to Favorites when you choose Game list in its menu.',
        '<b>Long names</b> scroll when they are picked. Games are in A to Z order.',
    ],
    note='Each system is counted. The count is accurate.',
)

# ---------------------------------------------------------------- 03
PICTURES = dict(
    kicker='03 · PICTURES', title='GAMES AS PICTURES',
    lede='A game list can be a grid of pictures instead of names: your own screenshots, or box art from the internet. And every game keeps its screenshots, to look through from its menu.',
    fig_shots=('figures/shots/grid_shots.png', 'Game lists: Screenshots. Six to a page, the name under each.'),
    fig_boxes=('figures/shots/grid_boxes.png', 'Game lists: Box art. Eight to a page; a game with no box shows its screenshot.'),
    fig_photos=('figures/shots/photos.png', 'Photos, from a game’s HOME menu: its screenshots, newest first.'),
    keys_head=['press', 'in Photos'],
    keys=[
        ['Stick left, right', 'the screenshot before, after (L and R too)'],
        ['A', 'make it the game’s picture in the grid'],
        ['X', 'delete it: B to be sure'],
        ['B', 'hide the bar, or show it'],
        ['Y, HOME', 'back to the menu'],
    ],
    body=[
        '<b>Game lists</b>, under All systems in Settings, picks Names, Screenshots or Box art for every system at once.',
        '<b>Screenshots</b> come from the HOME menu’s Screenshot: the newest is the game’s picture, unless you pick one in Photos with A. A game with no picture gets a plain tile with its name on it.',
        '<b>Box art</b> is put on the card by a computer. <code>boxart.py</code>, in <code>game/emu/</code>, looks at each game on the card, works out which game it is, and fetches its box from the libretro thumbnails. <code>BOXART.txt</code> beside it says how, on Windows, macOS and Linux. A game with no box shows its screenshot, then its name.',
        '<b>The pictures</b> are kept in <code>art/</code> at the card’s root, one folder a system. Your screenshots stay in <code>photo/</code>.',
    ],
    note='Each game has been photographed. The photographs are filed by name.',
)

# ---------------------------------------------------------------- 04
MENU = dict(
    kicker='04 · THE HOME MENU', title='PRESS HOME',
    lede='In any game, HOME stops the game and opens the menu. B chooses, Y goes back to the game.',
    fig=('figures/shots/menu.png', 'The menu. The number beside Save state and Load state is the slot.'),
    rows_head=['row', 'what it does'],
    rows=[
        ['Resume', 'back to the game'],
        ['Save state', 'the whole game as it is now, in one of 4 slots (stick left and right picks the slot). Saving over a slot asks first: B again.'],
        ['Load state', 'back to a saved state. Asks first. The menu shows when each slot was saved.'],
        ['Screenshot', 'the game’s picture at its own size, as <code>photo/&lt;game&gt; 001.png</code>, then 002... It becomes the game’s picture in a grid list too.'],
        ['Photos', 'this game’s screenshots, to look through (page 05). The number is how many.'],
        ['Settings', 'pages 07 to 10'],
        ['Reset game', 'starts the game over. After a setting marked “Next start”, it starts the emulator again too, so the setting takes hold.'],
        ['Game list', 'back to the list, saving first'],
        ['Quit', 'back to the Caanoo’s menu, saving first'],
        ['Save sound', 'the last 10 seconds of sound, as two WAV files in <code>logs/</code>: for reporting crunchy sound'],
    ],
    body=[
        '<b>Hold HOME</b> for a second, anywhere in a game, to save and quit straight away.',
        '<b>The menu comes on</b> as an old TV’s picture did, and goes the same way. A new screen slides in from the right; going back, the one before slides in from the left. Menu effects, under All systems in Settings, turns both off.',
        '<b>States and saves are different.</b> A game’s own save (its save points, its memory card) is kept in <code>.srm</code> and written when you leave. A state is the emulator’s snapshot of everything, any time, in <code>.st1</code> to <code>.st4</code>. States from one NES emulator don’t load in the other.',
        '<b>Cave Story</b> has no states: it saves at its own save points.',
    ],
    note='A state saved is a state kept. It is filed under its slot number.',
)

# ---------------------------------------------------------------- 04
COMMON = dict(
    kicker='05 · EVERY SYSTEM’S SETTINGS', title='SETTINGS',
    lede='Each system has its own settings: changing the SNES’s leaves the NES’s alone. These are the ones every system has. HOME, Settings in a game; HELP I in a game list.',
    fig=('figures/shots/settings_1.png', 'A Game Boy game’s settings. Up, down: a row; left, right: change it.'),
    cards=[
        ('Settings for', 'TOP ROW', '<b>All games</b> or <b>This game</b>: This game keeps your changes from then on for that game alone (<code>saves/&lt;system&gt;/&lt;game&gt;.cfg</code>). All games drops them.'),
        ('Screen size', 'PICTURE', '<b>1:1</b>: the game’s own pixels, sharpest. <b>Fit</b>: as big as keeps the shape. <b>8:7</b>: square pixels. <b>Full</b>: a TV’s shape, or the whole screen.'),
        ('Smoothing', 'PICTURE', 'Softens a picture that has been made bigger. Off is sharp and a little faster.'),
        ('Show FPS', 'PICTURE', 'Pictures drawn per second, in the corner. Most games want 60 (50 for European ones; Doom 35).'),
        ('Screen sync', 'PICTURE', '<b>On</b>: no tearing, the screen’s rate suited to the game. <b>Swap only</b>: no tearing, a slight stagger. <b>Off</b>: tearing.'),
        ('Brightness', 'PICTURE', 'The Caanoo’s own, in its menu’s four steps, from the menu’s; until you quit. Not yet tried on a Caanoo.'),
        ('Frameskip', 'EMULATION', '<b>Auto</b> skips drawing a picture only when the game falls behind and skipping really helps. Off draws every one. Leave it on Auto.'),
        ('CPU speed', 'EMULATION', 'The Caanoo’s speed in MHz. 533 is normal; 600 to 780 overclock it. Heavier systems start at 740. Next start.'),
        ('Buttons', 'BUTTONS', 'Each Caanoo button’s job in a game; turbo ones press themselves. <b>USB controller</b> teaches a pad, for every BENCO app.'),
        ('Restore defaults', 'BUTTONS', 'The system’s settings back as they came. All systems is left alone.'),
        ('Game lists', 'ALL SYSTEMS', '<b>Names</b>, <b>Screenshots</b> or <b>Box art</b>: every system’s game list, and Favorites (page 05).'),
        ('Menu effects', 'ALL SYSTEMS', 'The HOME menu coming on as an old TV did, and screens sliding in. <b>Off</b> for neither.'),
    ],
    body=[
        '<b>“Next start”</b> in a row’s explanation means the change takes hold when the game next starts. Reset game in the menu does that for you.',
        '<b>All systems</b>, the last two rows, are the app’s own: changing them in one system changes them in every one.',
    ],
    note='Every system has its own settings. They have been kept apart deliberately.',
)

# ---------------------------------------------------------------- 05
SYSTEMS = dict(
    kicker='06 · EACH SYSTEM’S OWN', title='PER SYSTEM',
    lede='Under Emulation, each system has a few settings of its own. Most change how the game looks or sounds; some trade accuracy for speed.',
    rows_head=['system', 'setting', 'what it does'],
    rows=[
        ['NES', 'Hide edges', 'hides the top and bottom 8 lines, as TVs did'],
        ['', 'Colors', 'four NES palettes'],
        ['', 'No flicker', 'shows more than 8 sprites on a line: less flicker, a few games glitch'],
        ['Game Boy', 'Game Boy colors', 'for original Game Boy games: green, gray, or the Game Boy Color’s own colors'],
        ['', 'Color correction', 'Color games as a Game Boy Color’s screen showed them'],
        ['', 'Frame blending', 'mixes each picture with the last, as the slow screen did: some games flicker on purpose'],
        ['GBA', 'Frame blending, Color correction', 'as the Game Boy’s'],
        ['', 'BIOS', 'Auto, Built-in, or Yours (<code>bios/gba_bios.bin</code>)'],
        ['SNES', 'Transparency', 'Off is faster, but some effects go wrong'],
        ['', 'Sound rate, Echo, Sound smoothing, Sound filter', 'less sound work for more speed: 22 kHz with Echo and smoothing off is how it starts'],
        ['', 'Less slowdown', 'a faster SNES CPU: the game’s own slowdown goes, but there is more to do and it can break games'],
        ['', 'Speed hacks', 'patches busy loops in games on <code>bios/snesadvance.dat</code>’s list'],
        ['Master System', 'Region, FM sound', 'Auto, US, Japan, Europe (50 Hz); the Japanese FM sound unit'],
        ['', 'LCD ghosting', 'Game Gear: blends pictures as its screen did'],
        ['Genesis', 'Controller', '3 or 6 buttons: a few old games misbehave with 6'],
        ['', 'Drawing', 'Accurate, Good, Fast: Fast is quickest, some games draw wrong'],
        ['Both Sega', 'No flicker, Sound quality', 'as the NES’s; 22 or 44 kHz'],
    ],
    body=[
        '<b>NES and Game Boy</b> games are light work: full speed at 533.',
        '<b>The NES has two emulators.</b> QuickNES plays nearly everything. A game it can’t play (a rare cartridge, a Disk System disk) goes to FCEUmm by itself.',
        '<b>SNES special chips:</b> Super FX, SA-1, DSP-1 and 2, C4, S-DD1 and S-RTC work. The SPC7110, the Seta chips and the Super Game Boy don’t.',
    ],
    note='Each system keeps its own settings. None of them has asked about the others.',
)

# ---------------------------------------------------------------- 06
PS1 = dict(
    kicker='07 · THE PLAYSTATION', title='THE BIG ONE',
    lede='The PlayStation is the most the Caanoo is asked to do. Many games run; the 3D ones need help. Its settings are mostly about where that help comes from.',
    fig=('figures/shots/ps1_settings_1.png', 'The PS1’s settings, first page.'),
    fig_game=('figures/shots/game_ps1.png', 'A PS1 game at Screen size 1:1.'),
    rows_head=['setting', 'what it does'],
    rows=[
        ['Renderer', '<b>Software</b> (to start with): the Caanoo’s CPU draws, as always. <b>GPU (test)</b>: the Caanoo’s 3D chip draws, and the screen shows its pictures directly: much faster in 3D games, still a test. <b>GPU (copy)</b>: the same, its pictures copied to the screen; slower, for if GPU (test) shows a wrong picture. Each game’s own; next start.'],
        ['PS1 CPU speed', 'how fast the PlayStation’s own CPU runs. Auto is 57%. Lower is less work for the Caanoo; too low and games misbehave.'],
        ['Sound smoothing', 'Off is fastest but harsh; Simple, to start with; Gaussian, as a real PS1; Cubic, the clearest.'],
        ['Sound reverb', 'the PS1’s echo. Off saves some work.'],
        ['Skip lines', 'draws every second line: faster, and stripy.'],
        ['Speed hacks', 'shortcuts in the recompiler: faster, but can break games.'],
        ['BIOS', 'Auto: yours from <code>bios/</code> if it is there, otherwise the built-in one. A few games need yours.'],
        ['CPU speed', '740 to start with. 780 if your Caanoo is steady there.'],
    ],
    body=[
        '<b>3D games: try GPU (test).</b> The 3D chip draws polygons much faster than the CPU can. It is a test: if a game shows wrong pictures with it, try GPU (copy), and if that is wrong too, Software. Set it for each game with Settings for: This game.',
        '<b>2D games: stay on Software.</b> Games built from pictures rather than polygons gain little from the chip, and draw best in software.',
        '<b>Buttons.</b> X is Triangle, A Square, B Circle, Y Cross: the PS1’s places. L2 and R2 have no button of their own; give them one in Buttons if a game needs them.',
    ],
    note='The 3D chip was in the Caanoo all along. It has been asked to help.',
)

# ---------------------------------------------------------------- 07
DOOM = dict(
    kicker='08 · DOOM AND CAVE STORY', title='TWO GAMES',
    lede='Two systems are single games: Doom (its WAD files) and Cave Story (the free PC version). They have their own buttons and settings.',
    doom_title='DOOM',
    doom=[
        'Put the WADs in <code>roms/doom/</code> and pick one in the list. An add-on WAD finds the game it needs beside it. Doom, Doom II, Final Doom, Freedoom, Chex Quest, Heretic and Hexen run; Strife does not.',
        '<b>View size</b>: 100%, 90% (to start with) or 80%. A smaller 3D view has less to draw: faster in big rooms.',
        '<b>Frame rate</b>: 35, Doom’s own, or 60 (in-between pictures: smoother, twice the work).',
        '<b>Music</b>: Adlib, a soundfont (from BENCO MIDI’s folder or <code>midi/soundfonts/</code>), or Off, the fastest.',
        '<b>Cache size</b>: memory for pictures and sounds. Big maps stutter less with more.',
        'B fires, Y uses, A runs, X changes weapon, L and R strafe; HELP I is Doom’s menu, HELP II the map.',
    ],
    cave_title='CAVE STORY',
    cave=[
        'The freeware PC version: a folder in <code>roms/cave/</code> holding <code>Doukutsu.exe</code> and its <code>data/</code> folder, named as you want it listed. Data mods go in folders of their own. Not Cave Story+.',
        'It runs at 533. Loading takes about 8 seconds: it makes its sound effects then.',
        'It saves at its own save points, one save per folder.',
        'B jumps, Y fires, L and R change weapon, X the map, HELP I the inventory, HELP II the game’s options.',
    ],
    note='Doom was given a WAD. Cave Story was given a folder. Both were satisfied.',
)

# ---------------------------------------------------------------- 08
SLOW = dict(
    kicker='09 · WHEN A GAME RUNS BADLY', title='WHAT TO TRY',
    lede='Slow pictures, crunchy sound and freezes have causes, and the fixes have an order. Start at the top of each row and stop when it is right.',
    rows_head=['if', 'try, in order'],
    rows=[
        ['A game is slow, or its sound crunches', 'Frameskip Auto. CPU speed 740, then 780 if your Caanoo is steady there. Then the system’s own row below. Crunchy sound is nearly always the game falling behind: the same fixes.'],
        ['…a SNES game', 'Transparency Off (if nothing looks wrong without it). Speed hacks On with <code>snesadvance.dat</code> in <code>bios/</code>. Less slowdown Off.'],
        ['…a Genesis game', 'Drawing Fast.'],
        ['…a PS1 game', 'A 3D game: Renderer GPU (test). Then PS1 CPU speed 45% or 40%, Sound smoothing Off, Skip lines.'],
        ['…in Doom', 'View size 80%. Music Adlib, then Off.'],
        ['The Caanoo freezes, crashes or restarts', 'Switch it off and on, and pick a lower CPU speed. 780 is too fast for some Caanoos.'],
        ['The picture looks wrong in every game', 'Put an empty file named <code>screen24</code> in <code>game/emu/config/</code>.'],
        ['A PS1 game looks wrong on GPU (test)', 'GPU (copy), then Software, for that game alone (Settings for: This game).'],
        ['Things flicker', 'NES and Sega: No flicker. Game Boy: Frame blending. Game Gear: LCD ghosting.'],
        ['A game won’t start', 'Unzip it. Check its folder and type (page 03). Disk System games need <code>disksys.rom</code>; some PS1 games your own BIOS.'],
        ['A save is lost', 'Leave a game by its menu or by holding HOME, never with the power switch.'],
    ],
    logs_title='THE LOGS',
    logs=[
        '<code>game/emu/logs/log_&lt;system&gt;.txt</code> says what happened in each game: how long each picture took, whether the sound ran short, what went wrong. While a game runs, <code>log_&lt;system&gt;_live.txt</code> gets a copy every 30 seconds: after a freeze, it has what happened. The session before is kept as <code>_old</code>.',
        'Asking for help with a game? Send its log, and the sound files from Save sound if the sound is the problem.',
    ],
    one_title='ONE GAME ONLY',
    one=['A fix that suits one game can upset another. Open Settings in that game, set the top row to <b>This game</b>, then change things: they stay with that game.'],
    note='Every slow game has been looked into. The findings are in the log.',
)

SLOGAN = 'WE MAKE WHAT WE NEED.'
BACK_SMALL = 'BENCO Emulators &middot; emu for the GPH Caanoo<br>Built from libretro QuickNES, FCEUmm, Gambatte, gpSP, Snes9x 2002, PicoDrive, PCSX ReARMed, PrBoom and NXEngine: see <code>README.txt</code>. The floor is clear.'
