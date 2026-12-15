# Every word in the theme guide, and nothing else. build.py is layout only.
# Strings may carry inline HTML (<i>, <b>, <code>); words that go through e()
# in build.py (titles, cover lines, the letter) are plain text.
#
# Facts here come from the app itself (apps/apps/bencothemes: themes.gpe,
# boot.gpe, lib/engine.sh) and the stock firmware in the device backup. Check
# against those when either changes.

TITLE = 'THEMES'
LINE_L = 'A GUIDE TO MAKING YOUR OWN'
LINE_R = 'FOR THE GPH CAANOO'
SUB = 'For BENCO Themes. No programming required. An image editor is required.'
RUNHEAD = 'BENCO THEMES &middot; MAKE YOUR OWN'

COVER_LINES = [
    ('The stock files', 'Press X. The Caanoo hands them over.'),
    ('Three rules', 'Same name. Same size. Same kind.'),
    ('The card', '320 by 240, drawn by hand.'),
    ('If it goes wrong', 'Take the SD card out. It starts stock.'),
]

LETTER = [
    'This is the guide to making a theme for the Caanoo menu: its pictures, its font and its two sounds, swapped for your own.',
    'Nothing here changes the Caanoo itself. A theme lives on the SD card and is copied into memory while it is on. Turn the Caanoo off, take the card out, and it is exactly as GPH left it.',
    'You need the Caanoo, its SD card, a computer that can put files on that card, and an image editor. Nothing has to be programmed, installed on the Caanoo, or understood in advance.',
    'Each section is one step, in order. The last is for when a step goes wrong.',
]
LETTER_SIGN = 'R. Triy, Chief Actuarial Officer'

NEED_TITLE = 'WHAT YOU NEED'
NEED = [
    'The Caanoo, and its SD card with BENCO Themes on it.',
    'A computer that can read the SD card.',
    'An image editor (page 07 lists four free ones).',
    'Python 3, only if you want the checker (page 09).',
]
KEYS_TITLE = 'THE APP’S BUTTONS'
KEYS = [
    ['Stick, L, R', 'move between cards'],
    ['A', 'put this theme on (Stock: all themes off)'],
    ['Y', 'AT BOOT on or off'],
    ['X', 'on the Stock card: export the stock files'],
    ['B or HOME', 'back to the menu'],
]

CONTENTS = [
    ('What a theme is', 'A folder, a text file, three rules'),
    ('The stock files', 'Getting the pictures to start from'),
    ('The main menu', 'The big icons, the labels, the clock'),
    ('Lists and bars', 'Where file names are drawn, and on what'),
    ('Editing', 'Programs, transparency, the animated ones'),
    ('The card', 'Your theme’s page in the app'),
    ('Try it', 'Putting it on, and reading what happened'),
    ('If it goes wrong', 'Every way out, in order'),
]

# ---------------------------------------------------------------- 01
THEME = dict(
    kicker='01 · WHAT A THEME IS', title='A FOLDER',
    lede='A theme is a folder on the SD card, inside the app’s <code>themes</code> folder. It holds a text file that names it, and a copy of each menu file it changes, in the same place the Caanoo keeps the original.',
    tree='''<b>apps/bencothemes/</b>       the app, on the SD card
  themes.gpe               the app itself
  GUIDE.pdf                this guide
  kit/                     the theme kit
  <b>themes/</b>
    benco/                 comes with the app
    <b>mytheme/</b>               <i>yours</i>
      theme.ini            its name and yours
      card.bmp             optional
      <b>files/</b>
        usr/gp2x/imgmain/main_bg.png
        usr/gp2x/HYUni_GPH_B.ttf
        mnt/ubifs/usr/gp2x/main_bg.png''',
    ini='''[theme]
name=My Theme
author=Your name
description=One or two lines about it.''',
    ini_cap='<code>theme.ini</code>, a plain text file. Make it in any text editor (Notepad, TextEdit). The folder’s own name uses lowercase letters, digits, <code>-</code> and <code>_</code> only.',
    rules=[
        ('Same name', 'RULE 1', 'Each file keeps the exact name of the stock file it replaces, capitals included. <code>Main_BG.png</code> is not <code>main_bg.png</code>.'),
        ('Same size', 'RULE 2', 'A picture keeps its size in pixels. The menu draws it where the old one went, at the old size.'),
        ('Same kind', 'RULE 3', 'A PNG stays a PNG; a font stays a TrueType font; a sound stays a WAV. Transparent stays transparent.'),
    ],
    body=[
        '<b>Only what changes.</b> A theme holds only the files it changes. Everything it leaves out stays stock. A theme can be one wallpaper. That is a theme.',
        '<b>Where files go.</b> Under <code>files/</code>, each file sits at the path the Caanoo keeps it at: <code>usr/gp2x/...</code> for the menu’s own pictures, <code>mnt/ubifs/usr/gp2x/...</code> for the wallpaper and list background.',
        '<b>What can change.</b> Pictures (PNG, BMP, JPG, GIF), the font (TTF) and sounds (WAV), and only ones that already exist. The app ignores everything else. It cannot touch programs, settings or Wi-Fi.',
        '<b>Break a rule</b> and the app skips that one file and keeps the stock one. It does not stop. Section 07, Try it, says how to find out which.',
    ],
    note='A theme is a folder. It has been checked. It is a folder.',
)

# ---------------------------------------------------------------- 02
STOCK = dict(
    kicker='02 · THE STOCK FILES', title='PRESS X',
    lede='Start from the Caanoo’s own pictures. The app copies them onto the SD card, laid out the way a theme’s <code>files</code> folder is.',
    steps=[
        ('Open BENCO Themes', 'It is in the Apps list.'),
        ('Go to the Stock card', 'Push the stick left or right, or press L or R, until the card says Stock.'),
        ('Press X', 'Themes are turned off first, so these are the real stock files. About 11 MB; it takes a while.'),
        ('Press any button', 'The files are now in apps/bencothemes/kit/stock/ on the SD card.'),
    ],
    fig_stock=('figures/screens/stock.png', 'The Stock card. Its bottom line lists X.'),
    fig_done=('figures/screens/exported.png', 'After the export.'),
    table_head=['folder', 'what it draws'],
    table=[
        ['imgmain', 'the main menu: big icons, their labels, the clock, the list view'],
        ['imgcommon', 'shared parts: list background, selection bars, file icons, battery, scroll bar'],
        ['imgtitle', 'the title at the top of each list (Games, Music...)'],
        ['imgsetting, imgwireless, imgset_locale', 'the Settings, Wi-Fi, and language screens'],
        ['imgmusic, imgmovie, imgphoto, imgebook', 'the players and viewers (the music visualizers are animated)'],
        ['imgpopup, imgadvice, imgflash, imgtvout', 'pop-ups, help screens, the Flash player, TV out'],
        ['run.wav, key_move.wav', 'the two menu sounds, in usr/gp2x/'],
        ['mnt/ubifs/usr/gp2x', 'main_bg.png and list.png: the wallpaper and list background Skin Maker sets'],
    ],
    note='The stock files are copied, not moved. The originals stay where they are.',
)

# ---------------------------------------------------------------- 03
MAIN = dict(
    kicker='03 · THE MAIN MENU', title='THE BIG ICONS',
    lede='The main menu is the folder <code>imgmain</code>. It is the first thing anyone sees, so it is where most themes start.',
    items=[
        ('imgmain/main_bg.png', 'The main menu’s background.'),
        ('imgmain/menu_games_loop.png', 'The big icon while it is chosen. <b>Animated.</b> Leave it out (see 05, Editing).'),
        ('imgmain/menu_games_slide.png', 'The same icon while the menu slides past it. Still.'),
        ('imgmain/menu_games_fontL.png', 'Its label, large. Also <code>fontM</code> and <code>fontS</code>, for the labels beside it.'),
        ('imgmain/filelist.png', 'The background of the main menu’s list view.'),
        ('imgmain/option_nor.png', 'The options button. <code>_sel</code>, <code>_over</code> and <code>_dis</code> are the same button chosen, touched and grayed out.'),
    ],
    body=[
        '<b>Seven of everything.</b> Each icon and label comes in seven: <code>apps</code>, <code>camera</code> (Photos), <code>ebook</code>, <code>explorer</code>, <code>games</code>, <code>music</code> and <code>video</code> (Movies).',
        '<b>The labels are pictures.</b> Each word under an icon is an image in three sizes: <code>fontL</code> 98&times;37, <code>fontM</code> 82&times;21, <code>fontS</code> 52&times;16. The files ending <code>_ko</code> and <code>_zh</code> are for the Korean and Chinese menus; leave them out unless the Caanoo is set to one of those.',
        '<b>Start words at the left.</b> The stock words start at the left of their picture, and the menu cuts off anything that hangs past the left edge as the icons slide. A word centered in its picture can lose its first letter. BENCO found this out.',
        '<b>The clock.</b> <code>time0.png</code> to <code>time9.png</code> are its digits, 7&times;11; <code>colon.png</code> and <code>time_bg.png</code> sit between and behind them. <code>imgcommon</code> has a second set for the lists.',
    ],
    note='The labels are pictures of words. The words were not consulted.',
)

# ---------------------------------------------------------------- 04
LISTS = dict(
    kicker='04 · LISTS AND BARS', title='UNDER THE WORDS',
    lede='Games, Music, Apps and the rest are lists. The pictures behind them are yours to change. The colors of the writing on top are not: the menu draws file names in its own colors, whatever is underneath.',
    items=[
        ('imgcommon/top_bar.png', 'The bar along the top: battery, clock, title.'),
        ('imgcommon/list.png', 'The list background: the rows.'),
        ('imgcommon/select_bar.png', 'The bar on the chosen row. Its file name is drawn in <b>white</b>.'),
        ('imgcommon/select_bar_apps.png', 'The chosen row in Apps, which is taller. Its icon sits on the left.'),
        ('imgcommon/select_bar_game.png', 'The same for Games.'),
        ('imgtitle/games.png', 'A list’s title. One per list: apps, ebook, explorer, games, movies, music, photos.'),
    ],
    colors_head=['where', 'the menu writes in', 'so keep this'],
    colors=[
        ['a list row', 'gray-blue', 'a light background, not a dark or blue one'],
        ['the chosen row', 'white', 'a dark selection bar'],
        ['the Apps list', 'black', 'a light background'],
    ],
    body=[
        '<b>The colors are fixed.</b> A theme can’t change the colors the menu writes file names in, so pick backgrounds they can be read on. A dark list background makes gray-blue names hard to read; BENCO learned this one on the device. The names are in the theme’s font.',
        '<b>Two places.</b> The wallpaper and list background exist twice: in <code>imgmain</code> and <code>imgcommon</code>, and as <code>main_bg.png</code> (320&times;240) and <code>list.png</code> (320&times;187) in <code>mnt/ubifs/usr/gp2x</code>, the ones Skin Maker sets. Change both, and the theme looks the same whichever skin is chosen.',
        '<b>The font</b> is <code>usr/gp2x/HYUni_GPH_B.ttf</code>. It draws the menu’s own words (titles, settings, buttons) and the file names in the lists. Any TrueType font works under that name. The stock one has Korean and Chinese letters; most fonts don’t.',
    ],
    note='The file names stay gray-blue. Their opinion has not been sought.',
)

# ---------------------------------------------------------------- 05
EDIT = dict(
    kicker='05 · EDITING', title='ANY EDITOR',
    lede='Any image editor that can open and save a PNG with transparency will do. These four are free.',
    editors=[
        ('GIMP', 'WINDOWS · MAC · LINUX', 'File, Export As, name it <code>.png</code>. In the PNG dialog, leave “Save background color” off.'),
        ('Krita', 'WINDOWS · MAC · LINUX', 'File, Export, PNG. Keep “Store alpha channel” on.'),
        ('Paint.NET', 'WINDOWS', 'File, Save As, PNG. Bit depth: Auto or 32-bit.'),
        ('Photopea', 'IN A WEB BROWSER', 'photopea.com. File, Export as, PNG.'),
    ],
    body=[
        '<b>Open the copy, not the original.</b> Copy the stock file into your theme’s <code>files</code> folder first, at the same path, then open that copy.',
        '<b>Don’t resize the canvas.</b> Paint inside it. If the editor asks to scale on export, say no. Rule 2.',
        '<b>Keep the see-through parts see-through.</b> Most menu pictures are transparent around their edges (icons, labels, bars). Erase to transparency, not to white or black, or a box will show around the picture on the Caanoo.',
        '<b>Small pictures are small.</b> The labels and icons are a few dozen pixels. Zoom in a long way and use a hard-edged pencil, not a soft brush.',
        '<b>Save as PNG,</b> even for a file that was something else in the editor. The name keeps its <code>.png</code>.',
        '<b>Sounds</b> are <code>run.wav</code> (opening something) and <code>key_move.wav</code> (moving the cursor). Any short WAV under the same name. Audacity is free and saves WAV.',
    ],
    fig_alpha=('figures/screens/alpha.png', 'The stock Games label on the stock wallpaper. Left: saved with its transparency. Right: the same picture flattened onto white.'),
    anim_title='THE ANIMATED ONES',
    anim=[
        'These files are animated PNGs. Most editors keep only their first frame, and a still picture in their place gives a black screen instead of the menu. Leave them out of your theme; the stock ones stay, and the app refuses a still one in their place anyway.',
    ],
    anim_files='imgmain/menu_*_loop.png (seven)<br>imgmusic/visual_1.png ... visual_5.png<br>imgwireless/searching.png',
    note='An animated picture saved as a still one is a still picture. The menu takes it badly.',
)

# ---------------------------------------------------------------- 06
CARD = dict(
    kicker='06 · THE CARD', title='YOUR PAGE',
    lede='The card is what the app shows for your theme before anyone presses A. It is optional; without one, the app shows a plain card that says so.',
    fig_tpl=('figures/screens/card_template.png', '<code>kit/card_template.bmp</code>. Draw over it, then save it into your theme folder as <code>card.bmp</code>.'),
    fig_benco=('figures/screens/benco.png', 'BENCO’s card in the app. The strip along the bottom is the app’s own.'),
    body=[
        '<b>The size.</b> 320&times;240 pixels, the Caanoo’s whole screen. The app draws its status strip over the bottom 44 rows, so only rows 0 to 195 are yours. The template shows the line.',
        '<b>The format.</b> A BMP, 24-bit, not compressed. It is the one picture the app can read on its own. In GIMP: Export As, <code>card.bmp</code>, then under Advanced Options pick “24 bits R8 G8 B8”. In Paint.NET: Save As, BMP, 24-bit.',
        '<b>What to put on it.</b> Anything. The built-in cards use a picture of the theme on the left, its name and author on the right. Write the name in big letters: the screen is small.',
        '<b>Change it any time.</b> The app notices a changed <code>card.bmp</code> and reads it again. It keeps its own copy as <code>.card.bgr</code>, a hidden file; leave that alone.',
    ],
    fig_none=('figures/screens/nocard.png', 'No card, or a card the app couldn’t read. The theme still works.'),
    note='The card is 320 by 240. It has always been 320 by 240.',
)

# ---------------------------------------------------------------- 07
TRY = dict(
    kicker='07 · TRY IT', title='PRESS A',
    lede='Put the SD card back in the Caanoo, open BENCO Themes, and find your card.',
    steps=[
        ('Find your card', 'Stick left or right, or L and R. Themes are in the order of their folder names.'),
        ('Press A', 'The app copies your files into memory and goes back to the menu, themed.'),
        ('Press Y, if you like', 'AT BOOT: ON puts the theme back every time the Caanoo starts. Y again turns it off.'),
        ('Changed something?', 'Open the app and press A on your card again. It reloads every file.'),
    ],
    fig=('figures/screens/partial.png', 'Some files were skipped. The rest are on.'),
    log_head=['log.txt says', 'it means', 'do this'],
    log=[
        ['no stock file to replace', 'the name or folder doesn’t match a stock file', 'check capitals and the path (rule 1)'],
        ['not an image, font or sound', 'a file type the app won’t use', 'save as PNG, TTF or WAV'],
        ['not a menu file', 'it isn’t under usr/gp2x or mnt/ubifs/usr/gp2x', 'move it under files/ at the right path'],
        ['stock is animated, this one isn’t', 'a still picture in an animated one’s place', 'take it out (see 05)'],
        ['empty', 'a file of zero bytes', 'save it again'],
        ['needs ... KB of RAM', 'not enough free memory', 'use fewer files, or a smaller font'],
    ],
    log_cap='<code>log.txt</code> is in the app’s folder on the SD card. It is rewritten every time the app runs.',
    pc_title='WITH A COMPUTER',
    pc=[
        'The kit has <code>check_theme.py</code>, which checks a theme before it goes near the Caanoo. It needs Python 3 (python.org) and nothing else. From the <code>kit</code> folder:',
        '<code>python3 check_theme.py ../themes/mytheme stock</code><br>On Windows: <code>py check_theme.py ..\\themes\\mytheme stock</code>',
        'It names every problem the app would skip, also catches pictures of the wrong size, and says how much memory the theme uses.',
    ],
    note='The app checks every file before it uses it. It has never once taken a file on trust.',
)

# ---------------------------------------------------------------- 08
WRONG = dict(
    kicker='08 · IF IT GOES WRONG', title='WAYS OUT',
    lede='Nothing a theme does is permanent. These are the ways back, from the gentlest.',
    rows=[
        ['Something looks wrong', 'Open the app, go to the Stock card, press A. The menu comes back stock.'],
        ['The screen goes black after A', 'Turn the Caanoo off and on. A theme only comes back at start-up if AT BOOT is ON.'],
        ['Black at start-up, with AT BOOT on', 'Turn it off and on again. The app notices the menu didn’t start, skips the theme and turns AT BOOT off. It says so next time it opens.'],
        ['Still not right', 'Turn the Caanoo off, take the SD card out, turn it on. Without the card, it always starts stock. Put the card back once the menu is up.'],
        ['AT BOOT: N/A', 'The SD card already has another program’s autorun.ini or autorun.gpu at its root. The app leaves other autoruns alone on purpose.'],
        ['The card says (no card)', 'No card.bmp, or not a 24-bit 320&times;240 BMP. log.txt says which.'],
    ],
    fig_safe=('figures/screens/safemode.png', 'What the app says after it has had to skip a theme at start-up.'),
    mem_title='WHAT A THEME COSTS',
    mem=[
        'A theme that is on keeps its files in memory, in games too, until it is turned off or the Caanoo restarts. Each card says how much; BENCO’s says 4.8 MB.',
        'The Caanoo has 128 MB. Linux gets 86 MB of it; the rest is set aside for the screen and other hardware. A game gets about 80 MB. A font is the expensive part: BENCO’s is 2.6 MB of its 4.8. Changing one picture in a folder copies the whole folder, about 1 MB for <code>imgmain</code>.',
    ],
    never_title='WHAT THE APP NEVER DOES',
    never=['It never writes to the Caanoo’s internal storage, and never touches settings, Wi-Fi or programs. A theme lives on the SD card and is laid over the menu in memory; a restart with AT BOOT off, or with the card out, clears it.'],
    remove_title='TO REMOVE EVERYTHING',
    remove=['Stock card, A. Then Y until AT BOOT says OFF. Then delete <code>apps/bencothemes</code> and <code>apps/bencothemes.ini</code> from the SD card.'],
    note='The Caanoo was never changed. It is filed as unchanged.',
)

SLOGAN = 'WE MAKE WHAT WE NEED.'
BACK_SMALL = 'BENCO Themes &middot; a theme app for the GPH Caanoo<br>Nothing in this guide writes to the Caanoo’s internal storage. The floor is clear.'
