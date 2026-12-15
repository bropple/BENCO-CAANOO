#!/usr/bin/env bash
# BENCterm's menu pictures, from the user's renders (tools/art/, transparent
# backgrounds, 2026-12-12): the 22x25 icon, the all-in-one computer; the
# 305x57 banner (the menu hides its left ~50 px), in the BENCO theme's greens
# as BENCO MIDI's: the logo with TERMINAL beneath, and the two at their desks
# on the right.
#   tools/art.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$HERE/../apps/bencterm"
ART="$HERE/tools/art"
F=/usr/share/fonts/misc
PHOS='#cdeab0'; DEEP='#3f5c28'
LOGO="$HERE/../../skins/benco/build/benco-theme-kit/logo/benco-logo-green-1x.png"
[ -f "$LOGO" ] || { echo "no $LOGO: run skins/benco/build_theme.sh once"; exit 1; }
mkdir -p "$APP"
T=$(mktemp -d "${TMPDIR:-/tmp}/bencterm-art.XXXXXX")
trap 'chmod -R u+w -- "$T"; rm -r -- "$T"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
magick "$ART/computer.webp" -trim +repage -resize 22x25 -background none -gravity center -extent 22x25 \
    -depth 8 PNG32:"$APP/bencterm.png"
# each with a 1 px outline in the theme's mid green: the desks and clothes are
# near-black, as the banner's background
outline() {   # render, out
    magick "$1" -trim +repage -resize x51 -bordercolor none -border 1 "$T/o.png"
    magick \( "$T/o.png" -alpha extract -morphology dilate disk:1 -background '#55703f' -alpha shape \) \
        "$T/o.png" -composite "$2"
}
outline "$ART/desk-glasses.webp" "$T/a.png"
outline "$ART/desk-bencarch.webp" "$T/b.png"
WA=$(magick identify -format %w "$T/a.png"); WB=$(magick identify -format %w "$T/b.png")
magick -size 305x57 gradient:'#0c1408'-'#060a05' \
    "$LOGO" -geometry +60+7 -composite \
    -font "$F/ter-u12n.otb" -pointsize 12 -fill "$PHOS" -annotate +61+50 'TERMINAL' \
    "$T/a.png" -geometry +$((302 - WB - 4 - WA))+2 -composite \
    "$T/b.png" -geometry +$((302 - WB))+2 -composite \
    -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
    -alpha off -depth 8 -strip PNG24:"$APP/title_bencterm.png"
echo "made $APP/bencterm.png and title_bencterm.png"
