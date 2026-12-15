BENCterm
========

A terminal for the Caanoo: a shell (a current BusyBox's ash, in the app's bin
folder) with a touch keyboard under it, and the nano text editor. It starts in /mnt/sd, the SD
card. Type exit, or hold HOME, to go back to the menu.

The keyboard
------------

Tap the keys with the stylus or a fingernail. Shift is for one key; tap it
twice for capitals until you tap it again (it shows yellow). Ctrl is for one
key: Ctrl, then c is Ctrl-C. ^C is there as a key of its own.

The key in the bottom right corner tucks the keyboard away: the text gets the
whole screen. Tap the tab in the corner (or press Y) to bring it back; the
text slides up with it, so the line you're typing on stays in sight.

Drag the text to scroll back through what went off the top (500 lines).

A USB keyboard
--------------

Plug a keyboard into the big USB port on the bottom (a wireless one's
receiver works too) and type: the touch keyboard tucks itself away at the
first key. It's a US layout. Arrows, Home, End, Delete, Page Up/Down,
F1-F12, Ctrl, Alt and Caps Lock all work, and held keys repeat. Shift + Page
Up / Page Down scroll back through what went off the top. Unplug it and the
touch keyboard comes back. Keyboards with lights or a built-in hub may want
more power than the port gives.

A USB controller works as the Caanoo's buttons: its buttons by place
(left A Enter, right B Backspace, top X Tab, bottom Y the keyboard), the
D-pad or stick the arrows, Start Ctrl-C, Select Esc.

Buttons
-------

  Stick     arrow keys (command history: up and down)
  A         Enter              B        Backspace
  X         Tab (completes file names and commands)
  Y         the keyboard: away or back
  L / R     a page back / forward through what went off the top
  HELP I    Ctrl-C (stops what's running)
  HELP II   Esc (vi)
  HOME      hold it for a second: quit

What's there
------------

BusyBox 1.38.0's commands (about 400): ls, cd, cp, mv, rm, mkdir, cat, less,
vi, grep, sed, awk, find, diff, xxd, hexdump, bc, df, du, free, top, ps, kill,
dmesg, mount, tar, gzip, unzip, wget and the rest; type busybox for the list.
They're in the app's bin folder, and the shell runs them before the
firmware's own (BusyBox 1.12.4, from 2010). The tools that write the
Caanoo's internal flash are left out on purpose. It runs as root, as
everything on the Caanoo does: rm can delete anything, including the
firmware's own files. Careful.

If bin/busybox isn't there, BENCterm uses the firmware's shell instead.

nano
----

  nano notes.txt      open (or start) a file

The bottom two lines list its keys: ^ is Ctrl. ^O saves (Enter to keep the
name), ^X quits, ^K cuts a line and ^U pastes it, ^F finds, ^G is the help.
On the touch keyboard, Ctrl then a letter; HELP I (Ctrl-C) shows where the
cursor is. The arrows move, and with a USB keyboard so do Home, End and the
page keys.

xxd's usual lines are wider than the screen: xxd -c 8 fits.

The terminal is 53 columns by 20 rows. Colors work; characters outside ASCII
show as "?".
