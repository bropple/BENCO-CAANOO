BENCO THEMES - THEME KIT
========================

The full guide is GUIDE.pdf, one folder up. This is the short version.

WHAT IS HERE
  stock/             The menu's own images, sounds and skin files. Not here
                     until you make it: open BENCO Themes on the Caanoo, go
                     to the Stock card and press X.
  card_template.bmp  A 320x240 picture to draw your theme's card on (its
                     screen in the app). Save it as card.bmp in your theme.
  check_theme.py     Checks a theme on a computer before you try it. Needs
                     Python 3 (python.org), nothing else.

MAKING A THEME
  1. Make a folder:  bencothemes/themes/mytheme/
     (lowercase letters, digits, - and _ only)
  2. In it, a text file called theme.ini:
        [theme]
        name=My Theme
        author=Your name
        description=One or two lines about it.
  3. In it, a folder called files/. Copy into it ONLY the stock files you
     want to change, keeping their folders, e.g.
        stock/usr/gp2x/imgmain/main_bg.png
     goes to
        themes/mytheme/files/usr/gp2x/imgmain/main_bg.png
  4. Edit those copies. Keep each file's NAME, its SIZE in pixels, and its
     kind (a PNG stays a PNG, with or without transparency as it was).
  5. Optional: draw card.bmp (from card_template.bmp) and put it in
     themes/mytheme/.
  6. Open BENCO Themes, find your card, press A.

THE ANIMATED ONES
  These are animated PNGs. Leave them out unless you know how to make
  animated PNGs; the app keeps the stock ones if a still one is put in:
     usr/gp2x/imgmain/menu_*_loop.png
     usr/gp2x/imgmusic/visual_1.png ... visual_5.png
     usr/gp2x/imgwireless/searching.png

CHECKING ON A COMPUTER
  From this kit folder:
     python3 check_theme.py ../themes/mytheme stock
  (on Windows: py check_theme.py ..\themes\mytheme stock)
  ERROR lines are files the app would skip. "RAM_KB" is how much memory
  the theme keeps in use while it is on.

IF ANYTHING GOES WRONG
  Take the SD card out and turn the Caanoo on: it starts stock, always.
