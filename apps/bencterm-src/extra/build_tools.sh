#!/usr/bin/env bash
# Build BENCterm's extra tools: a current BusyBox and nano, static against musl
# (the emulators' mcc), into apps/apps/bencterm/:
#   bin/busybox            BusyBox 1.38.0, BENCterm's shell (its ash, standalone:
#                          every applet runs without symlinks, which FAT can't hold)
#   bin/nano               nano 9.3 on ncurses 6.6
#   terminfo/b/bencterm    the terminal's description for ncurses (bencterm.ti)
#   apps/bencterm-src/extra/build_tools.sh [busybox|nano]...   (both by default)
# The sources are downloaded once into dl/ and checked against the SHA-256s below
# (BusyBox: its published one; all three tarballs' GPG signatures were checked
# when they were pinned, 2026-12-13: Denys Vlasenko, Benno Schulenberg, Thomas
# Dickey). Linux's user-space headers (sabotage-linux/kernel-headers, unsigned:
# only header files are copied, its Makefile never runs) give BusyBox what musl
# lacks. Unpacked and built in build/ (kept between runs).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../../emu-src/toolchain"
APP="$HERE/../../apps/bencterm"
DL="$HERE/dl"
B="$HERE/build"
mkdir -p "$DL" "$B/src" "$APP/bin" "$APP/terminfo"
# mcc is a bare-metal ARM GCC (arm-none-eabi): it doesn't say it targets Linux,
# and BusyBox, ncurses and nano decide what to include by these
OSDEF="-D__linux__ -D__linux -D__unix__ -D__unix"
bash "$TC/build_musl.sh" >/dev/null

fetch() {   # file, url, sha256: download once, check, unpack into build/src
    [ -f "$DL/$1" ] || curl -sSfL --max-time 600 -o "$DL/$1" "$2"
    echo "$3  $DL/$1" | sha256sum -c --quiet
    local top
    top=$(tar tf "$DL/$1" | head -1 | cut -d/ -f1)
    [ -d "$B/src/$top" ] || tar xf "$DL/$1" -C "$B/src"
    echo "$B/src/$top"
}

kheaders() {   # Linux 6.12's user-space headers for ARM, in build/kheaders
    local s
    s=$(fetch kernel-headers-6.12.77-1.tar.gz \
        https://github.com/sabotage-linux/kernel-headers/archive/refs/tags/v6.12.77-1.tar.gz \
        cfc4eab6968b08607c44fbf7f80df7dfaa3aceb1e0712a02ff3785f58b112968)
    if [ ! -f "$B/kheaders/linux/version.h" ]; then
        rm -rf "$B/kheaders"; mkdir -p "$B/kheaders"
        cp -R "$s/generic/include/." "$B/kheaders/"
        cp -R "$s/arch/arm/include/asm" "$B/kheaders/"   # the rest there links to generic/
    fi
}

busybox() {
    local s o="$B/busybox"
    s=$(fetch busybox-1.38.0.tar.bz2 https://busybox.net/downloads/busybox-1.38.0.tar.bz2 \
        34f9ea6ff8636f2c9241153b9114eefa9e65674a45318ae1ef95bb5f31c53bb2)
    mkdir -p "$o"
    # LD: BusyBox merges objects with "$(LD) -r", and its default ($(CC)) would
    # be mcc, which adds musl's startup files and our linker script to that
    local M=(make -C "$s" O="$o" CROSS_COMPILE=arm-none-eabi- CC="$TC/mcc" LD=arm-none-eabi-ld HOSTCC=gcc)
    # the configuration: BusyBox's defaults, then busybox.cfg's changes on top
    if [ ! -f "$o/.config" ] || [ "$HERE/busybox.cfg" -nt "$o/.config" ] || [ "$0" -nt "$o/.config" ]; then
        "${M[@]}" defconfig >"$o/config.log" 2>&1
        while IFS= read -r line; do
            case "$line" in ''|'#'*) continue;; esac
            key=${line%%=*}
            sed -i -e "/^$key=/d" -e "/^# $key is not set/d" "$o/.config"
            if [ "${line#*=}" = n ]; then echo "# $key is not set" >>"$o/.config"; else echo "$line" >>"$o/.config"; fi
        done <"$HERE/busybox.cfg"
        sed -i "/^CONFIG_EXTRA_CFLAGS=/d" "$o/.config"
        echo "CONFIG_EXTRA_CFLAGS=\"$OSDEF -isystem $B/kheaders\"" >>"$o/.config"
        # -lm, -lcrypt...: musl's (empty: all in libc.a), not the bare-metal toolchain's newlib ones
        sed -i "/^CONFIG_EXTRA_LDFLAGS=/d" "$o/.config"
        echo "CONFIG_EXTRA_LDFLAGS=\"-L$TC/musl-arm/lib\"" >>"$o/.config"
        # new options take their defaults; yes ends on a broken pipe (not a failure)
        (yes '' || true) | "${M[@]}" oldconfig >>"$o/config.log" 2>&1
    fi
    "${M[@]}" -j"$(nproc)" busybox >"$o/build.log" 2>&1 || { grep -B2 -A6 -E 'error|Error' "$o/build.log" | head -60; exit 1; }
    "$TC/check_elf.sh" "$o/busybox_unstripped"
    cp "$o/busybox_unstripped" "$B/busybox.elf"    # crash addresses -> addr2line
    arm-none-eabi-strip -o "$APP/bin/busybox" "$o/busybox_unstripped"
    ls -la "$APP/bin/busybox"
}

nano() {
    local n s o
    n=$(fetch ncurses-6.6.tar.gz https://ftp.gnu.org/gnu/ncurses/ncurses-6.6.tar.gz \
        355b4cbbed880b0381a04c46617b7656e362585d52e9cf84a67e2009b749ff11)
    s=$(fetch nano-9.3.tar.xz https://ftp.gnu.org/gnu/nano/nano-9.3.tar.xz \
        a9affc52c9596ee0682bcdd4ceb3c0b235eb221d83d733dfd9b0dff45897cb0d)
    local host=arm-linux-musleabi
    local env=(CC="$TC/mcc" AR=arm-none-eabi-ar RANLIB=arm-none-eabi-ranlib STRIP=arm-none-eabi-strip
               CFLAGS="-O2 $OSDEF -isystem $B/kheaders" CPPFLAGS="$OSDEF -isystem $B/kheaders")
    # ncurses: the wide-character library, static, no programs; it looks for
    # terminal descriptions in $TERMINFO (BENCterm sets it), then the folders
    # built in (none on the Caanoo)
    o="$B/ncurses"
    if [ ! -f "$B/ncurses-inst/lib/libncursesw.a" ]; then
        rm -rf "$o"; mkdir -p "$o"
        (cd "$o" && env "${env[@]}" "$n/configure" --host=$host --build="$(gcc -dumpmachine)" \
            --prefix=/usr --without-shared --without-cxx --without-cxx-binding --without-ada \
            --without-progs --without-tests --without-manpages --enable-widec --disable-stripping \
            --with-terminfo-dirs=/usr/share/terminfo --with-default-terminfo-dir=/usr/share/terminfo \
            --disable-home-terminfo --without-dlsym --without-gpm >"$o/configure.log" 2>&1) ||
            { tail -30 "$o/configure.log"; exit 1; }
        make -C "$o" -j"$(nproc)" libs >"$o/build.log" 2>&1 || { grep -B2 -A6 'rror' "$o/build.log" | head -40; exit 1; }
        make -C "$o" DESTDIR="$B/ncurses-inst" install.libs >"$o/install.log" 2>&1 || { tail -20 "$o/install.log"; exit 1; }
        # installed under DESTDIR/usr: flatten
        cp -R "$B/ncurses-inst/usr/." "$B/ncurses-inst/" && rm -rf "$B/ncurses-inst/usr"
    fi
    o="$B/nano"
    if [ ! -f "$o/src/nano" ] || [ -n "$(find "$s/src" -newer "$o/src/nano" -name '*.c' | head -1)" ]; then
        rm -rf "$o"; mkdir -p "$o"
        (cd "$o" && env "${env[@]}" CPPFLAGS="$OSDEF -isystem $B/kheaders -I$B/ncurses-inst/include -I$B/ncurses-inst/include/ncursesw" \
            LDFLAGS="-L$B/ncurses-inst/lib" PKG_CONFIG=false NCURSESW_LIBS="-lncursesw" \
            "$s/configure" --host=$host --build="$(gcc -dumpmachine)" --enable-utf8 --disable-nls \
            --disable-libmagic --disable-speller --sysconfdir=/etc >"$o/configure.log" 2>&1) ||
            { tail -30 "$o/configure.log"; exit 1; }
        # gnulib's list of warnings to quiet is read from the preprocessor's
        # output, which mcc's forced-in caanoo_flush.h declaration lands in: drop it
        make -C "$o" -j"$(nproc)" GL_CFLAG_GNULIB_WARNINGS= >"$o/build.log" 2>&1 ||
            { grep -B2 -A6 'rror' "$o/build.log" | head -40; exit 1; }
    fi
    "$TC/check_elf.sh" "$o/src/nano"
    cp "$o/src/nano" "$B/nano.elf"
    arm-none-eabi-strip -o "$APP/bin/nano" "$o/src/nano"
    ls -la "$APP/bin/nano"
    # the terminal's description, compiled by the PC's tic into the folder
    # BENCterm points TERMINFO at
    tic -x -o "$APP/terminfo" "$HERE/bencterm.ti"
    ls -la "$APP/terminfo/b/bencterm"
}

kheaders
WHAT=("$@"); [ ${#WHAT[@]} -gt 0 ] || WHAT=(busybox nano)
for w in "${WHAT[@]}"; do
    case $w in busybox) busybox;; nano) nano;; *) echo "unknown: $w"; exit 2;; esac
done
