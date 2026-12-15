#!/usr/bin/env bash
# Hand-styled BENCO versions of the menu pieces you see most, drawn in the
# style of the BENCO main-menu wallpaper (near-black green, 8 px terminal grid,
# scanlines, the panel circle with a deep-green + Canonical Green rim).
# Overwrites the recoloured versions in the app's theme folder. Every piece
# keeps the stock image's exact size, alpha-or-not, and the stock layout
# measured from the originals (see comments).
#
# Usage: styled.sh THEME_DIR KIT_DIR BUILD_DIR WALLPAPER
set -euo pipefail
T=$1 KIT=$2 B=$3 WALL=$4
C="$T/imgcommon" TT="$T/imgtitle"
mkdir -p "$B/styled"
S="$B/styled"

BG='#0c1408'; BG_ALT='#060a05'; PANEL='#182010'; PANEL_ALT2='#11170f'
BORDER='#2a3a1e'; GREEN='#78b946'; GREEN_DEEP='#3f5c28'; PHOSPHOR='#cdeab0'
LCD='#8aa878'; LCD_GRID='#7f9c6d'; LIST_GRID='#c0dda3'
TERM20B=/usr/share/fonts/misc/ter-u20b.otb

# Shared 320x240 background, identical to the wallpaper's, so pieces cut from
# it line up with each other on screen.
grid=()
for ((x=4; x<320; x+=8)); do grid+=(-draw "line $x,0 $x,239"); done
for ((y=4; y<240; y+=8)); do grid+=(-draw "line 0,$y 319,$y"); done
magick -size 320x2 xc:none -fill '#00000038' -draw 'line 0,1 319,1' "$S/scan2.png"
magick -size 320x240 gradient:"$BG"-"$BG_ALT" -stroke '#121c0c' "${grid[@]}" -stroke none \
    \( -size 320x240 tile:"$S/scan2.png" \) -composite "$S/bg.png"

# body.png 320x240 RGBA: the list screens' whole background.
magick "$S/bg.png" -alpha set -depth 8 PNG32:"$C/body.png"

# top_bar.png 320x39 RGBA: header. Stock: opaque rows 0-33, soft shadow 34-38.
magick "$S/bg.png" -crop 320x34+0+0 +repage \
    \( +clone -fill "$PANEL_ALT2" -colorize 100 -alpha set -channel A -evaluate set 70% +channel \) -composite \
    -fill "$GREEN_DEEP" -draw 'line 0,32 319,32' -fill "$GREEN" -draw 'line 0,33 319,33' \
    \( -size 320x5 gradient:'#00000060'-'#00000000' \) -append \
    -depth 8 PNG32:"$C/top_bar.png"

# list_close.png 54x240 RGBA: the round side tab, an arc of the wallpaper's
# circle. Stock edge: circle centre (-117,120), radius 164 (x=47 at y=120).
CX=-117 CY=120 R=164
magick "$S/bg.png" -crop 54x240+0+0 +repage \
    \( +clone -fill "$PANEL" -colorize 100 -alpha set -channel A -evaluate set 75% +channel \) -composite \
    \( -size 54x240 xc:black -fill white -draw "circle $CX,$CY $((CX+R)),$CY" \) \
    -alpha off -compose CopyOpacity -composite -compose Over \
    -fill none -stroke "$GREEN_DEEP" -strokewidth 3 -draw "circle $CX,$CY $((CX+R-2)),$CY" \
    -stroke "$GREEN" -strokewidth 1 -draw "circle $CX,$CY $((CX+R-6)),$CY" \
    -depth 8 PNG32:"$C/list_close.png"

# Selection bars (RGB). The menu draws entry names in black (hard-coded in the
# menu program), so the bar is bright phosphor, with a Canonical Green
# "cursor" block on the left edge and scanlines; it stands out from the
# dimmer LCD list below.
selbar() {  # $1 height, $2 out, [$3 watermark render]
    local h=$1 out=$2 mark=${3:-}
    local args=()
    if [ -n "$mark" ]; then
        # watermark: the render's silhouette in deep green, right-aligned
        magick "$mark" -resize x$((h - 6)) -alpha extract -background "$LCD" -alpha shape \
            -channel A -evaluate multiply 0.45 +channel "$S/mark.png"
        args=("$S/mark.png" -gravity east -geometry +10+0 -composite -gravity northwest)
    fi
    magick -size 305x$h gradient:"$PHOSPHOR"-'#b4d698' \
        "${args[@]}" \
        \( -size 305x$h tile:"$S/scan2.png" -channel A -evaluate multiply 0.5 +channel \) -composite \
        -fill "$GREEN" -draw "rectangle 0,0 3,$((h-1))" \
        -fill "$GREEN_DEEP" -draw "line 0,$((h-1)) 304,$((h-1))" \
        -alpha off -depth 8 PNG24:"$out"
}
# The 28 px bar is the file lists' and settings' cursor: the menu draws the
# selected name in white on it (stock bar is strong blue), so it is dark.
magick -size 305x28 gradient:"$GREEN_DEEP"-'#2a3620' \
    \( -size 305x28 tile:"$S/scan2.png" -channel A -evaluate multiply 0.5 +channel \) -composite \
    -fill "$GREEN" -draw "rectangle 0,0 3,27" -draw "line 0,27 304,27" \
    -fill "$GREEN_DEEP" -draw "line 4,0 304,0" \
    -alpha off -depth 8 PNG24:"$C/select_bar.png"
selbar 57 "$C/select_bar_game.png" "$KIT/renders/200/bencvan.png"
selbar 57 "$C/select_bar_apps.png" "$KIT/renders/200/h-hex-office.png"

# Scrollbar. Stock thumb is 4 px wide at x=18..21 in a 25x44 image; the track
# image is 26x168. Track: dim line with tick marks every 8 px.
ticks=()
for ((y=4; y<168; y+=8)); do ticks+=(-draw "line 18,$y 21,$y"); done
magick -size 26x168 xc:none -fill "$BORDER" -draw 'rectangle 19,0 20,167' \
    -fill "$GREEN_DEEP" "${ticks[@]}" \
    -depth 8 PNG32:"$C/scroll_bg.png"
thumb() {  # $1 fill, $2 out
    magick -size 25x44 xc:none -fill "$1" -draw 'rectangle 18,1 21,42' \
        -fill "$PHOSPHOR" -draw 'line 18,1 18,42' \
        -fill "$GREEN_DEEP" -draw 'line 18,0 21,0' -draw 'line 18,43 21,43' \
        -depth 8 PNG32:"$2"
}
thumb "$GREEN" "$C/scroll_nor.png"
thumb '#a6d97c' "$C/scroll_sel.png"

# bar.png 273x1 RGB: a thin divider.
magick -size 273x1 xc:"$BORDER" -depth 8 PNG24:"$C/bar.png"

# list.png 320x187 RGBA: the list area. The menu draws entry names itself, in
# its built-in bitmap font: mid gray-blue (white on the selection bar, black in
# Apps), whatever is underneath. On the dim #8aa878 they vanished (device,
# 2026-12-11), so this is the light phosphor "LCD" panel, #cdeab0: the same
# brightness as the stock #E0E0E0 list, where those colors were designed to read.
lgrid=()
for ((x=4; x<320; x+=8)); do lgrid+=(-draw "line $x,0 $x,186"); done
for ((y=4; y<187; y+=8)); do lgrid+=(-draw "line 0,$y 319,$y"); done
magick -size 320x187 xc:"$PHOSPHOR" -stroke "$LIST_GRID" "${lgrid[@]}" -stroke none \
    \( -size 320x187 tile:"$S/scan2.png" -channel A -evaluate multiply 0.25 +channel \) -composite \
    \( -size 320x187 xc:black -fill white -draw 'roundrectangle 1,1 318,185 6,6' \) \
    -alpha off -compose CopyOpacity -composite -compose Over \
    -fill none -stroke "$GREEN_DEEP" -strokewidth 2 -draw 'roundrectangle 1,1 318,185 6,6' \
    -depth 8 PNG32:"$S/list_lcd.png"
cp "$S/list_lcd.png" "$C/list.png"

# Status-bar glyphs (clock digits, AM/PM, SD icon): keep the stock shapes and
# positions (alpha) but fill them phosphor; the dark recolour made them too dim.
for g in time0 time1 time2 time3 time4 time5 time6 time7 time8 time9 time_digit am pm sd; do
    magick "$C/../imgcommon/$g.png" -fill "$PHOSPHOR" -colorize 100 -depth 8 PNG32:"$C/$g.png"
done

# English list titles, 110x33 RGBA, in Terminus Bold: a green prompt then the
# name in phosphor. Stock text sits at about x=5, y=8. (_ko/_zh stay recoloured.)
title() {  # $1 file stem, $2 text
    magick -size 110x33 xc:none -font "$TERM20B" -pointsize 20 \
        -fill "$GREEN" -annotate +5+25 '>' \
        -fill "$PHOSPHOR" -annotate +25+25 "$2" \
        -depth 8 PNG32:"$TT/$1.png"
}
title apps     'Apps'
title ebook    'E-Books'
title explorer 'Explorer'
title games    'Games'
title movies   'Movies'
title music    'Music'
title photos   'Photos'

# ---------------------------------------------------------------- imgmain
M="$T/imgmain"
# The stock default wallpaper (used when Skin Maker never ran): BENCO's.
magick "$WALL" -alpha off -depth 8 PNG24:"$M/main_bg.png"

# Main-screen clock: stock shapes and positions, filled phosphor.
for g in time0 time1 time2 time3 time4 time5 time6 time7 time8 time9 time_digit time_bg colon; do
    magick "$M/$g.png" -fill "$PHOSPHOR" -colorize 100 -depth 8 PNG32:"$M/$g.png"
done

# Category labels (English ones; _ko/_zh stay recoloured), in Terminus Bold.
# Three stock sizes: L = the selected one (98x37), M = its neighbours (82x21),
# S = further out (52x16). Each is the largest Terminus size that fits the
# stock canvas, centred where the stock text was.
label() {  # $1 category stem, $2 text
    local size colour f stock sx cx cy w h fit pt font tw th x y glow
    for size in L M S; do
        f="$M/menu_$1_font$size.png"
        stock="$B/stock/usr/gp2x/imgmain/menu_$1_font$size.png"
        read -r w h < <(magick identify -format '%w %h\n' "$stock")
        # stock text's left edge and vertical centre: stock labels are
        # left-aligned, and the menu clips whatever crosses the left edge
        read -r sx cy < <(magick "$stock" -alpha extract -threshold 20% -format '%@' info: |
            awk -F'[x+]' '{printf "%d %d\n", $3, $4 + $2/2}')
        case $size in L) colour=$GREEN ;; M) colour=$PHOSPHOR ;; S) colour=$LCD ;; esac
        fit=""
        for pt in 24 22 20 18 16 14 12; do
            font=/usr/share/fonts/misc/ter-u${pt}b.otb
            # measured on the trimmed text: label: pads by a pixel
            read -r tw th < <(magick -background none -font "$font" -pointsize $pt label:"$2" -trim +repage -format '%w %h\n' info:)
            if [ "$tw" -le $((w - 2)) ] && [ "$th" -le $((h - 2)) ]; then fit=$pt; break; fi
        done
        [ -n "$fit" ] || { echo "label $1 $size: nothing fits"; exit 1; }
        magick -background none -fill "$colour" -font "$font" -pointsize $fit label:"$2" -trim +repage "$S/lbl.png"
        read -r tw th < <(magick identify -format '%w %h\n' "$S/lbl.png")
        x=$sx; [ $((x + tw)) -le $((w - 1)) ] || x=$((w - 1 - tw)); [ $x -ge 1 ] || x=1
        y=$((cy - th / 2)); [ $((y + th)) -le $((h - 1)) ] || y=$((h - 1 - th)); [ $y -ge 1 ] || y=1
        glow=()
        if [ $size = L ]; then  # selected: a soft green glow, kept inside the canvas
            glow=(\( +clone -alpha extract -blur 0x2 -level 0,140% -evaluate multiply 0.7
                  -background "$GREEN" -alpha shape \) +swap -geometry +0+0 -compose Over -composite)
        fi
        magick -size ${w}x${h} xc:none "$S/lbl.png" -geometry +$x+$y -composite \
            "${glow[@]}" -depth 8 PNG32:"$f"
    done
}
label apps     'Apps'
label camera   'Photos'
label ebook    'E-Books'
label explorer 'Explorer'
label games    'Games'
label music    'Music'
label video    'Movies'

# Music player top bar (imgmusic/top_bar.png, 320x39 RGBA): the player writes
# the song title on it in black, at about x 34-153, y 10-22 (stock and BENCO
# photos, 2026-12-11), so the dark recolor hid it. A light phosphor "LCD"
# plate goes behind the title only, x 31-195, short of the SD icon (~x 199);
# the clock and icons on the right are phosphor and need the dark bar.
MU="$T/imgmusic"
if [ -f "$MU/top_bar.png" ]; then
    magick "$MU/top_bar.png" \
        -fill "$PHOSPHOR" -stroke "$GREEN_DEEP" -strokewidth 1 -draw 'roundrectangle 31,6 195,27 4,4' \
        -depth 8 PNG32:"$MU/top_bar.png.new" && mv -f "$MU/top_bar.png.new" "$MU/top_bar.png"
fi

echo "styled: body top_bar list_close list select_bar(x3) scroll(x3) bar clock titles(x7) imgmain(wallpaper clock labels) imgmusic(title plate)"
