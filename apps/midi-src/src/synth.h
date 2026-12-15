/* BENCO MIDI's synth: TinySoundFont (patched, build/tsf_fx.h) with a fixed-point
 * renderer for the Caanoo, which has no FPU, and TinyMidiLoader for the files.
 * One Player at a time; every call from the one thread that renders. */
#ifndef SYNTH_H
#define SYNTH_H
#include <stddef.h>
#include <stdint.h>

typedef struct tsf tsf;

/* Load a soundfont (.sf2). progress(done, total) is called as it reads (bytes).
   NULL and a message in err if it can't: not there, an SF3 (compressed), out of
   memory. */
tsf *synth_load(const char *path, void (*progress)(long done, long total), char *err, size_t errn);
void synth_free(tsf *f);
int synth_preset_count(tsf *f);

typedef struct Player Player;
Player *player_new(tsf *f, int rate, int max_voices);
void player_free(Player *p);
void player_set_font(Player *p, tsf *f);          /* stops the song's notes */
void player_set_rate(Player *p, int rate);         /* the rate it renders at; notes go on */
/* a MIDI file; 0 if it can't be read */
int player_open(Player *p, const char *path, char *err, size_t errn);
void player_close(Player *p);
int player_loaded(const Player *p);
/* one MIDI message as it arrives (status byte first; no song needed): what a
   song's would do. Render with player_render as usual. */
void player_midi(Player *p, const unsigned char *msg, int len);
/* stereo 16-bit frames; volume 0-256 (256: full); silence when nothing plays */
void player_render(Player *p, int16_t *out, int frames, int volume);
unsigned player_pos_ms(const Player *p);
unsigned player_len_ms(const Player *p);
int player_done(const Player *p);                  /* the song has ended (and rung out) */
void player_seek(Player *p, unsigned ms);
void player_pause(Player *p, int paused);          /* paused: notes released, silence after */
int player_is_paused(const Player *p);
/* 0-255 a channel, from its voices' loudness; names of their instruments */
void player_levels(const Player *p, uint8_t lev[16]);
const char *player_instrument(const Player *p, int channel);
int player_voices(const Player *p);                /* sounding now */
void player_set_limit(Player *p, int n);
unsigned player_channels_used(const Player *p);    /* bit c: the song plays notes on channel c */           /* at most n sound at once (<= max_voices) */

#endif
