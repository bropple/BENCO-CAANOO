#!/usr/bin/env bash
# BENCO skin for the Caanoo menu, applied with the Skin Maker app.
#
# The menu skin is two images that Skin Maker copies to /mnt/ubifs/usr/gp2x/:
#   *_wall.png  320x240  main-menu wallpaper  -> main_bg.png
#   *_menu.png  320x187  list background      -> list.png (RGBA)
# Output goes to apps/apps/skinmaker/image/, which merges into the existing
# Skin Maker folder on the card (sd:/apps/skinmaker/image/).
#
# Also builds grid_wall/grid_menu: labelled coordinate grids. Apply them, take a
# photo of the main menu and of a list, and the menu's layout can be read off.
#
# Uses benco-theme-kit.zip from the project root. BENCO rules followed: the
# wordmark is only ever the kit's own PNG in Canonical Green, never redrawn,
# recoloured or stretched; backgrounds are near-black green, never pure black.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/../.."
B="$HERE/build"
OUT="$ROOT/apps/apps/skinmaker/image"
mkdir -p "$B" "$OUT"

unzip -o -q "$ROOT/benco-theme-kit.zip" -d "$B"
KIT="$B/benco-theme-kit"

TERM12=/usr/share/fonts/misc/ter-u12n.otb
# BENCO tokens (colors/colors.txt)
BG='#0c1408'; BG_ALT='#060a05'; PANEL='#182010'; PANEL_ALT='#2a3620'
BORDER='#2a3a1e'; GREEN='#78b946'; GREEN_DEEP='#3f5c28'
PHOSPHOR='#cdeab0'; DIM='#6f8a5c'

# ------------------------------------------------------------ calibration grid
grid() {  # $1 w, $2 h, $3 base colour, $4 major-line colour, $5 out
    local w=$1 h=$2 base=$3 major=$4 out=$5 draw=() x y
    for ((x=0; x<w; x+=10)); do
        if ((x % 40 == 0)); then draw+=(-stroke "$major" -draw "line $x,0 $x,$h")
        else draw+=(-stroke '#ffffff30' -draw "line $x,0 $x,$h"); fi
    done
    for ((y=0; y<h; y+=10)); do
        if ((y % 40 == 0)); then draw+=(-stroke "$major" -draw "line 0,$y $w,$y")
        else draw+=(-stroke '#ffffff30' -draw "line 0,$y $w,$y"); fi
    done
    local labels=(-stroke none -font "$TERM12" -pointsize 12 -fill '#ffff00')
    for ((x=40; x<w; x+=40)); do labels+=(-annotate +$((x+2))+11 "$x"); done
    for ((y=40; y<h; y+=40)); do labels+=(-annotate +2+$((y+11)) "$y"); done
    magick -size "${w}x${h}" xc:"$base" "${draw[@]}" "${labels[@]}" "$out"
}
grid 320 240 '#3a3a46' '#00e0ff' "$B/grid_wall.png"
magick "$B/grid_wall.png" -alpha off -strip PNG24:"$OUT/grid_wall.png"
grid 320 187 '#5a2a50' '#ff40ff' "$B/grid_menu.png"
magick "$B/grid_menu.png" -depth 8 PNG32:"$OUT/grid_menu.png"

# ------------------------------------------------------------ shared textures
# Phosphor scanlines: every other row a touch darker.
magick -size 320x2 xc:none -fill '#00000038' -draw 'line 0,1 319,1' "$B/scan2.png"
magick -size 320x240 tile:"$B/scan2.png" "$B/scan_240.png"
magick -size 320x187 tile:"$B/scan2.png" "$B/scan_187.png"
magick -size 320x2 xc:none -fill '#00000022' -draw 'line 0,1 319,1' "$B/scan2_light.png"
magick -size 320x187 tile:"$B/scan2_light.png" "$B/scan_187_light.png"

# --------------------------------------------------------------- benco_wall
# Near-black green, faint 8 px terminal grid, a panel circle on the left for
# the menu's big icon (like the stock skin's circle). Placed in the gaps the
# grid photo showed in the main menu's layout (screen coordinates):
#   big icon x 25-117, y 78-145      labels x 160-245, y 15-220
#   arrow button x 280-307, y 100-128   gear x 0-33, y 198-229
#   status bar (signal, SD, clock, battery) from x 150, y 5-20
# so: Ben's head top-left inside the circle (above the icon), R. Triy on the
# BENCscooter top-right (under the status bar, above the arrow button), the
# BENCvan inside the circle under the icon (mirrored, driving into the
# circle), and the wordmark bottom-right (right of the menu's down arrow).
CIRCLE_CX=-30; CIRCLE_CY=120; CIRCLE_R=172
LOGO_X=176; LOGO_Y=208
TRIY_H=66; TRIY_X=250; TRIY_Y=26
VAN_W=72; VAN_X=36; VAN_Y=170
BEN_H=60; BEN_X=44; BEN_Y=10
magick "$KIT/renders/200/r-triy-scooter.png" -resize x$TRIY_H "$B/triy.png"
magick "$KIT/renders/200/bencvan.png" -flop -resize ${VAN_W}x "$B/van.png"
# Ben's head: the top of his full render (the head ends ~560 px down)
magick "$KIT/renders/ben.png" -crop 427x560+0+0 +repage -trim +repage -resize x$BEN_H "$B/ben_head.png"
gridlines=()
for ((x=4; x<320; x+=8)); do gridlines+=(-draw "line $x,0 $x,239"); done
for ((y=4; y<240; y+=8)); do gridlines+=(-draw "line 0,$y 319,$y"); done
magick -size 320x240 gradient:"$BG"-"$BG_ALT" \
    -stroke '#121c0c' "${gridlines[@]}" -stroke none \
    -fill "$PANEL" -stroke "$GREEN_DEEP" -strokewidth 3 \
    -draw "circle $CIRCLE_CX,$CIRCLE_CY $((CIRCLE_CX+CIRCLE_R)),$CIRCLE_CY" \
    -fill none -stroke "$GREEN" -strokewidth 1 \
    -draw "circle $CIRCLE_CX,$CIRCLE_CY $((CIRCLE_CX+CIRCLE_R-5)),$CIRCLE_CY" \
    -stroke none \
    "$B/triy.png" -geometry +$TRIY_X+$TRIY_Y -composite \
    "$B/van.png" -geometry +$VAN_X+$VAN_Y -composite \
    "$B/ben_head.png" -geometry +$BEN_X+$BEN_Y -composite \
    "$KIT/logo/benco-logo-green-1x.png" -geometry +$LOGO_X+$LOGO_Y -composite \
    "$B/scan_240.png" -composite \
    -alpha off -strip PNG24:"$OUT/benco_wall.png"

# --------------------------------------------------------------- benco_menu
# Dark list: BENCO panel with a deep-green frame and scanlines. List text is
# black with a white outline (fixed by the menu), which reads on mid-dark.
magick -size 320x187 xc:none \
    -fill "$PANEL_ALT" -stroke "$GREEN_DEEP" -strokewidth 2 \
    -draw 'roundrectangle 1,1 318,185 6,6' -stroke none \
    "$B/scan_187.png" -compose over -composite \
    -depth 8 PNG32:"$OUT/benco_menu.png"

# ------------------------------------------------------------ benco_menu_lcd
# Light list: phosphor-green "LCD" panel; black list text reads best on this.
magick -size 320x187 xc:none \
    -fill "$PHOSPHOR" -stroke "$GREEN_DEEP" -strokewidth 2 \
    -draw 'roundrectangle 1,1 318,185 6,6' -stroke none \
    "$B/scan_187_light.png" -compose over -composite \
    -depth 8 PNG32:"$OUT/benco_menu_lcd.png"

echo "built into $OUT:"
ls -1 "$OUT"
