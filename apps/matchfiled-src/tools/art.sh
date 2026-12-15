#!/usr/bin/env bash
# Launcher art for MATCH FILED: the 22x25 icon and the 305x57 banner (the
# menu hides the banner's left ~50 px). The banner's pieces are cut from a
# screenshot of the game itself (test.sh makes them).
#   tools/art.sh SCREENSHOT.png
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
APP="$HERE/../game/matchfiled"
SHOT=$1
KIT="$HERE/../../skins/benco/build/benco-theme-kit"
T12=/usr/share/fonts/misc/ter-u12n.otb
PHOS='#cdeab0'; DEEP='#3f5c28'
# icon: R. Triy over O. Val and H. Hex, in the game's colors, each with the visor
magick -size 22x25 xc:none -strokewidth 1 \
    -fill '#78b946' -stroke '#3f5c28' -draw 'polygon 11,1 20,14 2,14' \
    -stroke none -fill '#9a9d94' -draw 'rectangle 6,8 15,10' -fill '#d84a3a' -draw 'rectangle 8,9 13,9' \
    -fill '#c1443a' -stroke '#7a281f' -draw 'ellipse 6,19.5 5,4 0,360' \
    -fill '#d97a2b' -stroke '#8a4d18' -draw 'rectangle 12,15 20,23' \
    -stroke none -fill '#9a9d94' -draw 'rectangle 2,19 9,20' -draw 'rectangle 13,19 19,20' \
    -fill '#d84a3a' -draw 'rectangle 4,19 7,19' -draw 'rectangle 15,19 17,19' \
    -depth 8 PNG32:"$APP/matchfiled.png"
magick -size 305x57 gradient:'#0c1408'-'#060a05' \
    "$KIT/logo/benco-logo-green-1x.png" -geometry +60+7 -composite \
    -font "$T12" -pointsize 12 -fill "$PHOS" -annotate +61+50 'match filed. sort 3 or more.' \
    \( "$SHOT" -crop 62x50+4+2 +repage \) -geometry +240+3 -composite \
    -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
    -alpha off -depth 8 -strip PNG24:"$APP/title_matchfiled.png"
echo "wrote $APP/matchfiled.png and title_matchfiled.png"
