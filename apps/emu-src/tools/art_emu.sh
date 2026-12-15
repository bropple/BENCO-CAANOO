#!/usr/bin/env bash
# Menu art for BENCO Emulators: the 22x25 icon and the 305x57 banner (the menu
# hides the banner's left ~50 px; the banner is what the list shows for the
# selected entry), in the BENCO theme's greens: the BENCO logo with EMULATORS
# beneath (as BENCO Themes' banner), and Harold (the user's
# picture, tools/art/gpsp_icon_source.webp, first made for gpSP) on both.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$HERE/../game/emu"
F=/usr/share/fonts/misc
PHOS='#cdeab0'; DEEP='#3f5c28'
mkdir -p "$APP"
SRC="$HERE/tools/art/gpsp_icon_source.webp"
T=$(mktemp -d "${TMPDIR:-/tmp}/emu-art.XXXXXX")
trap 'chmod -R u+w -- "$T"; rm -r -- "$T"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
tile() {   # size, out: the picture cropped square round the figure
    magick "$SRC" -crop 1300x1300+410+330 +repage -resize "$1x$1" "$2"
}
tile 22 "$T/icon.png"
magick -size 22x25 xc:none "$T/icon.png" -geometry +0+2 -composite -depth 8 PNG32:"$APP/emu.png"
tile 51 "$T/banner.png"
# the BENCO logo (from the theme kit: skins/benco/build_theme.sh), EMULATORS
# beneath, as BENCO Themes' banner has it
LOGO="$HERE/../../skins/benco/build/benco-theme-kit/logo/benco-logo-green-1x.png"
[ -f "$LOGO" ] || { echo "no $LOGO: run skins/benco/build_theme.sh once"; exit 1; }
magick -size 305x57 gradient:'#0c1408'-'#060a05' \
    "$LOGO" -geometry +60+7 -composite \
    -font "$F/ter-u12n.otb" -pointsize 12 -fill "$PHOS" -annotate +61+50 'EMULATORS' \
    "$T/banner.png" -geometry +246+2 -composite \
    -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
    -alpha off -depth 8 -strip PNG24:"$APP/title_emu.png"
echo "wrote $APP/emu.png and title_emu.png"
