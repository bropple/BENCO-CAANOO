/* Host test: render a MIDI file to a raw stereo s16 file with the fixed-point
   synth (synth.c), or with TinySoundFont's own float renderer (-DFLOATREF). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#ifdef FLOATREF
#define TSF_IMPLEMENTATION
#include "tsf.h"
#define TML_IMPLEMENTATION
#include "tml.h"
int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    tsf *f = tsf_load_filename(argv[1]);
    tml_message *m = tml_load_filename(argv[2]), *at = m;
    FILE *o = fopen(argv[3], "wb");
    if (!f || !m || !o) return 1;
    tsf_set_output(f, TSF_STEREO_INTERLEAVED, 22050, 0);
    tsf_set_max_voices(f, 64);
    for (int c = 0; c < 16; c++) tsf_channel_set_presetnumber(f, c, 0, c == 9);
    double ms = 0; short buf[128];
    unsigned len; tml_get_info(m, 0, 0, 0, 0, &len);
    while (ms < len + 2000) {
        for (; at && at->time <= ms; at = at->next) switch (at->type) {
            case TML_PROGRAM_CHANGE: tsf_channel_set_presetnumber(f, at->channel, at->program, at->channel == 9); break;
            case TML_NOTE_ON: tsf_channel_note_on(f, at->channel, at->key, at->velocity / 127.0f); break;
            case TML_NOTE_OFF: tsf_channel_note_off(f, at->channel, at->key); break;
            case TML_PITCH_BEND: tsf_channel_set_pitchwheel(f, at->channel, at->pitch_bend); break;
            case TML_CONTROL_CHANGE: tsf_channel_midi_control(f, at->channel, at->control, at->control_value); break;
        }
        ms += 64 * 1000.0 / 22050;
        tsf_render_short(f, buf, 64, 0);
        fwrite(buf, 2, 128, o);
    }
    fclose(o);
    return 0;
}
#else
#include "synth.h"
int main(int argc, char **argv)
{
    char err[128];
    if (argc < 4) return 2;
    tsf *f = synth_load(argv[1], NULL, err, sizeof err);
    if (!f) { fprintf(stderr, "%s\n", err); return 1; }
    Player *p = player_new(f, 22050, 64);
    if (!player_open(p, argv[2], err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
    FILE *o = fopen(argv[3], "wb");
    int16_t buf[2 * 735]; int maxv = 0;
    while (!player_done(p) && player_pos_ms(p) < player_len_ms(p) + 2000) {
        player_render(p, buf, 735, 256);
        fwrite(buf, 2, 2 * 735, o);
        if (player_voices(p) > maxv) maxv = player_voices(p);
    }
    fclose(o);
    fprintf(stderr, "len %u ms, at most %d voices\n", player_len_ms(p), maxv);
    return 0;
}
#endif
