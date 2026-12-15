/* BENCO MIDI's synth (see synth.h). TinySoundFont does the soundfont, the
 * voices, envelopes and MIDI channel rules; its per-sample work, all floats,
 * is replaced here by integers: the Caanoo has no FPU, and one soft-float
 * multiply-add takes ~200 ns (DESIGN_RULES.md). Per block of 64 samples the
 * envelope, LFOs, pitch and filter still come from TinySoundFont's float code;
 * per sample: a 32-bit fraction position, linear interpolation, a Q28 biquad
 * low-pass, Q14 gains into a 32-bit mix. Its math functions are replaced by
 * quick ones (exp2 by a polynomial; integer powers by squaring).
 *
 * TinySoundFont and TinyMidiLoader: Bernhard Schelling, MIT and zlib licenses
 * (third_party/TinySoundFont/LICENSE, the head of tml.h); based on SFZero by
 * Steve Folta. Changed for the Caanoo by patch_tsf.py. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- quick math: only what TinySoundFont asks for */
static double fx_exp2(double x)
{
    if (x < -1000) return 0;
    if (x > 1000) return 1e300;
    int i = (int)x;
    if ((double)i > x) i--;
    double y = (x - i - 0.5) * 0.69314718055994531;   /* 2^(f-0.5) = e^y, |y| <= 0.347 */
    double e = 1 + y * (1 + y * (1.0 / 2 + y * (1.0 / 6 + y * (1.0 / 24 + y * (1.0 / 120 + y * (1.0 / 720 + y * (1.0 / 5040)))))));
    e *= 1.41421356237309505;
    union { double d; uint64_t u; } m = {e};
    m.u += (uint64_t)(int64_t)i << 52;                /* times 2^i */
    return m.d;
}
static float fx_exp2f(float x)
{
    if (x < -120) return 0;
    if (x > 120) return 1e36f;
    int i = (int)x;
    if ((float)i > x) i--;
    float y = (x - i - 0.5f) * 0.693147181f;
    float e = 1 + y * (1 + y * (0.5f + y * (1.0f / 6 + y * (1.0f / 24 + y * (1.0f / 120)))));
    e *= 1.414213562f;
    union { float f; uint32_t u; } m = {e};
    m.u += (uint32_t)i << 23;
    return m.f;
}
static float fx_powi(float b, unsigned n)            /* b^n by squaring */
{
    float r = 1;
    while (n) {
        if (n & 1) r *= b;
        b *= b, n >>= 1;
    }
    return r;
}
static double fx_pow(double b, double e)
{
    if (b == 2.0) return fx_exp2(e);
    if (b == 10.0) return fx_exp2(e * 3.32192809488736235);
    return pow(b, e);
}
static float fx_powf(float b, float e)
{
    if (b == 2.0f) return fx_exp2f(e);
    if (b == 10.0f) return fx_exp2f(e * 3.321928095f);
    if (e >= 0 && e <= 4096 && (float)(unsigned)e == e) return fx_powi(b, (unsigned)e);
    return powf(b, e);
}
static double fx_tan(double x)                       /* 0 <= x < pi/2: the filter's */
{
    double x2 = x * x;                                /* Pade 7/6 */
    return x * (135135 - x2 * (17325 - x2 * (378 - x2))) / (135135 - x2 * (62370 - x2 * (3150 - 28 * x2)));
}
#define TSF_POW fx_pow
#define TSF_POWF fx_powf
#define TSF_EXPF expf
#define TSF_LOG log
#define TSF_TAN fx_tan
#define TSF_LOG10 log10
#define TSF_SQRTF sqrtf
#define TSF_SQRT sqrt  /* tsf.h checks this name to keep its own */
#define TSF_RENDER_EFFECTSAMPLEBLOCK 64
#define TSF_IMPLEMENTATION
#define TSF_STATIC
#include "tsf_fx.h"
#define TML_IMPLEMENTATION
#define TML_STATIC
#include "tml.h"

#include "synth.h"

/* ---- the fixed-point voice: tsf_voice_render with integers per sample, and
   as little float work per 64-sample block as can be (each soft-float
   operation is a library call). Its state stays in the voice (struct
   tsf_voice_fx, added by patch_tsf.py): the position as 32.32, the pitch as
   a 32.32 step, the gains as integers; recomputed only when TinySoundFont
   marks the voice dirty (pitch wheel, volume, pan) or starts it (fresh).
   out: stereo int32, in sample units << 7 (Q14 gain, >> 7 per voice). */

/* 2^(i/1200), i = 0..1200, Q30: pitch changes in integers */
static uint32_t exp2_tab[1201];
static void exp2_init(void)
{
    for (int i = 0; i <= 1200; i++) exp2_tab[i] = (uint32_t)(fx_exp2(i / 1200.0) * 1073741824.0 + 0.5);
}
/* r (32.32) times 2^(c16 / 19200): c16 in sixteenths of a cent */
static uint64_t ratio_shift(uint64_t r, int c16)
{
    int oct = 0;
    while (c16 < 0) c16 += 19200, oct--;
    while (c16 >= 19200) c16 -= 19200, oct++;
    int i = c16 >> 4, f = c16 & 15;
    uint32_t m = exp2_tab[i] + (((exp2_tab[i + 1] - exp2_tab[i]) * (uint32_t)f) >> 4);
    uint64_t x = ((r >> 8) * m) >> 22;
    return oct >= 0 ? x << oct : x >> -oct;
}

/* The low-pass: Q28 biquad coefficients by cutoff, one table for each Q (most
   soundfonts use one or two). Every 16 cents from FC_LO up to where TinySoundFont
   turns the filter off (Fc 0.499 of the rate); in between, interpolated. */
#define FC_LO 1500
#define FC_SHIFT 4
#define FC_TABS 8
typedef struct { double qinv; float rate; int hi, n; int32_t (*c)[3]; } FcTab;   /* a0 (a1 = 2 a0), b1, b2 */
static FcTab fctabs[FC_TABS];
static int nfctabs;

static int fctab_find(double qinv, float rate)
{
    for (int i = 0; i < nfctabs; i++)
        if (fctabs[i].qinv == qinv && fctabs[i].rate == rate) return i;
    int k = nfctabs < FC_TABS ? nfctabs++ : FC_TABS - 1;   /* (a ninth Q: the last table is redone) */
    FcTab *t = &fctabs[k];
    free(t->c);
    t->qinv = qinv, t->rate = rate;
    t->hi = (int)(1200.0 * log2(0.499 * rate / 8.176));
    t->n = ((t->hi - FC_LO) >> FC_SHIFT) + 2;
    t->c = malloc(sizeof *t->c * t->n);
    if (!t->c) { t->n = 0; return k; }
    for (int i = 0; i < t->n; i++) {
        double fc = 8.176 * pow(2.0, (FC_LO + (i << FC_SHIFT)) / 1200.0) / rate;
        if (fc > 0.4999) fc = 0.4999;
        double K = tan(3.14159265358979 * fc), KK = K * K, norm = 1 / (1 + K * qinv + KK);
        t->c[i][0] = (int32_t)(KK * norm * 268435456.0);
        t->c[i][1] = (int32_t)(2 * (KK - 1) * norm * 268435456.0);
        t->c[i][2] = (int32_t)((1 - K * qinv + KK) * norm * 268435456.0);
    }
    return k;
}
/* the coefficients at a cutoff in cents; 0 if the filter is off there */
static int fc_coefs(const FcTab *t, int cents, int32_t *a0, int32_t *b1, int32_t *b2)
{
    if (cents >= t->hi || !t->n) return 0;
    if (cents < FC_LO) cents = FC_LO;
    int x = cents - FC_LO, i = x >> FC_SHIFT, f = x & ((1 << FC_SHIFT) - 1);
    const int32_t *p = t->c[i], *q = t->c[i + 1];
    *a0 = p[0] + (((q[0] - p[0]) * f) >> FC_SHIFT);
    *b1 = p[1] + (((q[1] - p[1]) * f) >> FC_SHIFT);
    *b2 = p[2] + (((q[2] - p[2]) * f) >> FC_SHIFT);
    return 1;
}

static uint32_t fbits(float x) { union { float f; uint32_t u; } m = {x}; return m.u; }
/* a level in [0, 1] as Q16, with no float compares (positive floats order as integers) */
static int32_t level_q16(float x)
{
    uint32_t b = fbits(x);
    if (b & 0x80000000u || b == 0) return 0;
    if (b >= 0x3f800000u) return 65536;
    return (int32_t)(x * 65536.0f);
}

/* tsf_voice_envelope_process, with the exponential segments' slope^64 kept */
static void env_process_fx(struct tsf_voice_envelope *e, int n, float rate, unsigned *slope_of, float *slope64)
{
    if (fbits(e->slope)) {
        if (e->segmentIsExponential) {
            if (n == 64) {
                if (*slope_of != fbits(e->slope)) *slope_of = fbits(e->slope), *slope64 = fx_powi(e->slope, 64);
                e->level *= *slope64;
            } else
                e->level *= TSF_POWF(e->slope, (float)n);
        } else
            e->level += e->slope * n;
    }
    if ((e->samplesUntilNextSegment -= n) <= 0) tsf_voice_envelope_nextsegment(e, e->segment, rate);
}

static void tsf_voice_render_fx(tsf *f, struct tsf_voice *v, int32_t *out, int numSamples)
{
    struct tsf_region *region = v->region;
    struct tsf_voice_fx *x = &v->fx;
    const short *input = f->fontSamples;
    float rate = f->outSampleRate;
    TSF_BOOL updateModEnv = (region->modEnvToPitch || region->modEnvToFilterFc);
    TSF_BOOL updateModLFO = (fbits(v->modlfo.delta) && (region->modLfoToPitch || region->modLfoToFilterFc || region->modLfoToVolume));
    TSF_BOOL updateVibLFO = (fbits(v->viblfo.delta) && region->vibLfoToPitch);
    TSF_BOOL isLooping = (v->loopStart < v->loopEnd);
    TSF_BOOL dynamicLowpass = (region->modLfoToFilterFc || region->modEnvToFilterFc);
    TSF_BOOL dynamicPitch = (region->modLfoToPitch || region->modEnvToPitch || region->vibLfoToPitch);
    TSF_BOOL dynamicGain = (region->modLfoToVolume != 0);
    uint32_t loopStart = v->loopStart, loopEnd = v->loopEnd, end = region->end;

    if (x->fresh) {
        x->pos = (uint32_t)v->sourceSamplePosition, x->frac = 0;
        x->fresh = 0, x->dirty = 1;
    }
    if (x->dirty) {
        double r = tsf_timecents2Secsd(v->pitchInputTimecents) * v->pitchOutputFactor;
        x->r0 = (uint64_t)(r * 4294967296.0);
        float g = tsf_decibelsToGain(v->noteGainDB) * 16384.0f;
        float gl = g * v->panFactorLeft, gr = g * v->panFactorRight;
        x->gl = gl >= 65535.0f ? 65535 : (int)gl, x->gr = gr >= 65535.0f ? 65535 : (int)gr;
        x->dirty = 0;
    }
    if (x->fctab < 0 && (v->lowpass.active || dynamicLowpass)) x->fctab = fctab_find(v->lowpass.QInv, rate);
    int32_t a0 = 0, b1 = 0, b2 = 0;
    int filt = 0;
    if (!dynamicLowpass && v->lowpass.active) filt = fc_coefs(&fctabs[x->fctab], region->initialFilterFc, &a0, &b1, &b2);
    int64_t z1 = v->lowpass.fz1, z2 = v->lowpass.fz2;
    uint32_t pos = x->pos, frac = x->frac;
    uint64_t ratio = x->r0;
    int32_t gl0 = x->gl, gr0 = x->gr;

    while (numSamples) {
        int block = numSamples > TSF_RENDER_EFFECTSAMPLEBLOCK ? TSF_RENDER_EFFECTSAMPLEBLOCK : numSamples;
        numSamples -= block;
        if (dynamicLowpass) {
            float fres = region->initialFilterFc + v->modlfo.level * region->modLfoToFilterFc + v->modenv.level * region->modEnvToFilterFc;
            filt = fc_coefs(&fctabs[x->fctab], (int)fres, &a0, &b1, &b2);
        }
        if (dynamicPitch) {
            float c = 0;
            if (region->modLfoToPitch) c += v->modlfo.level * region->modLfoToPitch;
            if (region->vibLfoToPitch) c += v->viblfo.level * region->vibLfoToPitch;
            if (region->modEnvToPitch) c += v->modenv.level * region->modEnvToPitch;
            ratio = ratio_shift(x->r0, (int)(c * 16));
        }
        int32_t lv = level_q16(v->ampenv.level), gl, gr;
        if (dynamicGain) {
            float g = tsf_decibelsToGain(v->noteGainDB + (v->modlfo.level * region->modLfoToVolume * 0.1f)) * 16384.0f;
            float l = g * v->panFactorLeft, r = g * v->panFactorRight;
            gl = l >= 65535.0f ? 65535 : (int)l, gr = r >= 65535.0f ? 65535 : (int)r;
        } else
            gl = gl0, gr = gr0;
        gl = (int32_t)(((int64_t)gl * lv) >> 16), gr = (int32_t)(((int64_t)gr * lv) >> 16);
        env_process_fx(&v->ampenv, block, rate, &x->amp_slope_of, &x->amp_slope64);
        if (updateModEnv) env_process_fx(&v->modenv, block, rate, &x->mod_slope_of, &x->mod_slope64);
        if (updateModLFO) tsf_voice_lfo_process(&v->modlfo, block);
        if (updateVibLFO) tsf_voice_lfo_process(&v->viblfo, block);

        uint32_t step = (uint32_t)(ratio >> 32), stepf = (uint32_t)ratio;
        if (filt) {
            while (block-- && pos < end) {
                uint32_t next = (pos >= loopEnd && isLooping) ? loopStart : pos + 1;
                int32_t s0 = input[pos], s1 = input[next];
                int32_t val = s0 + (((s1 - s0) * (int32_t)(frac >> 17)) >> 15);
                int32_t o = (int32_t)(((int64_t)val * a0 + z1) >> 28);
                z1 = (int64_t)val * (2 * a0) + z2 - (int64_t)o * b1;
                z2 = (int64_t)val * a0 - (int64_t)o * b2;
                val = o > 32767 ? 32767 : o < -32768 ? -32768 : o;
                out[0] += (val * gl) >> 7;
                out[1] += (val * gr) >> 7;
                out += 2;
                uint32_t nf = frac + stepf;
                pos += step + (nf < frac);
                frac = nf;
                if (isLooping && pos > loopEnd) pos -= (loopEnd - loopStart + 1);
            }
        } else {
            while (block-- && pos < end) {
                uint32_t next = (pos >= loopEnd && isLooping) ? loopStart : pos + 1;
                int32_t s0 = input[pos], s1 = input[next];
                int32_t val = s0 + (((s1 - s0) * (int32_t)(frac >> 17)) >> 15);
                out[0] += (val * gl) >> 7;
                out[1] += (val * gr) >> 7;
                out += 2;
                uint32_t nf = frac + stepf;
                pos += step + (nf < frac);
                frac = nf;
                if (isLooping && pos > loopEnd) pos -= (loopEnd - loopStart + 1);
            }
        }
        if (pos >= end || v->ampenv.segment == TSF_SEGMENT_DONE) {
            tsf_voice_kill(v);
            return;
        }
    }
    x->pos = pos, x->frac = frac;
    v->lowpass.fz1 = z1, v->lowpass.fz2 = z2;
}

static int32_t mixbuf[2 * 256];

/* stereo int16 into out; volume Q8 (256 = 1.0) */
static void tsf_render_fx(tsf *f, int16_t *out, int frames, int volume)
{
    while (frames > 0) {
        int n = frames > 256 ? 256 : frames;
        memset(mixbuf, 0, sizeof mixbuf[0] * 2 * n);
        for (struct tsf_voice *v = f->voices, *e = v + f->voiceNum; v != e; v++)
            if (v->playingPreset != -1) tsf_voice_render_fx(f, v, mixbuf, n);
        for (int i = 0; i < 2 * n; i++) {
            int32_t s = ((mixbuf[i] >> 7) * volume) >> 8;
            /* a soft knee above 3/4: peaks to 7/4 of full scale round off instead of clipping */
            if (s > 24576) s = 24576 + ((s - 24576) >> 2);
            else if (s < -24576) s = -24576 - ((-24576 - s) >> 2);
            out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        out += 2 * n, frames -= n;
    }
}

/* ---- loading */
struct ld { FILE *fp; long done, total; void (*progress)(long, long); };
static int ld_read(void *d, void *p, unsigned int n)
{
    struct ld *l = d;
    size_t got = 0;
    while (got < n) {                                 /* in 256 KB pieces: the bar moves */
        size_t k = n - got > 262144 ? 262144 : n - got;
        size_t r = fread((char *)p + got, 1, k, l->fp);
        got += r, l->done += (long)r;
        if (l->progress) l->progress(l->done, l->total);
        if (r < k) break;
    }
    return got == n;
}
static int ld_skip(void *d, unsigned int n)
{
    struct ld *l = d;
    l->done += n;
    return !fseek(l->fp, n, SEEK_CUR);
}

tsf *synth_load(const char *path, void (*progress)(long, long), char *err, size_t errn)
{
    if (!exp2_tab[0]) exp2_init();
    FILE *fp = fopen(path, "rb");
    if (!fp) { snprintf(err, errn, "Can't open it"); return NULL; }
    /* SF3 (samples compressed with Ogg Vorbis): its version says 3. Not here:
       decoding without an FPU takes too long, and read as SF2 it is noise. */
    unsigned char h[4096];
    size_t hn = fread(h, 1, sizeof h, fp);
    for (size_t i = 12; i + 10 <= hn; i++)
        if (!memcmp(h + i, "ifil", 4)) {
            if (h[i + 8] >= 3) { fclose(fp); snprintf(err, errn, "SF3 (compressed): make it an SF2"); return NULL; }
            break;
        }
    if (hn < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "sfbk", 4)) { fclose(fp); snprintf(err, errn, "Not a soundfont"); return NULL; }
    fseek(fp, 0, SEEK_END);
    struct ld l = {fp, 0, ftell(fp), progress};
    fseek(fp, 0, SEEK_SET);
    struct tsf_stream st = {&l, ld_read, ld_skip};
    tsf *f = tsf_load(&st);
    fclose(fp);
    if (!f) snprintf(err, errn, "Not enough memory, or a broken file");
    return f;
}
void synth_free(tsf *f) { tsf_close(f); }
int synth_preset_count(tsf *f) { return tsf_get_presetcount(f); }

/* ---- playing a MIDI file */
struct Player {
    tsf *f;
    tml_message *song, *at;      /* the first message; the next to play */
    unsigned len_ms, rate, max_voices;
    int limit;                   /* voices allowed to sound (the quietest go first) */
    unsigned used;               /* channels the song plays notes on (bits) */
    unsigned drums;              /* drum channels (bits): 10, and any a GS message makes one */
    unsigned char prog[16];      /* each channel's program number */
    double ms;                   /* where the song is */
    int paused, ended;
    char inst[16][24];
};

static void reset_channels(Player *p)
{
    tsf_reset(p->f);                                  /* voices end quickly; channels to defaults */
    p->drums = 1u << 9;
    for (int c = 0; c < 16; c++) p->prog[c] = 0, tsf_channel_set_presetnumber(p->f, c, 0, c == 9);
}

static void do_message(Player *p, const tml_message *m, int sound)
{
    tsf *f = p->f;
    switch (m->type) {
    case TML_PROGRAM_CHANGE:
        p->prog[m->channel & 15] = (unsigned char)m->program;
        tsf_channel_set_presetnumber(f, m->channel, m->program, p->drums >> m->channel & 1);
        break;
    case TML_CAANOO_RHYTHM:                           /* GS "use for rhythm part" (patch_tml.py) */
        if (m->key) p->drums |= 1u << m->channel;
        else p->drums &= ~(1u << m->channel);
        tsf_channel_set_presetnumber(f, m->channel, p->prog[m->channel], p->drums >> m->channel & 1);
        break;
    case TML_CAANOO_RESET:                            /* GS reset, GM System On */
        p->drums = 1u << 9;
        for (int c = 0; c < 16; c++) {
            p->prog[c] = 0;
            tsf_channel_set_bank(f, c, 0);
            tsf_channel_set_presetnumber(f, c, 0, c == 9);
        }
        break;
    case TML_NOTE_ON: if (sound) tsf_channel_note_on(f, m->channel, m->key, m->velocity / 127.0f); break;
    case TML_NOTE_OFF: if (sound) tsf_channel_note_off(f, m->channel, m->key); break;
    case TML_PITCH_BEND: tsf_channel_set_pitchwheel(f, m->channel, m->pitch_bend); break;
    case TML_CONTROL_CHANGE: tsf_channel_midi_control(f, m->channel, m->control, m->control_value); break;
    }
}

/* one MIDI message as it arrives, no song (the Doom player's music, 2026-12-13):
   note off and on (on at velocity 0 is off), control change, program change,
   pitch bend; others are ignored */
void player_midi(Player *p, const unsigned char *b, int len)
{
    if (!p->f || len < 2) return;
    tml_message m;
    memset(&m, 0, sizeof m);
    m.type = b[0] & 0xF0, m.channel = b[0] & 0x0F;
    switch (m.type) {
    case TML_NOTE_ON: case TML_NOTE_OFF:
        if (len < 3) return;
        m.key = (char)(b[1] & 0x7F), m.velocity = (char)(b[2] & 0x7F);
        if (m.type == TML_NOTE_ON && !m.velocity) m.type = TML_NOTE_OFF;
        break;
    case TML_CONTROL_CHANGE:
        if (len < 3) return;
        m.control = (char)(b[1] & 0x7F), m.control_value = (char)(b[2] & 0x7F);
        break;
    case TML_PROGRAM_CHANGE: m.program = (char)(b[1] & 0x7F); break;
    case TML_PITCH_BEND:
        if (len < 3) return;
        m.pitch_bend = (unsigned short)((b[1] & 0x7F) | (b[2] & 0x7F) << 7);
        break;
    default: return;
    }
    do_message(p, &m, 1);
}

Player *player_new(tsf *f, int rate, int max_voices)
{
    Player *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->rate = (unsigned)rate, p->max_voices = (unsigned)max_voices, p->limit = max_voices;
    player_set_font(p, f);
    return p;
}
void player_set_font(Player *p, tsf *f)
{
    p->f = f;
    if (!f) return;
    tsf_set_output(f, TSF_STEREO_INTERLEAVED, (int)p->rate, 0);
    tsf_set_max_voices(f, (int)p->max_voices);       /* all made now: none made while playing */
    reset_channels(p);
    if (p->song) player_seek(p, (unsigned)p->ms);     /* the song's instruments again */
}
void player_free(Player *p) { if (p) player_close(p), free(p); }
void player_set_rate(Player *p, int rate)
{
    p->rate = (unsigned)rate;
    if (p->f) tsf_set_output(p->f, TSF_STEREO_INTERLEAVED, rate, 0);
}

int player_open(Player *p, const char *path, char *err, size_t errn)
{
    player_close(p);
    p->song = tml_load_filename(path);
    if (!p->song) { snprintf(err, errn, "Not a MIDI file it can read"); return 0; }
    unsigned len = 0;
    tml_get_info(p->song, NULL, NULL, NULL, NULL, &len);
    p->len_ms = len;
    p->used = 0;
    for (tml_message *m = p->song; m; m = m->next)
        if (m->type == TML_NOTE_ON && m->channel < 16) p->used |= 1u << m->channel;
    p->at = p->song, p->ms = 0, p->ended = 0, p->paused = 0;
    if (p->f) reset_channels(p);
    return 1;
}
void player_close(Player *p)
{
    if (p->f) reset_channels(p);
    tml_free(p->song);
    p->song = p->at = NULL;
    p->len_ms = 0, p->ms = 0, p->ended = 0;
}
int player_loaded(const Player *p) { return p->song != NULL; }

void player_set_limit(Player *p, int n) { p->limit = n < 1 ? 1 : n; }

/* past the limit: the quietest voices end at once */
static void enforce_limit(Player *p)
{
    tsf *f = p->f;
    for (;;) {
        int n = 0;
        struct tsf_voice *q = NULL;
        for (struct tsf_voice *v = f->voices, *e = v + f->voiceNum; v != e; v++)
            if (v->playingPreset != -1) {
                n++;
                if (!q || v->ampenv.level < q->ampenv.level) q = v;
            }
        if (n <= p->limit || !q) return;
        tsf_voice_kill(q);
    }
}

void player_render(Player *p, int16_t *out, int frames, int volume)
{
    if (!p->f) { memset(out, 0, (size_t)frames * 4); return; }
    const double block_ms = 64.0 * 1000.0 / p->rate;
    while (frames > 0) {
        int n = frames > 64 ? 64 : frames;
        if (p->song && !p->paused && !p->ended) {
            for (; p->at && p->at->time <= p->ms; p->at = p->at->next) do_message(p, p->at, 1);
            p->ms += block_ms * n / 64;
            if (!p->at && tsf_active_voice_count(p->f) == 0) p->ended = 1;
        }
        if (p->limit < (int)p->max_voices) enforce_limit(p);
        tsf_render_fx(p->f, out, n, volume);
        out += 2 * n, frames -= n;
    }
}

unsigned player_pos_ms(const Player *p) { return p->ms > p->len_ms ? p->len_ms : (unsigned)p->ms; }
unsigned player_len_ms(const Player *p) { return p->len_ms; }
int player_done(const Player *p) { return p->ended; }

void player_seek(Player *p, unsigned ms)
{
    if (!p->song || !p->f) return;
    reset_channels(p);
    /* everything but the notes up to there: instruments, controllers, bends */
    for (p->at = p->song; p->at && p->at->time < ms; p->at = p->at->next) do_message(p, p->at, 0);
    p->ms = ms, p->ended = 0;
}

void player_pause(Player *p, int paused)
{
    if (paused && !p->paused && p->f) tsf_note_off_all(p->f);
    p->paused = paused;
}

int player_is_paused(const Player *p) { return p->paused; }

void player_levels(const Player *p, uint8_t lev[16])
{
    float sum[16] = {0};
    memset(lev, 0, 16);
    if (!p->f) return;
    for (struct tsf_voice *v = p->f->voices, *e = v + p->f->voiceNum; v != e; v++)
        if (v->playingPreset != -1 && v->playingChannel >= 0 && v->playingChannel < 16)
            sum[v->playingChannel] += v->ampenv.level * tsf_decibelsToGain(v->noteGainDB);
    for (int c = 0; c < 16; c++) {
        float x = sum[c] * 400.0f;                     /* a loud note ~0.5: a full bar */
        lev[c] = x >= 255 ? 255 : (uint8_t)x;
    }
}

const char *player_instrument(const Player *p, int c)
{
    if (!p->f || c < 0 || c > 15) return "";
    int i = tsf_channel_get_preset_index(p->f, c);
    const char *n = i >= 0 ? tsf_get_presetname(p->f, i) : NULL;
    return n ? n : "";
}

unsigned player_channels_used(const Player *p) { return p->song ? p->used : 0; }
int player_voices(const Player *p) { return p->f ? tsf_active_voice_count(p->f) : 0; }
