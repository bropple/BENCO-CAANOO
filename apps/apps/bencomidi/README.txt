BENCO MIDI
==========

A MIDI player for the Caanoo. It plays General MIDI files through a
soundfont: TimGM6mb comes with it, and you can add your own.

Of the Roland GS messages it follows the ones that make a channel a drum
channel ("use for rhythm part"), and the GS and GM resets; songs that put
drums on channels other than 10 play them as drums. Other GS and XG
messages are skipped, and there's no reverb or chorus.

Where things go (the SD card's root)
------------------------------------

  midi/               your MIDI files (.mid, .midi, .kar); folders are fine
  midi/soundfonts/    more soundfonts (.sf2)

Both folders are made the first time the app runs. The app itself lives in
apps/bencomidi/, with apps/bencomidi.ini next to it.

Buttons
-------

  The list        stick up/down    choose          A     play / open a folder
                  stick left/right a page          B     up a folder
                  Y   now playing  X   soundfonts  HELP I  about
                  HELP II  a favorite or not
  Now playing     A   pause / play                 L / R  previous / next song
                  stick left/right back / ahead 10 seconds
                  stick up/down    volume          Y     what comes next
                  B   the list     X   soundfonts  HELP II  a favorite
  Soundfonts      A   load it      B   back
  Anywhere        HOME  quit

Favorites: HELP II stars a song (on Now Playing, the song playing). Your
favorites are all in Favorites, first in the midi folder's list; playing one
there plays them in turn. HELP II again takes one out. They're kept in
favorites.cfg in the app folder.

A song name too long for Now Playing scrolls across, then back.

USB keyboards and controllers (the big USB port on the bottom) work too:
arrows move, Enter is A (play / open), Backspace B (back), Esc HOME. A
controller's buttons are the Caanoo buttons in the same places (top X,
left A, right B, bottom Y). The emulators' guide has the details, and
the setup for controllers that need it.

What comes next (Y): NEXT (the folder's next song, then stop), REPEAT ALL,
REPEAT ONE, SHUFFLE, STOP.

The touchscreen
---------------

Everything has a button on the screen too. Tap a song to choose it, tap it
again to play it; tap at its right end (where the star goes) to make it a
favorite or not, or tap FAVORITE under the bar on Now Playing; drag the list to scroll it. Tap or drag on the bar under
the song's name to go to that point. A small yellow cross shows where the
screen feels your touch: if it is off from your finger, recalibrate the
screen in the Caanoo's settings (the app uses the same calibration). Use the
stylus or a fingernail: it is a resistive screen, like the DS's.

Soundfonts
----------

Any General MIDI soundfont in SF2 form. The soundfont screen shows each
one's size and how much room there is (about 50 MB with the menu closed); one
too big is shown dim and won't load. SF3 files (compressed with Ogg Vorbis)
don't load: the Caanoo has no FPU and would take minutes to unpack one. Turn
one into an SF2 on a computer (Polyphone opens SF3 and saves SF2).

The chosen soundfont is remembered. A song keeps playing, from the same
point, through the new one.

Voices
------

Up to 64 notes sound at once. If the Caanoo can't keep up, the app plays
fewer (the quietest notes go first): the corner of the playing screen shows
voices sounding/allowed and how busy the CPU is. log.txt in the app folder
has the details.

Credits
-------

The synth is TinySoundFont and TinyMidiLoader, (c) 2017-2023 Bernhard
Schelling (MIT and zlib licenses), based on SFZero, (c) 2012 Steve Folta;
changed for the Caanoo to work in integers. The soundfont is TimGM6mb,
(c) Tim Brechbill, under the GNU General Public License, version 2, as
MuseScore shipped it. The letters are Terminus, (c) Dimitar Zhekov, SIL Open
Font License 1.1. The C library is musl, (c) Rich Felker et al., MIT license.
The full texts are in licenses/.
