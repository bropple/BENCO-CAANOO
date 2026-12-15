#!/usr/bin/env bash
# Builds DumpOS art: dumpos.png icon (22x25 RGBA), title_dumpos.png (305x57 RGB)
# and the 320x240 splash frames (raw 24-bit BGR for /dev/fb0; PNG previews in build/).
# Naming follows PocketSNES on the Caanoo: <name>.png + title_<name>.png.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
B="$HERE/build"
APP="$HERE/../apps/apps/dumpos"
mkdir -p "$B" "$APP/splash"

python3 -I "$HERE/sprites.py" "$B"

up() { magick "$1" -filter point -resize "$2" "$3"; }   # crisp pixel scaling
up "$B/chip.png"       200% "$B/chip2.png"
up "$B/chip.png"       400% "$B/chip4.png"
up "$B/chip_happy.png" 400% "$B/happy4.png"
up "$B/sd.png"         200% "$B/sd2.png"
up "$B/sd.png"         300% "$B/sd3.png"
up "$B/sparkle.png"    200% "$B/sparkle2.png"

TERM12=/usr/share/fonts/misc/ter-u12n.otb
TERM12B=/usr/share/fonts/misc/ter-u12b.otb
TERM16B=/usr/share/fonts/misc/ter-u16b.otb
BG1='#2a1c22'; BG2='#110b0e'; HEX='#34262c'; INK='#eadbd0'; DIM='#9c8a86'
ORANGE='#d97757'; ORANGE_HI='#f6b393'; OUTLINE='#2b1b17'

# Faint hexdump wallpaper: a real Caanoo-ish ELF header + NAND bytes.
HEXDUMP=$'7f 45 4c 46 01 01 01 00 00 00 00 00 00 00 00 00 02 00 28 00 01 00 00 00\n00 80 00 00 34 00 00 00 ff ff ff ff 55 aa 27 05 19 56 de ad be ef 00 01 de\nc0 de 0b 00 13 37 ca fe ba be 7f 45 4c 46 2e 74 65 78 74 00 2e 64 61 74 61\n62 72 61 69 6e 20 62 61 63 6b 75 70 21 00 ff ff ff ff ff ff ff ff ff ff ff'

# Gradient-filled "DumpOS" wordmark with outline and drop shadow.
wordmark() {  # $1 pointsize, $2 out
    local ps=$1 out=$2
    magick -size 400x80 xc:none -font Roboto-Black -pointsize "$ps" \
        -fill black -annotate +6+$((ps+4)) 'DumpOS' -trim +repage "$B/wm_mask.png"
    local geo; geo=$(magick identify -format '%wx%h' "$B/wm_mask.png")
    magick -size "$geo" gradient:"$ORANGE_HI"-"$ORANGE" "$B/wm_mask.png" \
        -compose CopyOpacity -composite "$B/wm_fill.png"
    # outline = dilated mask in dark brown; shadow = offset blurred black
    magick "$B/wm_mask.png" -bordercolor none -border 4 \
        -channel A -morphology Dilate Disk:2 +channel \
        -fill "$OUTLINE" -colorize 100 "$B/wm_outline.png"
    magick "$B/wm_outline.png" \( +clone -background black -shadow 70x1+2+2 \) \
        +swap -background none -layers merge +repage \
        "$B/wm_fill.png" -geometry +4+4 -composite "$out"
}

# ---------------------------------------------------------------- icon.png
cp "$B/chip.png" "$APP/dumpos.png"

# --------------------------------------------------------------- title.png
# The Caanoo menu hides the left ~50 px of the banner behind its round "back"
# tab, so x < SAFE holds only background (hexdump); everything else sits right.
SAFE=58
wordmark 30 "$B/wordmark.png"
magick -size 305x57 gradient:"$BG1"-"$BG2" \
    -font "$TERM12" -pointsize 12 -fill "$HEX" -annotate +2+11 "$HEXDUMP" \
    "$B/wordmark.png" -geometry +$((SAFE-3))+1 -composite \
    "$B/sparkle2.png" -geometry +180+3 -composite \
    -font "$TERM12" -fill "$INK" -annotate +$((SAFE+2))+51 "brain backup, read-only" \
    "$B/chip2.png" -geometry +200+4 -composite \
    -font "$TERM12B" -fill "$ORANGE" -annotate +247+30 '1' \
    -fill "$ORANGE_HI" -annotate +255+24 '0' \
    -fill "$ORANGE" -annotate +263+32 '1' \
    "$B/sd2.png" -geometry +273+20 -composite \
    -fill "$OUTLINE" -draw 'rectangle 0,56 304,56' \
    -alpha off -strip PNG24:"$APP/title_dumpos.png"

# ---------------------------------------------------------------- splashes
wordmark 40 "$B/wordmark_big.png"
splash() {  # $1 name, $2 mascot, $3 headline, $4 detail, $5 progress 0..4
    local name=$1 mascot=$2 head=$3 detail=$4 step=$5
    local args=()
    local i
    for i in 1 2 3 4; do
        local x0=$((80 + (i-1)*42)) x1=$((80 + (i-1)*42 + 36))
        if (( i <= step )); then args+=(-fill "$ORANGE"); else args+=(-fill '#3a2a31'); fi
        args+=(-draw "rectangle $x0,210 $x1,216")
    done
    magick -size 320x240 gradient:"$BG1"-"$BG2" \
        -font "$TERM12" -pointsize 12 -fill "$HEX" \
        -annotate +4+14 "$HEXDUMP" -annotate +4+226 "$HEXDUMP" \
        "$B/wordmark_big.png" -gravity north -geometry +0+8 -composite \
        "$mascot" -gravity center -geometry -22-16 -composite \
        "$B/sd3.png" -gravity center -geometry +52+4 -composite \
        -gravity north -font "$TERM16B" -pointsize 16 -fill "$INK" -annotate +0+166 "$head" \
        -font "$TERM12" -pointsize 12 -fill "$DIM" -annotate +0+186 "$detail" \
        -gravity northwest "${args[@]}" \
        -alpha off -strip PNG24:"$B/splash_$name.png"
    # Caanoo fb0 is 24 bpp; Linux packs that little-endian, so bytes are B,G,R.
    magick "$B/splash_$name.png" -depth 8 bgr:"$APP/splash/$name.bgr"
}
splash step1 "$B/chip4.png"  "1/4  peeking at the hardware"  "please don't turn me off" 1
splash step2 "$B/chip4.png"  "2/4  packing up my files"      "zipping my own brain"     2
splash step3 "$B/chip4.png"  "3/4  copying the raw flash"    "this is the slow bit"     3
splash step4 "$B/chip4.png"  "4/4  checksums + tidying up"   "nearly there"             4
splash done  "$B/happy4.png" "all done! your brain is safe" "look in dumpos/dump/"     4
splash fail  "$B/chip4.png"  "hmm, something went wrong"     "read dump/log.txt"        0

echo "built: $APP/dumpos.png $APP/title_dumpos.png $APP/splash/"
