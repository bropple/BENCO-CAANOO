# BENCterm

A terminal for the Caanoo: a shell (its own BusyBox 1.38.0 ash, or the
firmware's 1.12.4 one without it) on a pseudo-terminal, drawn in 6x12 Terminus
(53x20), with a PictoChat-style touch keyboard that slides up over the bottom
of the screen. nano comes with it. The user's idea and
name, 2026-12-12. Player's guide: `README.txt` (shipped in the app folder).

```
apps/bencterm-src/build.sh             # -> apps/apps/bencterm/ (+ apps/apps/bencterm.ini)
apps/bencterm-src/extra/build_tools.sh # -> apps/apps/bencterm/bin/ (busybox, nano), terminfo/
apps/bencterm-src/tools/art.sh         # the menu icon and banner, from the user's renders in tools/art/
TMPDIR=<scratch> python3 -I apps/bencterm-src/tests/test.py
```

- `src/bencterm.c`, one static musl program (the emulators' `mcc`):
  - **The shell:** `posix_openpt`, unlock (`TIOCSPTLCK`), `/dev/pts/N`
    (`TIOCGPTN`), window size 53x20 (`TIOCSWINSZ`), then fork, `setsid`,
    the slave as the controlling terminal, `HOME` and the working directory
    `/mnt/sd`, then the shell: the app's `bin/busybox` as `sh` when it's
    there (the working directory at start, the app's folder from the `.gpe`,
    gives the path), with `bin/` first in `PATH`, else `/bin/sh`
    (`BENCTERM_SHELL` overrides both). `TERM=bencterm` and `TERMINFO` the
    app's `terminfo/` when `terminfo/b/bencterm` is there, else `vt102`. Its end (EIO on the master)
    quits; quitting hangs it up (SIGHUP to its process group, then SIGKILL).
  - **The terminal:** a VT102 subset (cursor moves, erase, insert/delete
    lines and characters, scroll regions, SGR colors, pending wrap, cursor-key
    mode, cursor-position and device-attribute reports); 500 lines of
    scrollback (lines that scroll off the top of the whole screen).
  - **The keyboard:** five rows of fifteen key widths (`kb_rows`); keys type
    when touched, repeat when held (not Shift, Ctrl, the hide key). It slides
    (19 px a frame); the text above moves with it so the lowest line in use
    sits just above the keys, but never so far that the cursor's line leaves
    the top (vi uses all 20 rows).
  - **A USB keyboard** (the user's idea, 2026-12-13; DESIGN_RULES.md): once
    a second `/dev/input/event0`-`15` are tried, and a node with A, Z, Enter
    and Space is taken and grabbed (`EVIOCGRAB`); unplugged (ENODEV), it's
    dropped. Linux key codes to a US layout (`kmap`), the Linux console's
    sequences for Home/End/Insert/Delete/PgUp/PgDn/F-keys, Alt as Esc first,
    Caps Lock with its light (an `EV_LED` write), the kernel's repeats
    (value 2). Its first key tucks the touch keyboard away; the last one
    unplugged brings it back. Shift+PgUp/PgDn page the scrollback. Tests
    give it an events file (`BENCTERM_KBD`) and never look at `/dev/input`
    (it would grab the PC's keyboard).
  - Frames at 30 a second, drawn only when something changed (and twice a
    second for the cursor's blink).
- **Tests** (`tests/test.py`): the Caanoo's own BusyBox from the firmware
  backup under qemu (a wrapper per applet, as `themes-src/test.sh`), typed
  on the keyboard by taps: Shift and symbols (`echo A$((6*7))`), ^C on a
  `sleep`, Ctrl then d, 40 lines with the keyboard away and back, dragging
  through the scrollback, vi (insert, Esc, `:wq`, `cat`), and a USB
  keyboard (Shift, a held key's repeats, Caps Lock, Ctrl-C, Up for history,
  Shift+PgUp). Then, from the app's folder with no `BENCTERM_SHELL` (as the
  `.gpe` starts it): the app's own BusyBox and nano, which BENCterm runs
  itself, so this PC's binfmt qemu-arm runs them (skipped without it, or
  without `bin/busybox`): nano types, `^O` writes, `^X` quits; `xxd`, `TERM`,
  `sort | tac` and `${HOME##*/}` with no `PATH` to any applet.
- **Pictures** (`tools/art/`, the user's renders, 2026-12-12): the icon is
  the all-in-one computer; the banner has the two at their desks, outlined in
  the theme's mid green (they're near-black, as the banner).
- **Extra tools** (`extra/`, the user's idea, 2026-12-13: "busybox and
  nano"): `build_tools.sh` downloads once into `extra/dl/` (10 MB), checks
  the pinned SHA-256s (the GPG signatures were checked when pinned: Denys
  Vlasenko, Benno Schulenberg, Thomas Dickey) and builds in `extra/build/`
  (about 120 MB, kept between runs; either folder can go):
  - **BusyBox 1.38.0** (1.3 MB, static, 396 applets): defconfig plus
    `busybox.cfg`. The standalone shell with applets preferred runs every
    applet without symlinks (the SD card is FAT); applets that can't run in
    the shell start a new BusyBox through `/proc/self/exe`. Left out: the
    flash and UBI tools (`flash_eraseall`, `nandwrite`, `ubi*`: a mistyped
    command must never reach the internal flash), init, `tc`, and the history
    file (it would write the SD card after every command).
  - **nano 9.3** on **ncurses 6.6** (757 KB, static, wide characters). It
    finds the terminal in `$TERMINFO`.
  - **`bencterm.ti`**: the terminal's description, compiled by the PC's
    `tic`. It lists only what `bencterm.c` does: no insert mode (`ich`
    instead), no line drawing, eight colors, the keys it sends (Backspace is
    DEL), 53x20.
  - Build notes: `mcc` is a bare-metal GCC, so it defines no `__linux__`
    (`-D__linux__ -D__unix__` here, not in `mcc`); Linux's user-space headers
    come from sabotage-linux/kernel-headers 6.12 (only `generic/` and ARM's
    `asm/` are copied; its Makefile never runs); BusyBox merges objects with
    `ld -r`, so `LD` is the plain linker (with `mcc` that would add musl's
    startup files); `-lm` must find musl's empty `libm.a` (`-L`), not the
    bare-metal newlib one; gnulib reads its warning flags from the
    preprocessor's output, which `mcc`'s forced-in `caanoo_flush.h` lands
    in, so nano is built with `GL_CFLAG_GNULIB_WARNINGS=`.
  - Not yet on the device.
- On the device (2026-12-13): the shell works, and so does a USB keyboard
  (a Logitech wireless one, through its receiver).
