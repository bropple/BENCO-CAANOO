# BENCO Themes

A theme app for the Caanoo menu. On the device it lists the themes it finds,
applies one, turns themes off, and can apply the chosen theme at every boot.
Nothing is written to the Caanoo's internal flash: themes live in RAM, and
"apply at boot" is an `autorun.ini` on the SD card's root. Without the SD
card, the Caanoo starts stock.

## On the SD card

Copy `apps/apps/bencothemes/` and `apps/apps/bencothemes.ini` into the SD
card's `apps` folder. In the app:

| Button | Does |
|---|---|
| stick left/right, L/R | browse |
| A | use this theme now (on the Stock card: themes off) |
| Y | apply at boot on/off |
| X | on the Stock card: export the stock files to `kit/stock/` |
| B, HOME | back to the menu |

If the menu ever fails to come up after a boot with a theme, the next boot
skips the theme and turns "apply at boot" off. To start stock no matter what,
take the SD card out and reboot.

## What a theme costs

A theme that's on keeps its files in RAM, in games too, until it is turned
off or the Caanoo restarts. Each card shows how much. BENCO uses 4.8 MB: 2.6 MB
of that is its font, and the rest is the main-menu, list and music-player
images. For scale, the
Caanoo has 128 MB, but Linux is only given 86 MB of it (`mem=86M`); the rest
is set aside for the graphics hardware. A game gets about 80 MB of the 86 MB.
A custom font is the most expensive thing a theme can change. Images cost
little, but changing even one image in a folder like `imgmain` copies the
whole folder (about 1 MB).

## Making a theme on the SD card (no build tools)

This is the way for anyone with just the SD card: `GUIDE.pdf` in the app
folder walks through it, for someone with an image editor and nothing else.
In short: X on the Stock card exports the stock files to
`bencothemes/kit/stock/`; copy the ones to change into
`bencothemes/themes/<name>/files/` at the same paths, edit them, add a
`theme.ini`, and optionally a `card.bmp` (320x240, 24-bit, drawn from
`kit/card_template.bmp`; the app converts and caches it as `.card.bgr`).
`kit/check_theme.py THEME_DIR kit/stock` checks a theme on any computer with
Python 3.

## Making a theme here (with build.sh)

Make a folder in `themes-src/themes/` (lowercase letters, digits, `_` `-`):

```
themes-src/themes/mytheme/
  theme.ini        [theme] name=, author=, description=
  preview.png      optional; otherwise the theme's wallpaper is used
  files/           only the files you change, at their real paths:
    usr/gp2x/imgmain/main_bg.png
    usr/gp2x/HYUni_GPH_B.ttf            (the menu's font)
    mnt/ubifs/usr/gp2x/main_bg.png      (the wallpaper, 320x240)
    mnt/ubifs/usr/gp2x/list.png         (the list background, 320x187)
```

Start from the stock images: they are in `apps/device backup/dump/rootfs.tar`
under `usr/gp2x/img*/`. Keep each image's file name and size. Some
are animated PNGs (`imgmain/menu_*_loop.png`, `imgmusic/visual_1..5.png`,
`imgwireless/searching.png`): a replacement must be animated too, or the menu
shows a black screen (`skins/benco/apng_recolor.py` recolors one frame by
frame).

Then run `themes-src/build.sh`. It checks every theme against the stock
firmware (`check_theme.py`: paths, names, image sizes, animations; it takes the two
backup tars or an exported `kit/stock` folder), makes its
card (its screen in the app), and packages it into the app. A theme with
errors isn't packaged. On the device, the app checks again and skips any file
that isn't safe, keeping the stock one in its place.

## Files

| File | What it is |
|---|---|
| `apps/apps/bencothemes/themes.gpe` | the app (BusyBox ash) |
| `apps/apps/bencothemes/boot.gpe` | the boot hook the menu runs via `autorun.ini` |
| `apps/apps/bencothemes/lib/engine.sh` | apply/revert, shared by both |
| `themes-src/build.sh` | builds screens, cards and the package |
| `themes-src/check_theme.py` | theme checker |
| `apps/apps/bencothemes/GUIDE.pdf` | the theme-making guide, for the SD card |
| `apps/apps/bencothemes/kit/` | README, `card_template.bmp`, `check_theme.py` (made by `build.sh`) |
| `themes-src/guide/` | the guide's source: `words.py` (all text), `build.py` (layout, on BENCmag's `floor/house.py`), `figures.sh` (pictures from the backup and the app) |
| `themes-src/kit-README.txt` | the kit's README |
| `themes-src/test.sh` | tests against a fake Caanoo root (`passed 49, failed 0`) |
| `skins/benco/build_theme.sh` | builds the BENCO theme's `files/` |

To rebuild the guide after changing the app or its words:
`bash themes-src/guide/figures.sh && python3 themes-src/guide/build.py`, then
`python3 ../BENCmag/tools/check.py themes-src/guide/guide.html apps/bencothemes/GUIDE.pdf`
(from `apps/`). It needs BENCmag and BENCsite checked out beside this repo.
