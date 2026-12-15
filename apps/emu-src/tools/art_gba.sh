#!/usr/bin/env bash
# Menu art for the GBA emulator: the 22x25 icon and the 305x57 banner (the
# menu hides the banner's left ~50 px; the banner is what the list shows for
# the selected entry), in the BENCO theme's greens, with the user's picture
# (tools/art/gpsp_icon_source.webp) on both.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$HERE/../retired/gpsp-v1"
F=/usr/share/fonts/misc
PHOS='#cdeab0'; MID='#78b946'; DEEP='#3f5c28'
mkdir -p "$APP"
SRC="$HERE/tools/art/gpsp_icon_source.webp"   # the user's picture (2026-12-12), transparent background
T=$(mktemp -d "${TMPDIR:-/tmp}/gpsp-art.XXXXXX")
trap 'chmod -R u+w -- "$T"; rm -r -- "$T"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
tile() {   # size, out: the picture cropped square round the figure
    magick "$SRC" -crop 1300x1300+410+330 +repage -resize "$1x$1" "$2"
}
tile 22 "$T/icon.png"
magick -size 22x25 xc:none "$T/icon.png" -geometry +0+2 -composite -depth 8 PNG32:"$APP/gpsp.png"
tile 51 "$T/banner.png"
magick -size 305x57 gradient:'#0c1408'-'#060a05' \
    -font "$F/ter-u32b.otb" -pointsize 32 -fill "$MID" -annotate +60+33 'GBA' \
    -font "$F/ter-u12n.otb" -pointsize 12 -fill "$PHOS" -annotate +61+50 'gpSP, with its recompiler.' \
    "$T/banner.png" -geometry +246+2 -composite \
    -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
    -alpha off -depth 8 -strip PNG24:"$APP/title_gpsp.png"
echo "wrote $APP/gpsp.png and title_gpsp.png"
