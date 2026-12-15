#!/usr/bin/env bash
# Menu art for the SNES emulator: the 22x25 icon and the 305x57 banner (the menu
# hides the banner's left ~50 px; the banner is what the list shows for the
# selected entry), in the BENCO theme's greens, with the user's picture
# (tools/art/snes_icon_source.webp, 2026-12-12, transparent background): the
# whole couch scene on the banner, the figure's head and shoulders on the icon
# (the scene is too wide to read at 22 px).
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$HERE/../retired/snes-v1"
F=/usr/share/fonts/misc
PHOS='#cdeab0'; MID='#78b946'; DEEP='#3f5c28'
mkdir -p "$APP"
SRC="$HERE/tools/art/snes_icon_source.webp"
T=$(mktemp -d "${TMPDIR:-/tmp}/snes-art.XXXXXX")
trap 'chmod -R u+w -- "$T"; rm -r -- "$T"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
magick "$SRC" -crop 380x432+1128+150 +repage -resize 22x25 "$T/icon.png"
magick -size 22x25 xc:none "$T/icon.png" -gravity center -composite -depth 8 PNG32:"$APP/snes.png"
magick "$SRC" -crop 1220x1000+360+150 +repage -resize x53 "$T/banner.png"
magick -size 305x57 gradient:'#0c1408'-'#060a05' \
    -font "$F/ter-u32b.otb" -pointsize 32 -fill "$MID" -annotate +60+33 'SNES' \
    -font "$F/ter-u12n.otb" -pointsize 12 -fill "$PHOS" -annotate +61+50 'Snes9x 2002, ARM-tuned.' \
    "$T/banner.png" -gravity northeast -geometry +2+2 -composite \
    -gravity northwest -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
    -alpha off -depth 8 -strip PNG24:"$APP/title_snes.png"
echo "wrote $APP/snes.png and title_snes.png"
