#!/usr/bin/env bash
# BENCO recolour of one stock Caanoo menu image: recolor.sh IN.png OUT.png
#
# BENCO_MODE=dark (default): matches the dark main menu.
#   - grey pixels (the stock's light surfaces and dark glyphs) have their
#     lightness inverted and mapped onto a BENCO ramp: light panels become
#     near-black green, dark digits/titles/icons become phosphor green
#   - coloured pixels (the stock blue accents) keep their lightness and are
#     hue-rotated to BENCO green, so "selected" still stands out
#   - in between, the two are blended by chroma (distance from grey; unlike
#     HSL saturation it stays low for near-white pixels with a faint tint)
# BENCO_MODE=light: the first version; lightness kept, blue -> green, then a
#   pale phosphor tint over everything.
#
# Alpha is untouched. Output keeps the input's size and colour type (RGB stays
# RGB, RGBA stays RGBA, 8 bits), since the menu was built against those files.
set -euo pipefail
in=$1 out=$2
MODE=${BENCO_MODE:-dark}
HUE=${BENCO_HUE:-42}            # -modulate hue: 100 = none; ~42 = blue -> green
SAT=${BENCO_SAT:-55}            # -modulate saturation: stock blue is too vivid
TINT=${BENCO_TINT:-'#e4f2d6'}   # light mode: multiply colour, pale phosphor
RAMP=${BENCO_RAMP:-}            # dark mode: 1x256 ramp image, dark -> light

case "$(magick identify -format '%A' "$in")" in   # Undefined = no alpha channel
    Undefined|False) fmt=PNG24 ;;
    *)               fmt=PNG32 ;;
esac

if [ "$MODE" = light ]; then
    magick "$in" -modulate 100,"$SAT","$HUE" \
        \( +clone -alpha off -fill "$TINT" -colorize 100 \) \
        -channel RGB -compose Multiply -composite +channel \
        -depth 8 -strip "$fmt:$out"
    exit 0
fi

[ -n "$RAMP" ] && [ -f "$RAMP" ] || { echo "recolor.sh: dark mode needs BENCO_RAMP" >&2; exit 1; }
magick "$in" -write mpr:src +delete \
    \( mpr:src -alpha off -colorspace gray -negate "$RAMP" -clut \) \
    \( mpr:src -alpha off -modulate 100,"$SAT","$HUE" \) \
    \( mpr:src -alpha off -colorspace HCL -channel G -separate +channel -level 8%,30% \) \
    -compose Over -composite \
    \( mpr:src -alpha extract \) -alpha off -compose CopyOpacity -composite \
    -depth 8 -strip "$fmt:$out"
