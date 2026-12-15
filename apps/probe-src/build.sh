#!/usr/bin/env bash
# Builds the Probe app's screens (raw 320x240 BGR frames) and its menu art.
#   apps/probe-src/build.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$HERE/../apps/probe"
S="$APP/screens"
mkdir -p "$S"
BG='#0b1408'; GREEN='#78b946'; PHOS='#cdeab0'; DIM='#4f7a33'
F16=/usr/share/fonts/misc/ter-u16b.otb
F20=/usr/share/fonts/misc/ter-u20b.otb
F14=/usr/share/fonts/misc/ter-u14b.otb

screen() {   # screen NAME FOOTER
    magick -size 320x240 xc:"$BG" \
        -fill "$GREEN" -draw "rectangle 0,0 319,27" \
        -font $F20 -pointsize 20 -fill "$BG" -annotate +10+20 'BUTTON PROBE' \
        -font $F16 -pointsize 16 -fill "$PHOS" \
        -annotate +12+50  'Press each button ONCE, slowly,' \
        -annotate +12+68  'in this order:' \
        -fill "$GREEN" \
        -annotate +20+94  ' 1 A      2 B      3 X      4 Y' \
        -annotate +20+114 ' 5 L      6 R' \
        -annotate +20+134 ' 7 HELP I         8 HELP II' \
        -annotate +20+154 ' 9 stick: up, down, left, right' \
        -annotate +20+174 '10 HOME' \
        -fill "$DIM" -draw "line 10,192 309,192" \
        -font $F16 -fill "$PHOS" -annotate +12+216 "$2" \
        -depth 8 "BGR:$S/$1.bgr"
}
screen rec30 'Recording... 30 s left'
screen rec20 'Recording... 20 s left'
screen rec10 'Recording... 10 s left'
magick -size 320x240 xc:"$BG" \
    -fill "$GREEN" -draw "rectangle 0,0 319,27" \
    -font $F20 -pointsize 20 -fill "$BG" -annotate +10+20 'BUTTON PROBE' \
    -font $F16 -pointsize 16 -fill "$PHOS" \
    -annotate +12+60 'Done. Thank you!' \
    -fill "$GREEN" -annotate +12+90 'Results are on the SD card in' \
    -annotate +12+110 'apps/probe/out/' \
    -fill "$PHOS" -annotate +12+150 'Back to the menu...' \
    -depth 8 "BGR:$S/done.bgr"
# menu art: 22x25 icon, 305x57 banner (the menu hides the banner's left ~50 px)
magick -size 22x25 xc:"$BG" -fill "$GREEN" -draw "rectangle 3,6 18,18" -fill "$BG" \
    -draw "rectangle 6,9 15,15" -fill "$GREEN" -draw "rectangle 9,11 12,13" PNG32:"$APP/probe.png"
magick -size 305x57 xc:"$BG" -fill "$GREEN" -draw "rectangle 50,0 304,3" \
    -font $F20 -pointsize 20 -fill "$GREEN" -annotate +62+30 'BUTTON PROBE' \
    -font $F14 -pointsize 14 -fill "$PHOS" -annotate +62+48 'finds the button codes' \
    -depth 8 PNG24:"$APP/title_probe.png"
for f in "$S"/*.bgr; do [ "$(stat -c %s "$f")" = 230400 ] || { echo "bad size $f"; exit 1; }; done
echo "built screens in $S"
