#!/usr/bin/env bash
# Build the two files of a BENCO-CAANOO release, from this workspace's built apps:
#
#   bash publish/make_release.sh            # VER defaults to today, as 2026.12.14
#
#   publish/dist/BENCO-CAANOO-<VER>.zip
#       the SD card's folders (game/, apps/): unzip at the card's root. Every
#       app folder carries the license texts its programs need (licenses/).
#   publish/dist/BENCO-CAANOO-<VER>-third-party-sources.tar.xz
#       the exact source of every third-party program in the zip: the nine
#       emulator cores at the commits they were built from, BusyBox, ncurses
#       and nano for BENCterm, and musl. With the repository (our code and
#       the scripts that patch and build these), it is the complete source of
#       every binary, as the GPL and PicoDrive's license ask.
#
# Build the apps first (their build scripts write into apps/game and apps/apps).
# The BENCO menu theme is not included: it is made from GPH's own menu images,
# so each owner builds it from their own Caanoo (skins/benco/build_theme.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(cd "$HERE/.." && pwd)"
VER="${VER:-$(date +%Y.%m.%d)}"
OUT="$HERE/dist"
A="$W/apps"
C="$A/emu-src/cores"
DL="$A/bencterm-src/extra/dl"

# LICENSE and NOTICE: in the workspace they wait in publish/repo/; in the repository, at its root
REPO="$HERE/repo"; [ -f "$REPO/LICENSE" ] || REPO="$W"

T=$(mktemp -d "${TMPDIR:-/tmp}/release.XXXXXX")
trap 'rm -rf -- "$T"' EXIT
mkdir -p "$OUT"

# --- license texts, gathered once ------------------------------------------------------
L="$T/lic"; mkdir -p "$L"
cp "$REPO/LICENSE"                               "$L/BENCO-MIT.txt"
cp "$C/gambatte/COPYING"                         "$L/GPL-2.0.txt"
cp "$C/nxengine/nxengine/LICENSE"                "$L/GPL-3.0.txt"
cp "$C/picodrive/COPYING"                        "$L/PicoDrive-license.txt"
sed -n '1,/^ \*\//p' "$C/snes9x2002/src/copyright.h" > "$L/Snes9x-license.txt"
cp "$A/apps/bencomidi/licenses/musl-MIT.txt"     "$L/musl-MIT.txt"
cp "$A/apps/bencomidi/licenses/Terminus-OFL-1.1.txt" "$L/Terminus-OFL-1.1.txt"
cp "$A/apps/bencomidi/licenses/TinySoundFont-MIT.txt" "$L/TinySoundFont-MIT.txt"
cp "$A/apps/bencomidi/licenses/TinyMidiLoader-zlib.txt" "$L/TinyMidiLoader-zlib.txt"
tar -xzf "$DL/ncurses-6.6.tar.gz" -O ncurses-6.6/COPYING > "$L/ncurses-license.txt"
lic() {  # lic DIR NAME...: copy license texts into DIR/licenses/
    local d="$1"; shift; mkdir -p "$d/licenses"
    for n in "$@"; do cp "$L/$n" "$d/licenses/"; done
}

# --- the card ---------------------------------------------------------------------------
K="$T/card"; mkdir -p "$K/game" "$K/apps"
X=(--exclude=logs --exclude=config --exclude=settings.txt --exclude=log.txt --exclude=.card.bgr
   --exclude=photo --exclude='*_live.txt')
for app in emu matchfiled; do
    cp "$A/game/$app.ini" "$K/game/"
    rsync -a "${X[@]}" "$A/game/$app" "$K/game/"
done
for app in bencomidi bencothemes bencterm; do
    cp "$A/apps/$app.ini" "$K/apps/"
    rsync -a "${X[@]}" --exclude=/bencothemes/themes --exclude=/bencothemes/kit/stock "$A/apps/$app" "$K/apps/"
done

lic "$K/game/emu" BENCO-MIT.txt GPL-2.0.txt GPL-3.0.txt PicoDrive-license.txt Snes9x-license.txt musl-MIT.txt \
    Terminus-OFL-1.1.txt TinySoundFont-MIT.txt TinyMidiLoader-zlib.txt
cat > "$K/game/emu/licenses/README.txt" <<'EOF'
Which program is under which license

  bin/nes.bin         QuickNES                GPL-2.0.txt
  bin/nes_fceumm.bin  FCEUmm                  GPL-2.0.txt
  bin/gb.bin          Gambatte                GPL-2.0.txt
  bin/gba.bin         gpSP                    GPL-2.0.txt
  bin/snes.bin        Snes9x 2002             Snes9x-license.txt (non-commercial)
  bin/sms.bin, md.bin PicoDrive               PicoDrive-license.txt (non-commercial)
  bin/ps1.bin         PCSX ReARMed            GPL-2.0.txt
  bin/doom.bin        PrBoom                  GPL-2.0.txt (music: TinySoundFont, TinyMidiLoader)
  bin/cave.bin        NXEngine                GPL-3.0.txt
  bin/ps1gpu.bin      BENCO's own             BENCO-MIT.txt

Every emulator also holds BENCO's frontend (BENCO-MIT.txt), musl
(musl-MIT.txt) and the Terminus font (Terminus-OFL-1.1.txt). ps1gpu.bin
holds none of those: it uses the Caanoo's own libraries. The source of all
of it: the BENCO-CAANOO repository and the release's third-party-sources
archive.
EOF
lic "$K/game/matchfiled" BENCO-MIT.txt musl-MIT.txt Terminus-OFL-1.1.txt
lic "$K/apps/bencterm" BENCO-MIT.txt GPL-2.0.txt GPL-3.0.txt ncurses-license.txt musl-MIT.txt Terminus-OFL-1.1.txt
cat > "$K/apps/bencterm/licenses/README.txt" <<'EOF'
bencterm.bin   BENCO's own (BENCO-MIT.txt), with musl and the Terminus font
bin/busybox    BusyBox 1.38.0 (GPL-2.0.txt)
bin/nano       nano 9.3 (GPL-3.0.txt), with ncurses 6.6 (ncurses-license.txt)
Sources: the release's third-party-sources archive.
EOF
# BENCO Themes' screens again, into the release's copy: no theme, and a Stock
# card without the Caanoo's own wallpaper on it (GPH's)
mkdir -p "$T/nothemes"
APP="$K/apps/bencothemes" THEMES="$T/nothemes" STOCK_PICTURE=0 bash "$A/themes-src/build.sh" >"$T/themes_build.log" 2>&1 ||
    { cat "$T/themes_build.log"; exit 1; }
cmp -s "$K/apps/bencothemes/ui/stock.bgr" "$A/apps/bencothemes/ui/stock.bgr" && { echo "the Stock card still has the picture"; exit 1; }

lic "$K/apps/bencomidi" BENCO-MIT.txt
lic "$K/apps/bencothemes" BENCO-MIT.txt
mkdir -p "$K/apps/bencothemes/themes"
cat > "$K/apps/bencothemes/themes/README.txt" <<'EOF'
Themes go here, one folder each (GUIDE.pdf shows how to make one).

The BENCO theme is not included: it is made from the Caanoo menu's own
images, which are GPH's. To make it from your own Caanoo: press X on the
Stock card to export the stock files to kit/stock/, copy that folder to a
computer, and run skins/benco/build_theme.sh from the BENCO-CAANOO
repository with STOCK_FROM pointing at it (it needs ImageMagick 7 and
Python 3). Then apps/themes-src/build.sh, with the same STOCK_FROM, checks
it and puts it in the repository's apps/apps/bencothemes/themes/: copy
that benco folder here.
EOF

cat > "$K/README.txt" <<EOF
BENCO-CAANOO $VER: apps for the GPH Caanoo
=====================================$(printf '%*s' ${#VER} '' | tr ' ' '=')

Unzip at the root of the Caanoo's SD card. game/ and apps/ merge with the
folders already there. The apps then appear in the Caanoo's menu:

  Games:  BENCO Emulators (game/emu: read MANUAL.pdf), Match Filed
  Apps:   BENCO MIDI, BENCO Themes, BENCterm

No games, BIOS files or WADs are included. BENCO Emulators makes its
folders (roms/, bios/, saves/...) on the card the first time it runs.

Source, notes and newer builds: https://github.com/bropple/BENCO-CAANOO
Licenses: each app's licenses/ folder; LICENSE and NOTICE here.
EOF
cp "$REPO/LICENSE" "$REPO/NOTICE" "$K/"

# nothing of GPH's, nothing left over from use
if find "$K" -path '*/usr/gp2x/*' -o -name 'HYUni*' -o -name 'log*.txt' -o -name '*.wav' | grep .; then
    echo "^ should not be in the release"; exit 1
fi
Z="$OUT/BENCO-CAANOO-$VER.zip"
rm -f -- "$Z"
(cd "$K" && 7z a -tzip -mx=9 "$Z" game apps README.txt LICENSE NOTICE >/dev/null)
echo "$(unzip -l "$Z" | tail -1 | awk '{print $2}') files, $(du -h "$Z" | cut -f1): $Z"

# --- the third-party sources -------------------------------------------------------------
N="BENCO-CAANOO-$VER-third-party-sources"
S="$T/$N"; mkdir -p "$S/cores" "$S/bencterm" "$S/toolchain"
declare -A URL=(
  [fceumm]=https://github.com/libretro/libretro-fceumm   [gambatte]=https://github.com/libretro/gambatte-libretro
  [gpsp]=https://github.com/libretro/gpsp                [nxengine]=https://github.com/libretro/nxengine-libretro
  [pcsx_rearmed]=https://github.com/libretro/pcsx_rearmed [picodrive]=https://github.com/libretro/picodrive
  [prboom]=https://github.com/libretro/libretro-prboom   [quicknes]=https://github.com/libretro/QuickNES_Core
  [snes9x2002]=https://github.com/libretro/snes9x2002)
{
  echo "Third-party sources for BENCO-CAANOO $VER"
  echo
  echo "cores/: each emulator core as cloned (with its submodules), at the"
  echo "commit below, without its .git folder. BENCO-CAANOO's scripts"
  echo "(apps/emu-src/cores/fix_*.py and build_*.sh) make the changes and"
  echo "build them; nothing here is changed by hand."
  echo
} > "$S/SOURCES.txt"
for n in fceumm gambatte gpsp nxengine pcsx_rearmed picodrive prboom quicknes snes9x2002; do
    [ -z "$(git -C "$C/$n" status --porcelain)" ] || { echo "$n: the clone has changes; not a clean source"; exit 1; }
    rsync -a --exclude=.git "$C/$n/" "$S/cores/$n/"
    printf '  %-13s %s  %s\n' "$n" "$(git -C "$C/$n" rev-parse HEAD)" "${URL[$n]}" >> "$S/SOURCES.txt"
done
cp "$DL"/busybox-1.38.0.tar.bz2 "$DL"/ncurses-6.6.tar.gz "$DL"/nano-9.3.tar.xz "$DL"/kernel-headers-6.12.77-1.tar.gz "$S/bencterm/"
cp "$A/emu-src/toolchain/musl-1.2.5.tar.gz" "$S/toolchain/"
cat >> "$S/SOURCES.txt" <<'EOF'

bencterm/: the release tarballs BENCterm's BusyBox and nano are built
from (apps/bencterm-src/extra/build_tools.sh, with busybox.cfg), as
downloaded: BusyBox 1.38.0, ncurses 6.6, nano 9.3, and the kernel headers
they compile against.

toolchain/: musl 1.2.5, the C library every program is linked with
(apps/emu-src/toolchain/build_musl.sh).

TinySoundFont and TinyMidiLoader are in the repository
(apps/midi-src/third_party/).
EOF
TX="$OUT/$N.tar.xz"
rm -f -- "$TX"
tar -C "$T" --sort=name --owner=0 --group=0 --numeric-owner -cf - "$N" | xz -9 -T0 > "$TX"
echo "$(du -h "$TX" | cut -f1): $TX"
