# BENCO MIDI

A MIDI file player for the Caanoo: `apps/apps/bencomidi/` (with
`apps/apps/bencomidi.ini`); the user guide is `README.txt` there. Songs come
from `midi/` at the SD card's root, extra soundfonts from `midi/soundfonts/`;
`apps/midi/` holds sample songs for that folder (benco-music's, and
`S. Tarr's disco set.mid` from BENCsite's `music/disco-set-01.mid`).

## Files

- `src/midi.c`: the app. Screen, buttons, touchscreen, sound thread, the
  four screens (list, now playing, soundfonts, about), settings, favorites
  (`favorites.cfg` in the app folder: paths under `midi/`; the top of
  `midi/` lists them as a Favorites folder, `in_favs`).
- `src/synth.c`, `src/synth.h`: the synth and the MIDI player. Also built
  into the emulators' Doom player (`apps/emu-src/frontend/build_doom.sh`)
  for its soundfont music: `player_midi` (one live message) and
  `player_set_rate` are for that.
  TinySoundFont for soundfonts, voices, envelopes and channel rules; a
  fixed-point renderer of our own in place of its float one (the Caanoo has
  no FPU; see DESIGN_RULES.md, Native programs).
- `patch_tsf.py`: makes `build/tsf_fx.h` from TinySoundFont's `tsf.h`
  (16-bit samples, fixed-point state in each voice, marks where a voice's
  pitch, gain or pan changes). Every patch must match exactly once.
- `patch_tml.py`: makes `build/tml.h` (found before the original) from
  TinyMidiLoader's `tml.h`, which skips every SysEx message: GS "use for
  rhythm part" (`F0 41 dd 42 12 40 1x 15 vv cs F7`; GS part x: 0 is channel
  10, 1-9 channels 1-9, A-F channels 11-16) becomes a `TML_CAANOO_RHYTHM`
  message, the GS reset and GM System On `TML_CAANOO_RESET`. `src/synth.c`
  keeps a drum flag and the program number of each channel (`Player.drums`,
  `prog`). For the BENCsite cowbell-808 songs (TR-808 cowbells tuned by pitch
  bend on channels 11 and 12; TimGM6mb has the kit as bank 128, 25).
  Not handled: NRPNs, CC 1, reverb and chorus sends, master volume.
- `third_party/TinySoundFont/`: TinySoundFont and TinyMidiLoader, Bernhard
  Schelling, MIT and zlib, cloned from github.com/schellingb/TinySoundFont at
  commit a3621a1 ("Fix for #134 (#135)"), unchanged.
- `tools/art.sh`: the menu icon and banner, and `build/art.h` (the logo and
  S. Tarr for the app). S. Tarr at the keyboard (the user's render,
  `tools/art/starr-keyboard.webp`, cut out of its white background) is on
  the banner, the About and the loading screens; alone (the roster render
  from BENCmag's issue 01, `tools/art/starr-headphones.png`) she is the menu
  icon and the playing screen's sprite, sizes where the keyboard is a smudge.
- `build.sh`: builds `midi.bin` with the emulators' musl toolchain
  (`../emu-src/toolchain/mcc`) and copies the soundfont (TimGM6mb.sf2, from
  benco-music's pretty_midi; the SF3 in benco-music/soundfonts is the same
  font compressed, which this can't load), the launcher script, the guide and
  every license into the app folder.

## Tests

    TMPDIR=<scratch folder> python3 -I tests/test.py

runs the app under qemu-arm-static in a new folder (an SD card root and a
copy of the app): buttons, taps and drags, folders, a broken file, pausing,
sound, soundfonts (a copy loaded and remembered, an SF3 refused, one too big
for memory refused before anything is unloaded), settings. Each run leaves
its screens, sound and log in a numbered subfolder.

`tests/host_render.c` renders a song to raw 16-bit stereo on the PC: with
`synth.c`, or with `-DFLOATREF` through TinySoundFont's own float renderer,
to compare the two. `tools/prof.sh SONG.mid` profiles the synth under qemu.

## On the device (2026-12-12)

Touch worked first time with the user's calibration; the synth averaged
4-19% of the CPU per song (peaks 35%) at 533 MHz; a 56 MB SF2 loaded in
12.8 s. Details in DESIGN_RULES.md (Input; Native programs). `log.txt` keeps
logging the first touch events, every tap and each song's load.
