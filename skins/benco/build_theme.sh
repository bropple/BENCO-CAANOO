#!/usr/bin/env bash
# Builds the BENCO theme for the BENCO Themes app:
#   apps/themes-src/themes/benco/files/   (mirrors the real paths on the Caanoo)
# Then apps/themes-src/build.sh checks it and packages it into the app.
#
# The theme recolours the Caanoo menu's own chrome (list headers, the round
# side tab, selection bars, buttons...), restyles the main menu, and swaps the
# menu's font (/usr/gp2x/HYUni_GPH_B.ttf, which draws all of the menu's own
# text) for Terminess Nerd Font Bold. Terminess has no Korean/Chinese glyphs,
# unlike the stock font.
#
# Sources are the menu's own images, recoloured by recolor.sh in dark mode.
# They are GPH's, so they are not in this repository: they come from your own
# Caanoo. Either
#   STOCK_FROM=/path/to/kit/stock bash build_theme.sh
# with the folder BENCO Themes exports (X on the Stock card writes it to
# bencothemes/kit/stock/ on the SD card), or a device backup's rootfs.tar
# (STOCK_FROM=/path/to/rootfs.tar; the default is our own backup's path).
#
# Needs ImageMagick 7 (magick), Python 3, unzip, the Terminus bitmap fonts
# (ter-u12n.otb, ter-u20b.otb) and Terminess Nerd Font Bold.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/../.."
B="$HERE/build"
STOCK="$B/stock"
THEME="$ROOT/apps/themes-src/themes/benco"
ROOTFS="${STOCK_FROM:-$ROOT/apps/device backup/dump/rootfs.tar}"
[ -e "$ROOTFS" ] || { echo "no stock files at $ROOTFS: set STOCK_FROM (see the top of this script)"; exit 1; }
DIRS=(imgcommon imgtitle imgmain imgmusic)   # shared chrome, list titles, main menu, music player
TH="$THEME/files/usr/gp2x"       # files/ mirrors the real paths on the Caanoo
UB="$THEME/files/mnt/ubifs/usr/gp2x"
mkdir -p "$B" "$STOCK" "$TH" "$UB"

# Kit (the wallpaper's art; also used for the app's icon/title art)
unzip -o -q "$ROOT/benco-theme-kit.zip" -d "$B"
KIT="$B/benco-theme-kit"

# Dark BENCO ramp for recolor.sh: inverted lightness 0..1 -> these colours.
magick \( -size 1x52 gradient:'#060a05'-'#182010' \) \( -size 1x64 gradient:'#182010'-'#3f5c28' \) \
       \( -size 1x64 gradient:'#3f5c28'-'#8aa878' \) \( -size 1x76 gradient:'#8aa878'-'#cdeab0' \) \
       -append +repage "$B/ramp_dark.png"
export BENCO_MODE=dark BENCO_RAMP="$B/ramp_dark.png"

# 1. Stock images out of the export or backup, then the BENCO recolour of each.
for d in "${DIRS[@]}"; do
    if [ -d "$ROOTFS" ]; then
        mkdir -p "$STOCK/usr/gp2x/$d" && cp "$ROOTFS/usr/gp2x/$d"/* "$STOCK/usr/gp2x/$d/"
    else
        tar -xf "$ROOTFS" -C "$STOCK" "usr/gp2x/$d"
    fi
    mkdir -p "$TH/$d"
    n=0
    for f in "$STOCK/usr/gp2x/$d"/*.png; do
        if python3 -I -c 'import sys; sys.exit(b"acTL" not in open(sys.argv[1],"rb").read())' "$f"; then
            # animated: recolour every frame, keep the animation (the menu
            # shows a black screen if these lose their frames)
            python3 -I "$HERE/apng_recolor.py" "$f" "$TH/$d/$(basename "$f")" "$HERE/recolor.sh" "$B/apng"
        else
            bash "$HERE/recolor.sh" "$f" "$TH/$d/$(basename "$f")"
        fi
        n=$((n + 1))
    done
    # Every stock file must have a themed twin, or the menu could miss one.
    for f in "$STOCK/usr/gp2x/$d"/*; do
        [ -e "$TH/$d/$(basename "$f")" ] || { echo "MISSING $d/$(basename "$f")"; exit 1; }
    done
    echo "$d: $n images recoloured"
done

# Wallpaper (build.sh, also used for Skin Maker), then the hand-styled pieces
# on top of the recolour (same sizes as stock).
bash "$HERE/build.sh" >/dev/null
bash "$HERE/styled.sh" "$TH" "$KIT" "$B" "$ROOT/apps/apps/skinmaker/image/benco_wall.png"

# Final check: every themed image has its stock twin's size and alpha-or-not.
bad=0
for d in "${DIRS[@]}"; do
    for f in "$STOCK/usr/gp2x/$d"/*.png; do
        t="$TH/$d/$(basename "$f")"
        a=$(magick identify -format '%wx%h' "$f"); b=$(magick identify -format '%wx%h' "$t")
        [ "$a" = "$b" ] || { echo "SIZE MISMATCH $d/$(basename "$f"): $a vs $b"; bad=1; }
        python3 -I "$HERE/apng_recolor.py" --check "$f" "$t" || bad=1
    done
done
[ $bad = 0 ] || exit 1
echo "all themed images match stock sizes (and animations keep their frames)"

# Font: served under the stock font's name, so the menu picks it up as is.
FONT=/usr/share/fonts/TTF/TerminessNerdFont-Bold.ttf
cp "$FONT" "$TH/HYUni_GPH_B.ttf"
cp /usr/share/licenses/ttf-terminus-nerd/LICENSE.txt "$THEME/FONT-LICENSE.txt"
echo "font: $(basename "$FONT") as HYUni_GPH_B.ttf"

# The Skin Maker skin files on the user-data partition: covered too while the
# theme is on (in RAM only; the files themselves are not touched), so the
# theme doesn't depend on which skin is picked. Wallpaper from build.sh.
cp "$ROOT/apps/apps/skinmaker/image/benco_wall.png" "$UB/main_bg.png"
cp "$B/styled/list_lcd.png" "$UB/list.png"

echo "built $THEME/files (next: apps/themes-src/build.sh)"
