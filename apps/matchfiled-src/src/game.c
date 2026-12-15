/* BENCO: MATCH FILED, for the GPH Caanoo.
 *
 * A port of original/benco-match-filed.html. The game logic keeps the
 * original's numbers and its 260 x 310 playfield coordinates; only drawing
 * scales them (by 240/310) to fit the Caanoo's 320 x 240 screen, with the
 * score and roster panel at the right instead of beside the canvas.
 */
#include "rt.h"
#include "plat.h"
#include "font.h"

/* ================================================================ drawing */
static u32 scr[SCR_W * SCR_H];          /* 0x00RRGGBB */

#define S_SCALE (240.0f / 310.0f)        /* playfield coordinates -> screen */
#define PF_W 201                         /* playfield width on screen */
#define PANEL_X 206

static inline u32 rgb(int r, int g, int b) { return (u32)r << 16 | (u32)g << 8 | (u32)b; }

static inline void blend_px(int x, int y, u32 c, int a)    /* a: 0..256 */
{
    if ((unsigned)x >= SCR_W || (unsigned)y >= SCR_H || a <= 0) return;
    u32 *p = &scr[y * SCR_W + x];
    if (a >= 256) {
        *p = c;
        return;
    }
    u32 d = *p;
    u32 rb = ((c & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8;
    u32 g = ((c & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8;
    *p = (rb & 0xff00ff) | (g & 0x00ff00);
}

static void fill_rect(int x, int y, int w, int h, u32 c, int a)
{
    int x0 = maxi(x, 0), y0 = maxi(y, 0), x1 = mini(x + w, SCR_W), y1 = mini(y + h, SCR_H);
    if (a >= 256) {
        for (int yy = y0; yy < y1; yy++) {
            u32 *p = &scr[yy * SCR_W + x0];
            for (int xx = x0; xx < x1; xx++) *p++ = c;
        }
        return;
    }
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) blend_px(xx, yy, c, a);
}

/* rectangle given in playfield coordinates, edges rounded like a canvas fill */
static void pf_rect(float x, float y, float w, float h, u32 c, int a)
{
    int x0 = (int)roundf_(x * S_SCALE), y0 = (int)roundf_(y * S_SCALE);
    int x1 = (int)roundf_((x + w) * S_SCALE), y1 = (int)roundf_((y + h) * S_SCALE);
    x1 = mini(x1, PF_W);
    fill_rect(x0, y0, x1 - x0, y1 - y0, c, a);
}

/* line of a given width (screen pixels), no anti-aliasing. Stepped in 16.16
   fixed point: the Caanoo has no FPU, and a float per pixel made the dashed
   danger line alone cost half a frame. */
static void draw_line(float x0, float y0, float x1, float y1, float width, u32 c, int a)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = maxf(fabsf_(dx), fabsf_(dy));
    int steps = (int)ceilf_(len);
    if (steps < 1) steps = 1;
    int fx = (int)(x0 * 65536), fy = (int)(y0 * 65536);
    int sx = (int)(dx * 65536) / steps, sy = (int)(dy * 65536) / steps;
    int thick = width >= 1.5f ? 2 : 1;
    int lastx = 0x7fffffff, lasty = 0x7fffffff;
    for (int i = 0; i <= steps; i++, fx += sx, fy += sy) {
        int x = fx >> 16, y = fy >> 16;
        if (x == lastx && y == lasty) continue;
        lastx = x, lasty = y;
        blend_px(x, y, c, a);
        if (thick == 2) {
            blend_px(x + 1, y, c, a);
            blend_px(x, y + 1, c, a);
            blend_px(x + 1, y + 1, c, a);
        }
    }
}

static void dashed_line(float x0, float y0, float x1, float y1, float on, float off, u32 c, int a)
{
    float dx = x1 - x0, dy = y1 - y0, len = hypotf_(dx, dy);
    if (len <= 0) return;
    float ux = dx / len, uy = dy / len;
    for (float d = 0; d < len; d += on + off) {
        float e = minf(d + on, len) - 1;     /* the line covers its end pixel too */
        if (e < d) e = d;
        draw_line(x0 + ux * d, y0 + uy * d, x0 + ux * e, y0 + uy * e, 1.0f, c, a);
    }
}

static void fill_disc(float cx, float cy, float r, u32 c, int a)
{
    for (int y = (int)floorf_(cy - r); y <= (int)ceilf_(cy + r); y++)
        for (int x = (int)floorf_(cx - r); x <= (int)ceilf_(cx + r); x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            if (dx * dx + dy * dy <= r * r) blend_px(x, y, c, a);
        }
}

/* ---- text ---- */
typedef struct { const u8 *bits; int w, h; } Font;
static const Font F12 = {&font12_bits[0][0], FONT12_W, FONT12_H};
static const Font F16 = {&font16_bits[0][0], FONT16_W, FONT16_H};

static int text_w(const Font *f, const char *s) { return (int)strlen(s) * f->w; }

static void draw_text(const Font *f, int x, int y, const char *s, u32 c, int a)
{
    for (; *s; s++, x += f->w) {
        int ch = (u8)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const u8 *g = f->bits + (ch - 32) * f->h;
        for (int r = 0; r < f->h; r++)
            for (int b = 0; b < f->w; b++)
                if (g[r] >> b & 1) blend_px(x + b, y + r, c, a);
    }
}

static void text_center(const Font *f, int cx, int y, const char *s, u32 c, int a)
{
    draw_text(f, cx - text_w(f, s) / 2, y, s, c, a);
}

static void text_right(const Font *f, int rx, int y, const char *s, u32 c, int a)
{
    draw_text(f, rx - text_w(f, s), y, s, c, a);
}

/* ================================================================ sprites
 * Pieces are drawn once per (type, size) into a small RGBA picture and
 * copied from then on, as the original does with its offscreen canvases.
 * Shapes are rasterised with 4x4 supersampling: a 1 px outline in the edge
 * colour, the body in the fill colour.
 */
enum { EMPTY = 0, T_TRIY = 1, T_OVAL, T_HEX, T_GON, T_GLOB, T_CROSS, T_STAR, T_WALL, T_INERT, T_BOMB };
#define NTYPES 7

static const u32 TYPE_FILL[NTYPES + 1] = {0, 0x78b946, 0xc1443a, 0xd97a2b, 0x3d7dbf, 0x2c4a7c, 0x7a4fb5, 0xeecb2e};
static const u32 TYPE_EDGE[NTYPES + 1] = {0, 0x3f5c28, 0x7a281f, 0x8a4d18, 0x254d75, 0x16283f, 0x452766, 0xa3861a};
static const char *TYPE_NAME[NTYPES + 1] = {"", "R. Triy", "O. Val", "H. Hex", "P. Gon", "G. Lobe", "C. Ross", "S. Tarr"};

#define SPR_MAX 44
typedef struct {
    int key, size;
    u32 px[SPR_MAX * SPR_MAX];      /* RGB */
    u8 al[SPR_MAX * SPR_MAX];       /* coverage 0..255 */
} Sprite;
#define NSPRITES 80
static Sprite sprites[NSPRITES];
static int nsprites;

typedef struct { int kind; int n; float p[24]; } Shape;   /* kind 0 polygon, 1 ellipse */

static int inside(const Shape *s, float x, float y)
{
    if (s->kind == 1) {
        float dx = (x - s->p[0]) / s->p[2], dy = (y - s->p[1]) / s->p[3];
        return dx * dx + dy * dy <= 1.0f;
    }
    int in = 0;
    for (int i = 0, j = s->n - 1; i < s->n; j = i++) {
        float xi = s->p[2 * i], yi = s->p[2 * i + 1], xj = s->p[2 * j], yj = s->p[2 * j + 1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

/* paint "source over" into a sprite pixel with coverage cov (0..1) */
static void spr_put(Sprite *sp, int i, u32 c, float cov)
{
    if (cov <= 0) return;
    int a = (int)(cov * 255 + 0.5f);
    if (a > 255) a = 255;
    int da = sp->al[i];
    int keep = da * (255 - a) / 255;          /* how much of what was there shows */
    int oa = a + keep;
    if (oa == 0) return;
    u32 d = sp->px[i];
    int r = ((c >> 16 & 255) * a + (d >> 16 & 255) * keep) / oa;
    int g = ((c >> 8 & 255) * a + (d >> 8 & 255) * keep) / oa;
    int b = ((c & 255) * a + (d & 255) * keep) / oa;
    sp->px[i] = rgb(r, g, b);
    sp->al[i] = (u8)oa;
}

/* fill (fillc) and 1 px stroke (edgec) of a shape. The shape is sampled once
   on a 4x4-per-pixel grid; a sample is on the stroke when the sample half a
   pixel (2 samples) away in any direction is on the other side of the edge. */
#define SS 4
#define MARGIN 2
static u8 ss_mask[(SPR_MAX * SS + 2 * MARGIN) * (SPR_MAX * SS + 2 * MARGIN)];

static void spr_shape(Sprite *sp, const Shape *s, u32 fillc, u32 edgec, int has_fill)
{
    int n = sp->size, m = n * SS + 2 * MARGIN;
    for (int j = 0; j < m; j++)
        for (int i = 0; i < m; i++)
            ss_mask[j * m + i] = inside(s, (i - MARGIN + 0.5f) / SS, (j - MARGIN + 0.5f) / SS);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int f = 0, e = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    int i = x * SS + sx + MARGIN, j = y * SS + sy + MARGIN;
                    const u8 *q = &ss_mask[j * m + i];
                    int in = *q;
                    if (in != q[MARGIN] || in != q[-MARGIN] || in != q[MARGIN * m] || in != q[-MARGIN * m]) e++;
                    else if (in) f++;
                }
            if (has_fill && f) spr_put(sp, y * n + x, fillc, f / 16.0f);
            if (e) spr_put(sp, y * n + x, edgec, e / 16.0f);
        }
}

static void spr_rect_int(Sprite *sp, int x, int y, int w, int h, u32 c)
{
    for (int yy = maxi(y, 0); yy < mini(y + h, sp->size); yy++)
        for (int xx = maxi(x, 0); xx < mini(x + w, sp->size); xx++) spr_put(sp, yy * sp->size + xx, c, 1);
}

static void spr_line(Sprite *sp, float x0, float y0, float x1, float y1, u32 c)
{
    int n = sp->size;
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int hit = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float px = x + (sx + 0.5f) / 4 - x0, py = y + (sy + 0.5f) / 4 - y0;
                    float t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    float ex = px - t * dx, ey = py - t * dy;
                    if (ex * ex + ey * ey <= 0.25f) hit++;
                }
            if (hit) spr_put(sp, y * n + x, c, hit / 16.0f);
        }
}

static void poly(Shape *s, int n) { s->kind = 0; s->n = n; }
static void ellipse(Shape *s, float cx, float cy, float rx, float ry)
{
    s->kind = 1;
    s->p[0] = cx, s->p[1] = cy, s->p[2] = rx, s->p[3] = ry;
}

static void spr_visor(Sprite *sp, float cx, float cy, float r)
{
    float vy = cy + r * 0.12f;
    spr_rect_int(sp, (int)roundf_(cx - r * 0.55f), (int)roundf_(vy - r * 0.17f), (int)roundf_(r * 1.1f),
                 (int)roundf_(r * 0.34f), 0x9a9d94);
    spr_rect_int(sp, (int)roundf_(cx - r * 0.35f), (int)roundf_(vy - r * 0.08f), (int)roundf_(r * 0.7f),
                 (int)roundf_(r * 0.16f), 0xd84a3a);
}

static void build_sprite(Sprite *sp, int id, float r)
{
    /* the bomb's fuse and spark reach above the piece: give it more room */
    int size = (int)ceilf_(r * (id == T_BOMB ? 3.2f : 2.3f));
    if (size > SPR_MAX) size = SPR_MAX;
    sp->size = size;
    memset(sp->al, 0, sizeof sp->al);
    float cx = size / 2.0f, cy = size / 2.0f;
    Shape s;
    if (id == T_WALL) {
        float w = r * 1.9f, h = r * 1.3f, xl = cx - w / 2, top = cy - h / 2;
        float period = 5 * S_SCALE, stripe = 2 * S_SCALE;   /* the original's 5 px pitch, 2 px stripes */
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                int body = 0, amber = 0;
                for (int sy = 0; sy < 4; sy++)
                    for (int sx = 0; sx < 4; sx++) {
                        float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
                        if (px < xl || px > xl + w || py < top || py > top + h) continue;
                        float u = px - xl;
                        if (u - floorf_(u / period) * period < stripe) amber++;
                        else body++;
                    }
                if (body) spr_put(sp, y * size + x, 0x2c2c28, body / 16.0f);
                if (amber) spr_put(sp, y * size + x, 0xe8b23d, amber / 16.0f);
            }
        float q[8] = {xl, top, xl + w, top, xl + w, top + h, xl, top + h};
        memcpy(s.p, q, sizeof q);
        poly(&s, 4);
        spr_shape(sp, &s, 0, 0x111111, 0);
        return;
    }
    if (id == T_INERT) {
        float k = r * 0.85f;
        float q[8] = {cx - k, cy - k, cx + k, cy - k, cx + k, cy + k, cx - k, cy + k};
        memcpy(s.p, q, sizeof q);
        poly(&s, 4);
        spr_shape(sp, &s, 0x6b6b62, 0x3a3a34, 1);
        spr_line(sp, cx - k * 0.6f, cy - k * 0.6f, cx + k * 0.5f, cy + k * 0.7f, 0x3a3a34);
        spr_line(sp, cx + k * 0.6f, cy - k * 0.5f, cx - k * 0.5f, cy + k * 0.6f, 0x3a3a34);
        return;
    }
    if (id == T_BOMB) {
        ellipse(&s, cx, cy, r * 0.85f, r * 0.85f);
        spr_shape(sp, &s, 0x1a1a1a, 0x000000, 1);
        spr_line(sp, cx, cy - r * 0.85f, cx + r * 0.3f, cy - r * 1.3f, 0x8a6a1a);
        ellipse(&s, cx + r * 0.3f, cy - r * 1.3f, r * 0.18f, r * 0.18f);
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                int f = 0;
                for (int sy = 0; sy < 4; sy++)
                    for (int sx = 0; sx < 4; sx++) f += inside(&s, x + (sx + 0.5f) / 4, y + (sy + 0.5f) / 4);
                if (f) spr_put(sp, y * size + x, 0xf4cf4a, f / 16.0f);
            }
        spr_visor(sp, cx, cy, r);
        return;
    }
    switch (id) {
    case T_TRIY: {
        float q[6] = {cx, cy - r, cx + r * 0.95f, cy + r * 0.8f, cx - r * 0.95f, cy + r * 0.8f};
        memcpy(s.p, q, sizeof q);
        poly(&s, 3);
        break;
    }
    case T_OVAL: ellipse(&s, cx, cy, r * 0.95f, r * 0.72f); break;
    case T_HEX: {
        float k = r * 0.82f;
        float q[8] = {cx - k, cy - k, cx + k, cy - k, cx + k, cy + k, cx - k, cy + k};
        memcpy(s.p, q, sizeof q);
        poly(&s, 4);
        break;
    }
    case T_GON:
        for (int i = 0; i < 5; i++) {
            float a = -PI_F / 2 + i * (2 * PI_F / 5);
            s.p[2 * i] = cx + r * cosf_(a);
            s.p[2 * i + 1] = cy + r * sinf_(a);
        }
        poly(&s, 5);
        break;
    case T_GLOB: ellipse(&s, cx, cy, r * 0.88f, r * 0.88f); break;
    case T_CROSS: {
        float k = r * 0.38f, e = r * 0.92f;
        float q[24] = {cx - k, cy - e, cx + k, cy - e, cx + k, cy - k, cx + e, cy - k, cx + e, cy + k, cx + k, cy + k,
                       cx + k, cy + e, cx - k, cy + e, cx - k, cy + k, cx - e, cy + k, cx - e, cy - k, cx - k, cy - k};
        memcpy(s.p, q, sizeof q);
        poly(&s, 12);
        break;
    }
    case T_STAR:
        for (int i = 0; i < 10; i++) {
            float a = -PI_F / 2 + i * (PI_F / 5), rad = (i % 2 == 0) ? r * 0.95f : r * 0.4f;
            s.p[2 * i] = cx + rad * cosf_(a);
            s.p[2 * i + 1] = cy + rad * sinf_(a);
        }
        poly(&s, 10);
        break;
    default: return;
    }
    spr_shape(sp, &s, TYPE_FILL[id], TYPE_EDGE[id], 1);
    spr_visor(sp, cx, cy, r);
}

static Sprite *get_sprite(int id, float r)
{
    int key = id * 100000 + (int)roundf_(r * 10);
    for (int i = 0; i < nsprites; i++)
        if (sprites[i].key == key) return &sprites[i];
    if (nsprites == NSPRITES) nsprites = 0;   /* full: start over (only after many level sizes) */
    Sprite *sp = &sprites[nsprites++];
    sp->key = key;
    build_sprite(sp, id, r);
    return sp;
}

/* pieces stay inside the playfield, except the roster icons in the panel */
static int clip_right = PF_W;

/* draw a piece centred on a screen point, radius in screen pixels */
static void draw_piece_scr(int id, float cx, float cy, float r)
{
    if (id == EMPTY) return;
    Sprite *sp = get_sprite(id, r);
    int n = sp->size;
    int x0 = (int)roundf_(cx - n / 2.0f), y0 = (int)roundf_(cy - n / 2.0f);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int a = sp->al[y * n + x];
            if (a && x0 + x < clip_right) blend_px(x0 + x, y0 + y, sp->px[y * n + x], a + (a >> 7));
        }
}

/* same, rotated by angle (falling pieces spin) */
static void draw_piece_rot(int id, float cx, float cy, float r, float angle)
{
    Sprite *sp = get_sprite(id, r);
    int n = sp->size;
    float c = cosf_(angle), s = sinf_(angle), h = n / 2.0f, reach = n * 0.72f;
    /* no FPU on the Caanoo: step the sprite coordinates in 16.16 fixed point */
    int ic = (int)(c * 65536), is = (int)(s * 65536);
    int xa = (int)floorf_(cx - reach), xb = (int)ceilf_(cx + reach);
    if (xb >= PF_W) xb = PF_W - 1;
    for (int y = (int)floorf_(cy - reach); y <= (int)ceilf_(cy + reach); y++) {
        float dx = xa + 0.5f - cx, dy = y + 0.5f - cy;
        int u = (int)((c * dx + s * dy + h) * 65536), v = (int)((-s * dx + c * dy + h) * 65536);
        for (int x = xa; x <= xb; x++, u += ic, v -= is) {
            int iu = u >> 16, iv = v >> 16;
            if (u < 0 || v < 0 || iu >= n || iv >= n) continue;
            int a = sp->al[iv * n + iu];
            if (a) blend_px(x, y, sp->px[iv * n + iu], a + (a >> 7));
        }
    }
}

/* playfield coordinates to screen */
static void draw_piece(int id, float x, float y, float r) { draw_piece_scr(id, x * S_SCALE, y * S_SCALE, r * S_SCALE); }

/* ================================================================ sound
 * The original's Web Audio beeps (square waves with an exponential fade) and
 * filtered noise bursts, mixed in software.
 */
typedef struct {
    int kind;               /* 1 square, 2 noise */
    long long start;        /* sample number it starts on */
    int len;
    float gain, decay, phase, step, lp, y1, y2;
} Voice;
#define NVOICES 48
static Voice voices[NVOICES];
static long long audio_pos;      /* samples generated so far */
static u32 noise_state = 0x12345;
#define MASTER 1.6f

static Voice *new_voice(float delay, float dur, float vol)
{
    if (!audio_rate) return NULL;
    Voice *v = NULL;
    for (int i = 0; i < NVOICES; i++)
        if (!voices[i].kind) { v = &voices[i]; break; }
    if (!v) return NULL;
    v->start = audio_pos + (long long)(delay * audio_rate);
    v->len = (int)(dur * audio_rate);
    v->gain = vol;
    /* exponentialRampToValueAtTime(0.0001, t0 + duration) */
    v->decay = expf_(logf_(0.0001f / vol) / (dur * audio_rate));
    v->phase = 0;
    return v;
}

static void beep(float freq, float dur, float vol, float delay)
{
    Voice *v = new_voice(delay, dur, vol);
    if (!v) return;
    v->kind = 1;
    v->step = freq / audio_rate;
}

static void noise_burst(float dur, float vol, float delay, float filter_freq)
{
    Voice *v = new_voice(delay, dur, vol);
    if (!v) return;
    v->kind = 2;
    v->lp = 1 - expf_(-2 * PI_F * filter_freq / audio_rate);
    v->y1 = v->y2 = 0;
}

static void audio_gen(s16 *out, int n)
{
    for (int i = 0; i < n; i++) {
        long long t = audio_pos + i;
        float sum = 0;
        for (int k = 0; k < NVOICES; k++) {
            Voice *v = &voices[k];
            if (!v->kind || t < v->start) continue;
            if (t >= v->start + v->len) { v->kind = 0; continue; }
            float s;
            if (v->kind == 1) {
                s = v->phase < 0.5f ? 1.0f : -1.0f;
                v->phase += v->step;
                if (v->phase >= 1) v->phase -= 1;
            } else {
                noise_state ^= noise_state << 13;
                noise_state ^= noise_state >> 17;
                noise_state ^= noise_state << 5;
                float x = (float)(s32)noise_state / 2147483648.0f;
                v->y1 += v->lp * (x - v->y1);
                v->y2 += v->lp * (v->y1 - v->y2);
                s = v->y2 * 1.6f;
            }
            sum += s * v->gain;
            v->gain *= v->decay;
        }
        sum *= MASTER;
        if (sum > 1) sum = 1;
        if (sum < -1) sum = -1;
        out[i] = (s16)(sum * 32000);
    }
    audio_pos += n;
}

static void sfx_shoot(void) { beep(500, 0.05f, 0.06f, 0); }
static void sfx_land(void) { beep(300, 0.04f, 0.04f, 0); }
static void sfx_wall_thud(void) { beep(160, 0.05f, 0.05f, 0); beep(100, 0.06f, 0.04f, 0.01f); }
static void sfx_match(int n)
{
    for (int i = 0; i < mini(n, 6); i++) beep(520 + i * 90, 0.07f, 0.06f, i * 0.045f);
}
static void sfx_drop(int n)
{
    for (int i = 0; i < mini(n, 8); i++) beep(300 - i * 18, 0.05f, 0.05f, i * 0.03f);
}
static void sfx_row_add(void) { beep(90, 0.18f, 0.08f, 0); }
static void sfx_start(void) { beep(660, 0.07f, 0.06f, 0); }
static void sfx_level_clear(void)
{
    beep(520, 0.07f, 0.07f, 0);
    beep(660, 0.07f, 0.07f, 0.08f);
    beep(880, 0.10f, 0.07f, 0.16f);
}
static void sfx_game_over(void)
{
    beep(220, 0.14f, 0.08f, 0);
    beep(160, 0.16f, 0.08f, 0.13f);
    beep(110, 0.20f, 0.08f, 0.28f);
}
static void sfx_bomb(void)
{
    noise_burst(0.35f, 0.24f, 0, 900);
    noise_burst(0.18f, 0.14f, 0.02f, 350);
    beep(140, 0.12f, 0.12f, 0);
    beep(90, 0.16f, 0.11f, 0.03f);
    beep(55, 0.22f, 0.10f, 0.07f);
    beep(35, 0.28f, 0.09f, 0.12f);
}
static void sfx_reject(void)
{
    beep(180, 0.09f, 0.08f, 0);
    beep(140, 0.12f, 0.08f, 0.08f);
}

/* ================================================================ random */
static u32 rng = 1;
static float rnd(void)        /* Math.random(): [0, 1) */
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (rng >> 8) * (1.0f / 16777216.0f);
}

/* ================================================================ the game
 * From here on it follows the original closely, function by function.
 */
static float CELL = 24;
static int EVEN_COLS = 10, ODD_COLS = 9;
static float ROWH = 24 * 0.87f;
static int ROWS = 12;
static int DANGER_ROW = 11;
static int stagger_phase;

typedef struct { float cell; int even_cols, rows; } Preset;
static const Preset GRID_PRESETS[] = {
    {24, 10, 12}, {20, 12, 13}, {17.142857f, 14, 14}, {15, 16, 15},
    {13.333333f, 18, 16}, {12, 20, 17}, {10.909091f, 22, 18},
};
#define NPRESETS 7
#define MAXROWS 18
#define MAXCOLS 22

static const float offsetX = 10, offsetY = 10;
static const float GW = 260, GH = 310;
static const float shooterX = 130, shooterY = 280;
#define PROJECTILE_SPEED 6.2f
#define AIM_CLAMP (75 * PI_F / 180)
#define ADD_ROW_INTERVAL 8
#define PIECE_GRAVITY 0.32f
#define DANGER_MARGIN 3

static u8 grid[MAXROWS][MAXCOLS];

static void configure_level_grid(int lvl)
{
    int step = mini(NPRESETS - 1, (lvl - 1) / 2);
    const Preset *p = &GRID_PRESETS[step];
    CELL = p->cell;
    EVEN_COLS = p->even_cols;
    ODD_COLS = p->even_cols - 1;
    ROWS = p->rows;
    ROWH = CELL * 0.87f;
    DANGER_ROW = ROWS - 1;
    stagger_phase = 0;
}

static int effective_parity(int row) { return (row + stagger_phase) % 2; }
static int cols_in_row(int row) { return effective_parity(row) == 0 ? EVEN_COLS : ODD_COLS; }

static void cell_px(int row, int col, float *x, float *y)
{
    *x = effective_parity(row) == 0 ? offsetX + col * CELL + CELL / 2 : offsetX + col * CELL + CELL;
    *y = offsetY + row * ROWH + CELL / 2;
}

static int neighbors_of(int row, int col, int out[6][2])
{
    int cand[6][2];
    if (effective_parity(row) == 0) {
        int c[6][2] = {{row, col - 1}, {row, col + 1}, {row - 1, col - 1}, {row - 1, col}, {row + 1, col - 1}, {row + 1, col}};
        memcpy(cand, c, sizeof c);
    } else {
        int c[6][2] = {{row, col - 1}, {row, col + 1}, {row - 1, col}, {row - 1, col + 1}, {row + 1, col}, {row + 1, col + 1}};
        memcpy(cand, c, sizeof c);
    }
    int n = 0;
    for (int i = 0; i < 6; i++) {
        int r = cand[i][0], c = cand[i][1];
        if (r >= 0 && r < ROWS && c >= 0 && c < cols_in_row(r)) {
            out[n][0] = r;
            out[n][1] = c;
            n++;
        }
    }
    return n;
}

static int is_character(int v) { return v >= T_TRIY && v <= T_STAR; }

/* Is (x, y) within CELL * 0.75 of any piece (the original's hypot test)?
   Only the rows that can be that close are looked at, and distances are
   compared squared: the Caanoo has no FPU, so every float operation counts. */
static int touching_piece(float x, float y, int *hr, int *hc)
{
    float reach = CELL * 0.75f, reach2 = reach * reach;
    int r0 = (int)floorf_((y - reach - offsetY - CELL / 2) / ROWH), r1 = (int)ceilf_((y + reach - offsetY - CELL / 2) / ROWH);
    if (r0 < 0) r0 = 0;
    if (r1 > ROWS - 1) r1 = ROWS - 1;
    for (int r = r0; r <= r1; r++)
        for (int c = 0; c < cols_in_row(r); c++) {
            if (grid[r][c] == EMPTY) continue;
            float cx, cy;
            cell_px(r, c, &cx, &cy);
            float dx = cx - x, dy = cy - y;
            if (dx * dx + dy * dy < reach2) {
                if (hr) *hr = r, *hc = c;
                return 1;
            }
        }
    return 0;
}

/* ---- state ---- */
enum { ST_READY, ST_AIMING, ST_GAMEOVER, ST_LEVELCLEAR };
static int state = ST_READY;
static int score, best, level = 1;
static int shots_fired;
static float aim_angle;
static int current_piece, next_piece;
static int proj_active, proj_type;
static float proj_x, proj_y, proj_vx, proj_vy;
static int level_clear_timer;
static float row_slide_offset;
static int laser_sight_on;
static int bomb_used_this_level;

typedef struct { float x, y, vx, vy, angle, spin; int type; } Falling;
#define NFALL 512
static Falling falling[NFALL];
static int nfalling;

typedef struct { float x, y; int timer, max_timer; } Explosion;
static Explosion explosions[8];
static int nexplosions;

/* ---- leaderboard (a file in the app folder instead of a cookie) ---- */
#define LEADERBOARD_MAX 10
#define LB_FILE "leaderboard.txt"
typedef struct { char name[4]; int score, level; } Entry;
static Entry leaderboard[LEADERBOARD_MAX];
static int nleader;
static int entering_name;
static char name_chars[4] = "AAA";
static int name_slot;
static const char *name_reject_message;
static int name_reject_timer;

static void load_leaderboard(void)
{
    static char buf[1024];
    nleader = 0;
    int fd = sys_open(LB_FILE, O_RDONLY, 0);
    if (fd < 0) return;
    long n = sys_read(fd, buf, sizeof buf - 1);
    sys_close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    const char *p = buf;
    while (*p && nleader < LEADERBOARD_MAX) {
        Entry e;
        int ok = 1;
        for (int i = 0; i < 3; i++) {
            if (p[i] < 'A' || p[i] > 'Z') ok = 0;
            e.name[i] = p[i];
        }
        e.name[3] = 0;
        if (ok) {
            p += 3;
            e.score = parse_int(&p);
            e.level = parse_int(&p);
            if (e.score > 0) leaderboard[nleader++] = e;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
}

static void save_leaderboard(void)
{
    static char buf[1024];
    char *p = buf;
    for (int i = 0; i < nleader; i++) {
        memcpy(p, leaderboard[i].name, 3);
        p += 3;
        *p++ = ' ';
        p = fmt_int(p, leaderboard[i].score);
        *p++ = ' ';
        p = fmt_int(p, leaderboard[i].level);
        *p++ = '\n';
    }
    /* write a new file, then swap it in: a pulled card can't leave half a list */
    int fd = sys_open(LB_FILE ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        log_s("could not save the leaderboard");
        return;
    }
    sys_write(fd, buf, p - buf);
    sys_close(fd);
    sys_rename(LB_FILE ".new", LB_FILE);
}

static int leaderboard_qualifies(int s)
{
    if (s <= 0) return 0;
    if (nleader < LEADERBOARD_MAX) return 1;
    return s > leaderboard[nleader - 1].score;
}

static void insert_leaderboard_entry(const char *name, int s, int lvl)
{
    /* push, then a stable sort by score: a tie goes after the older entry */
    int at = 0;
    while (at < nleader && leaderboard[at].score >= s) at++;
    if (at >= LEADERBOARD_MAX) return;
    int last = mini(nleader, LEADERBOARD_MAX - 1);
    for (int i = last; i > at; i--) leaderboard[i] = leaderboard[i - 1];
    memcpy(leaderboard[at].name, name, 4);
    leaderboard[at].score = s;
    leaderboard[at].level = lvl;
    if (nleader < LEADERBOARD_MAX) nleader++;
    save_leaderboard();
}

static const char *BLOCKED_NAMES[] = {"FUK", "FUC", "SEX", "NIG", "KKK", "CUM"};
#define EASTER_EGG_NAME "ASS"

static void name_entry_cycle(int dir)
{
    int code = name_chars[name_slot] + dir;
    if (code > 'Z') code = 'A';
    if (code < 'A') code = 'Z';
    name_chars[name_slot] = (char)code;
}

static void trigger_name_rejection_easter_egg(void)
{
    name_reject_message = "REJECTED. THE FLOOR IS NOT THAT CLEAR.";
    name_reject_timer = 100;
    memcpy(name_chars, "AAA", 4);
    name_slot = 0;
    sfx_reject();
}

static void trigger_name_rejection(void)
{
    name_reject_message = "NAME NOT FILED. TRY AGAIN.";
    name_reject_timer = 60;
    memcpy(name_chars, "AAA", 4);
    name_slot = 0;
    sfx_reject();
}

static void name_entry_advance(void)
{
    if (name_slot < 2) {
        name_slot++;
        return;
    }
    if (strcmp(name_chars, EASTER_EGG_NAME) == 0) {
        trigger_name_rejection_easter_egg();
        return;
    }
    for (unsigned i = 0; i < sizeof BLOCKED_NAMES / sizeof *BLOCKED_NAMES; i++)
        if (strcmp(name_chars, BLOCKED_NAMES[i]) == 0) {
            trigger_name_rejection();
            return;
        }
    insert_leaderboard_entry(name_chars, score, level);
    entering_name = 0;
}

static void start_name_entry(void)
{
    entering_name = 1;
    memcpy(name_chars, "AAA", 4);
    name_slot = 0;
    name_reject_message = NULL;
    name_reject_timer = 0;
}

/* ---- the grid ---- */
static int is_in_danger(void)
{
    for (int r = maxi(0, ROWS - DANGER_MARGIN); r < ROWS; r++)
        for (int c = 0; c < cols_in_row(r); c++) {
            int v = grid[r][c];
            if (v != EMPTY && v != T_WALL) return 1;
        }
    return 0;
}

static int active_type_ids(int out[NTYPES])
{
    int present[NTYPES + 1] = {0};
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < cols_in_row(r); c++)
            if (is_character(grid[r][c])) present[grid[r][c]] = 1;
    int n = 0;
    for (int t = 1; t <= NTYPES; t++)
        if (present[t]) out[n++] = t;
    if (!n)
        for (int t = 1; t <= NTYPES; t++) out[n++] = t;
    return n;
}

static int pick_active_type(void)
{
    int pool[NTYPES];
    int n = active_type_ids(pool);
    return pool[(int)(rnd() * n)];
}

static int active_roster_count(int lvl) { return mini(NTYPES, 4 + (lvl - 1) / 2); }

static void make_random_row_fill(int row, int allow_inert, u8 *out)
{
    int cols = cols_in_row(row);
    memset(out, EMPTY, MAXCOLS);
    float inert_chance = allow_inert ? minf(0.22f, 0.04f * (level - 1)) : 0;
    int roster = active_roster_count(level);
    for (int c = 0; c < cols; c++) {
        if (rnd() < inert_chance) {
            out[c] = T_INERT;
            continue;
        }
        int pick, tries = 0;
        do {
            pick = 1 + (int)(rnd() * roster);
            tries++;
        } while (tries < 4 && c >= 2 && out[c - 1] == pick && out[c - 2] == pick);
        out[c] = (u8)pick;
    }
}

static void fill_starting_rows(int n)
{
    for (int r = 0; r < n && r < ROWS; r++) make_random_row_fill(r, r > 0, grid[r]);
}

static int pressure_tick(void)
{
    for (int c = 0; c < EVEN_COLS; c++)
        if (grid[ROWS - 1][c] != EMPTY) return 0;
    for (int r = ROWS - 1; r > 0; r--) memcpy(grid[r], grid[r - 1], MAXCOLS);
    stagger_phase = 1 - stagger_phase;
    memset(grid[0], EMPTY, MAXCOLS);
    for (int c = 0; c < EVEN_COLS; c++) grid[0][c] = T_WALL;
    return 1;
}

static int find_ceiling_landing(float x, float y, int *row, int *col)
{
    float best_d = 1e30f;
    int found = 0;
    for (int c = 0; c < cols_in_row(0); c++) {
        if (grid[0][c] != EMPTY) continue;
        float cx, cy;
        cell_px(0, c, &cx, &cy);
        float d = hypotf_(cx - x, cy - y);
        if (d < best_d) {
            best_d = d;
            *row = 0;
            *col = c;
            found = 1;
        }
    }
    return found;
}

static int find_adjacent_landing(int hit_row, int hit_col, float x, float y, int *row, int *col)
{
    int nb[6][2];
    int n = neighbors_of(hit_row, hit_col, nb);
    float best_d = 1e30f;
    int found = 0;
    for (int i = 0; i < n; i++) {
        int r = nb[i][0], c = nb[i][1];
        if (grid[r][c] != EMPTY) continue;
        float cx, cy;
        cell_px(r, c, &cx, &cy);
        float d = hypotf_(cx - x, cy - y);
        if (d < best_d) {
            best_d = d;
            *row = r;
            *col = c;
            found = 1;
        }
    }
    if (found) return 1;
    /* no empty direct neighbour: widen the search along the grid (60 steps) */
    static u8 seen[MAXROWS][MAXCOLS];
    static int queue[MAXROWS * MAXCOLS][2];
    memset(seen, 0, sizeof seen);
    int qh = 0, qt = 0;
    seen[hit_row][hit_col] = 1;
    for (int i = 0; i < n; i++) {
        seen[nb[i][0]][nb[i][1]] = 1;
        queue[qt][0] = nb[i][0];
        queue[qt][1] = nb[i][1];
        qt++;
    }
    int steps = 0;
    while (qh < qt && steps < 60) {
        steps++;
        int r = queue[qh][0], c = queue[qh][1];
        qh++;
        if (grid[r][c] == EMPTY) {
            float cx, cy;
            cell_px(r, c, &cx, &cy);
            float d = hypotf_(cx - x, cy - y);
            if (d < best_d) {
                best_d = d;
                *row = r;
                *col = c;
                found = 1;
            }
        }
        int nn[6][2];
        int m = neighbors_of(r, c, nn);
        for (int i = 0; i < m; i++)
            if (!seen[nn[i][0]][nn[i][1]]) {
                seen[nn[i][0]][nn[i][1]] = 1;
                queue[qt][0] = nn[i][0];
                queue[qt][1] = nn[i][1];
                qt++;
            }
    }
    return found;
}

static int flood_match(int row, int col, int group[][2])
{
    static u8 seen[MAXROWS][MAXCOLS];
    static int stack[MAXROWS * MAXCOLS][2];
    memset(seen, 0, sizeof seen);
    int type = grid[row][col];
    int sp = 0, n = 0;
    seen[row][col] = 1;
    stack[sp][0] = row, stack[sp][1] = col, sp++;
    group[n][0] = row, group[n][1] = col, n++;
    while (sp) {
        sp--;
        int r = stack[sp][0], c = stack[sp][1];
        int nb[6][2];
        int m = neighbors_of(r, c, nb);
        for (int i = 0; i < m; i++) {
            int nr = nb[i][0], nc = nb[i][1];
            if (!seen[nr][nc] && grid[nr][nc] == type) {
                seen[nr][nc] = 1;
                stack[sp][0] = nr, stack[sp][1] = nc, sp++;
                group[n][0] = nr, group[n][1] = nc, n++;
            }
        }
    }
    return n;
}

static int find_floating(int out[][2])
{
    static u8 anchored[MAXROWS][MAXCOLS];
    static int stack[MAXROWS * MAXCOLS][2];
    memset(anchored, 0, sizeof anchored);
    int sp = 0;
#define SEED(R, C)                                                  \
    do {                                                            \
        if (grid[R][C] != EMPTY && !anchored[R][C]) {               \
            anchored[R][C] = 1;                                     \
            stack[sp][0] = (R), stack[sp][1] = (C), sp++;           \
        }                                                           \
    } while (0)
    /* the wall is the ceiling once it exists; before that, row 0 is */
    if (grid[0][0] == T_WALL) {
        for (int r = 0; r < ROWS; r++)
            for (int c = 0; c < cols_in_row(r); c++)
                if (grid[r][c] == T_WALL) SEED(r, c);
    } else {
        for (int c = 0; c < cols_in_row(0); c++) SEED(0, c);
    }
    while (sp) {
        sp--;
        int r = stack[sp][0], c = stack[sp][1];
        int nb[6][2];
        int m = neighbors_of(r, c, nb);
        for (int i = 0; i < m; i++) SEED(nb[i][0], nb[i][1]);
    }
#undef SEED
    int n = 0;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < cols_in_row(r); c++)
            if (grid[r][c] != EMPTY && grid[r][c] != T_WALL && !anchored[r][c]) {
                out[n][0] = r;
                out[n][1] = c;
                n++;
            }
    return n;
}

static int grid_is_empty(void)
{
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < cols_in_row(r); c++)
            if (grid[r][c] != EMPTY && grid[r][c] != T_WALL) return 0;
    return 1;
}

/* ---- game flow ---- */
static int new_piece(void)
{
    if (!bomb_used_this_level && is_in_danger()) {
        bomb_used_this_level = 1;
        return T_BOMB;
    }
    return pick_active_type();
}

static void start_level(int fresh)
{
    configure_level_grid(level);
    memset(grid, EMPTY, sizeof grid);
    fill_starting_rows(mini(8, 4 + level - 1));
    shots_fired = 0;
    current_piece = new_piece();
    next_piece = new_piece();
    proj_active = 0;
    nfalling = 0;
    row_slide_offset = 0;
    bomb_used_this_level = 0;
    state = fresh ? ST_READY : ST_AIMING;
}

static void reset_game(void)
{
    score = 0;
    level = 1;
    start_level(1);
}

static void launch_falling_piece(float x, float y, int type, float vx, float vy, float spin)
{
    if (nfalling == NFALL) return;
    Falling *p = &falling[nfalling++];
    p->x = x, p->y = y, p->vx = vx, p->vy = vy, p->angle = 0, p->spin = spin, p->type = type;
}

static void trigger_explosion(float x, float y)
{
    if (nexplosions == 8) return;
    Explosion *e = &explosions[nexplosions++];
    e->x = x, e->y = y, e->timer = 18, e->max_timer = 18;
}

static float sign_rnd(void) { return rnd() < 0.5f ? -1.0f : 1.0f; }

static void drop_floating(void)
{
    static int floating[MAXROWS * MAXCOLS][2];
    int n = find_floating(floating);
    if (!n) return;
    for (int i = 0; i < n; i++) {
        int r = floating[i][0], c = floating[i][1];
        float x, y;
        cell_px(r, c, &x, &y);
        int t = grid[r][c];
        grid[r][c] = EMPTY;
        float vx = (rnd() - 0.5f) * 1.4f, vy = -0.4f - rnd() * 0.6f;
        launch_falling_piece(x, y, t, vx, vy, sign_rnd() * (0.08f + rnd() * 0.12f));
    }
    score += n * 20;
    sfx_drop(n);
}

static void resolve_bomb(int row, int col)
{
    float bx, by;
    cell_px(row, col, &bx, &by);
    trigger_explosion(bx, by);
    int cells[7][2], nb[6][2];
    int m = neighbors_of(row, col, nb), n = 1;
    cells[0][0] = row, cells[0][1] = col;
    for (int i = 0; i < m; i++, n++) cells[n][0] = nb[i][0], cells[n][1] = nb[i][1];
    int cleared = 0;
    for (int i = 0; i < n; i++) {
        int r = cells[i][0], c = cells[i][1];
        int v = grid[r][c];
        if (v != EMPTY && v != T_WALL) {
            float x, y;
            cell_px(r, c, &x, &y);
            grid[r][c] = EMPTY;
            float vx = (rnd() - 0.5f) * 3, vy = -2 - rnd() * 2;
            launch_falling_piece(x, y, v, vx, vy, sign_rnd() * (0.15f + rnd() * 0.2f));
            cleared++;
        }
    }
    score += cleared * 25;
    sfx_bomb();
    drop_floating();
}

static void trigger_game_over(void)
{
    state = ST_GAMEOVER;
    best = maxi(best, score);
    sfx_game_over();
    if (leaderboard_qualifies(score)) start_name_entry();
}

static void resolve_landing(int row, int col, int type)
{
    sfx_land();
    if (type == T_BOMB) {
        resolve_bomb(row, col);
    } else {
        grid[row][col] = (u8)type;
        static int group[MAXROWS * MAXCOLS][2];
        int n = flood_match(row, col, group);
        if (n >= 3) {
            float cxs = 0, cys = 0;
            static float px[MAXROWS * MAXCOLS], py[MAXROWS * MAXCOLS];
            for (int i = 0; i < n; i++) {
                cell_px(group[i][0], group[i][1], &px[i], &py[i]);
                cxs += px[i];
                cys += py[i];
            }
            float mx = cxs / n, my = cys / n;
            for (int i = 0; i < n; i++) {
                int r = group[i][0], c = group[i][1];
                int t = grid[r][c];
                grid[r][c] = EMPTY;
                float dx = px[i] - mx, dy = py[i] - my;
                float dist = hypotf_(dx, dy);
                if (dist == 0) dist = 1;
                float speed = 2 + rnd() * 1.6f;
                float vx = (dx / dist) * speed + (rnd() - 0.5f) * 0.8f;
                float vy = (dy / dist) * speed - 2 - rnd() * 1.2f;
                launch_falling_piece(px[i], py[i], t, vx, vy, sign_rnd() * (0.10f + rnd() * 0.15f));
            }
            score += n * 15;
            sfx_match(n);
            drop_floating();
        }
    }
    if (grid_is_empty()) {
        state = ST_LEVELCLEAR;
        level_clear_timer = 70;
        sfx_level_clear();
        return;
    }
    shots_fired++;
    if (shots_fired >= ADD_ROW_INTERVAL) {
        shots_fired = 0;
        if (!pressure_tick()) {
            trigger_game_over();
            return;
        }
        sfx_row_add();
        row_slide_offset = -ROWH;
    }
}

/* ---- update (60 times a second) ---- */
static void update_falling(void)
{
    int k = 0;
    for (int i = 0; i < nfalling; i++) {
        Falling *p = &falling[i];
        p->vy += PIECE_GRAVITY;
        p->x += p->vx;
        p->y += p->vy;
        p->angle += p->spin;
        if (p->y < GH + 30 && p->x > -30 && p->x < GW + 30) falling[k++] = *p;
    }
    nfalling = k;
}

static void update_explosions(void)
{
    int k = 0;
    for (int i = 0; i < nexplosions; i++) {
        explosions[i].timer--;
        if (explosions[i].timer > 0) explosions[k++] = explosions[i];
    }
    nexplosions = k;
}

static void update(void)
{
    update_falling();
    update_explosions();
    if (name_reject_timer > 0) {
        name_reject_timer--;
        if (name_reject_timer <= 0) name_reject_message = NULL;
    }
    if (row_slide_offset != 0) {
        row_slide_offset *= 0.72f;
        if (fabsf_(row_slide_offset) < 0.4f) row_slide_offset = 0;
    }
    if (state == ST_LEVELCLEAR) {
        if (--level_clear_timer <= 0) {
            level++;
            start_level(0);
        }
        return;
    }
    if (!proj_active) return;

    proj_x += proj_vx;
    proj_y += proj_vy;
    if (proj_x < offsetX + CELL / 2) {
        proj_x = offsetX + CELL / 2;
        proj_vx = -proj_vx;
        sfx_wall_thud();
    } else if (proj_x > GW - offsetX - CELL / 2) {
        proj_x = GW - offsetX - CELL / 2;
        proj_vx = -proj_vx;
        sfx_wall_thud();
    }

    int hit_ceiling = proj_y <= offsetY + CELL / 2;
    int hit = 0, hr = 0, hc = 0;
    if (!hit_ceiling) hit = touching_piece(proj_x, proj_y, &hr, &hc);
    if (hit_ceiling || hit) {
        int lr = 0, lc = 0;
        int ok = hit_ceiling ? find_ceiling_landing(proj_x, proj_y, &lr, &lc)
                             : find_adjacent_landing(hr, hc, proj_x, proj_y, &lr, &lc);
        int type = proj_type;
        proj_active = 0;
        if (ok) resolve_landing(lr, lc, type);
        else trigger_game_over();
    }
}

static void fire(void)
{
    if (state == ST_READY) {
        state = ST_AIMING;
        sfx_start();
        return;
    }
    if (state == ST_GAMEOVER) {
        if (entering_name) return;
        reset_game();
        sfx_start();
        return;
    }
    if (state != ST_AIMING || proj_active) return;
    proj_active = 1;
    proj_x = shooterX;
    proj_y = shooterY;
    proj_vx = sinf_(aim_angle) * PROJECTILE_SPEED;
    proj_vy = -cosf_(aim_angle) * PROJECTILE_SPEED;
    proj_type = current_piece;
    current_piece = next_piece;
    next_piece = new_piece();
    sfx_shoot();
}

/* ================================================================ render */
#define C_PHOSPHOR 0xcdeab0
#define C_DIM 0x6f8a5c
#define C_GREEN 0x78b946
#define C_RED 0xd84a3a
#define C_AMBER 0xe8b23d
#define C_BORDER 0x2a3620
#define C_CRT 0x0b0f0a

static int show_help;

static void draw_overlay_dim(int alpha256)
{
    fill_rect(0, 0, PF_W, SCR_H, 0x060a05, alpha256);
}

static void overlay_lines(const char **lines, int n)
{
    draw_overlay_dim(154);    /* rgba(6,10,5,0.6) */
    int y = SCR_H / 2 - (n * 14) / 2;
    for (int i = 0; i < n; i++) text_center(&F12, PF_W / 2, y + i * 14, lines[i], C_PHOSPHOR, 256);
}

static void draw_wrapped(const Font *f, int cx, int y, int max_w, const char *s, u32 c, int a, int lh)
{
    /* centred, broken at spaces */
    char line[64];
    int per = max_w / f->w;
    while (*s) {
        int n = (int)strlen(s);
        if (n > per) {
            n = per;
            while (n > 0 && s[n] != ' ') n--;
            if (n == 0) n = per;
        }
        memcpy(line, s, n);
        line[n] = 0;
        text_center(f, cx, y, line, c, a);
        y += lh;
        s += n;
        while (*s == ' ') s++;
    }
}

static void draw_name_entry(void)
{
    draw_overlay_dim(184);    /* 0.72 */
    int cy = SCR_H / 2;
    text_center(&F12, PF_W / 2, cy - 50, "NEW HIGH SCORE", C_AMBER, 256);
    char b[32] = "score: ";
    fmt_int(b + 7, score);
    text_center(&F12, PF_W / 2, cy - 36, b, C_PHOSPHOR, 256);
    for (int i = 0; i < 3; i++) {
        int x = PF_W / 2 + (i - 1) * 22;
        char ch[2] = {name_chars[i], 0};
        u32 col = i == name_slot ? C_RED : C_PHOSPHOR;
        text_center(&F16, x, cy - 12, ch, col, 256);
        if (i == name_slot) text_center(&F12, x, cy + 6, "^", col, 256);
    }
    if (name_reject_message) {
        draw_wrapped(&F12, PF_W / 2, cy + 26, PF_W - 10, name_reject_message, C_RED, 256, 13);
    } else {
        text_center(&F12, PF_W / 2, cy + 26, "stick up/down: letter", C_DIM, 256);
        text_center(&F12, PF_W / 2, cy + 39, "stick left/right: slot", C_DIM, 256);
        text_center(&F12, PF_W / 2, cy + 52, "A: confirm", C_DIM, 256);
    }
}

static void draw_game_over(void)
{
    draw_overlay_dim(154);
    text_center(&F12, PF_W / 2, 28, "FILED. PRESS A TO RESTART", C_PHOSPHOR, 256);
    char b[32] = "score: ";
    fmt_int(b + 7, score);
    text_center(&F12, PF_W / 2, 42, b, C_PHOSPHOR, 256);
    text_center(&F12, PF_W / 2, 64, "LEADERBOARD", C_AMBER, 256);
    if (nleader == 0) {
        text_center(&F12, PF_W / 2, 80, "no entries filed yet", C_DIM, 256);
        return;
    }
    for (int i = 0; i < mini(5, nleader); i++) {
        int y = 80 + i * 14;
        char l[16], *p = fmt_int(l, i + 1);
        *p++ = '.';
        *p++ = ' ';
        memcpy(p, leaderboard[i].name, 4);
        draw_text(&F12, PF_W / 2 - 50, y, l, C_PHOSPHOR, 256);
        char s[16];
        fmt_int(s, leaderboard[i].score);
        text_right(&F12, PF_W / 2 + 50, y, s, C_PHOSPHOR, 256);
    }
}

static void draw_help(void)
{
    draw_overlay_dim(225);
    static const char *lines[] = {
        "Sort three or more. The floor",
        "is not clear until you do.",
        "",
        "Match 3+ of the same character",
        "to clear them. Anything left",
        "floating falls too, gray inert",
        "tiles included, though they",
        "can never be matched directly.",
        "",
        "Every 8 shots a striped wall",
        "comes down and pushes it all",
        "down. If anything reaches the",
        "bottom row, that's it.",
        "",
        "stick: aim    L/R: fine aim",
        "A/B: fire     X: laser sight",
        "HOME: quit    HELP: back",
    };
    int n = sizeof lines / sizeof *lines;
    for (int i = 0; i < n; i++) draw_text(&F12, 6, 8 + i * 13, lines[i], i < 2 ? C_GREEN : C_PHOSPHOR, 256);
}

/* the panel changes only when a number does: keep a copy and redraw it then */
static u32 panel_cache[SCR_H][SCR_W - PF_W];
static int panel_key[6] = {-1};

static void draw_panel_now(void);
static void draw_panel(void)
{
    int key[6] = {score, level, best, ADD_ROW_INTERVAL - shots_fired, laser_sight_on, 1};
    if (memcmp(key, panel_key, sizeof key) != 0) {
        draw_panel_now();
        for (int y = 0; y < SCR_H; y++) memcpy(panel_cache[y], &scr[y * SCR_W + PF_W], sizeof panel_cache[y]);
        memcpy(panel_key, key, sizeof key);
        return;
    }
    for (int y = 0; y < SCR_H; y++) memcpy(&scr[y * SCR_W + PF_W], panel_cache[y], sizeof panel_cache[y]);
}

static void draw_panel_now(void)
{
    fill_rect(PF_W, 0, SCR_W - PF_W, SCR_H, C_CRT, 256);
    fill_rect(PF_W + 1, 0, 1, SCR_H, C_BORDER, 256);
    int x = PANEL_X + 2;
    draw_text(&F16, x, 4, "BENCO:", C_GREEN, 256);
    draw_text(&F16, x, 20, "MATCH FILED", C_GREEN, 256);

    const char *labels[4] = {"score:", "level:", "best:", "next row:"};
    int vals[4] = {score, level, best, ADD_ROW_INTERVAL - shots_fired};
    for (int i = 0; i < 4; i++) {
        int y = 42 + i * 13;
        draw_text(&F12, x, y, labels[i], C_DIM, 256);
        char b[12];
        fmt_int(b, vals[i]);
        text_right(&F12, SCR_W - 4, y, b, C_PHOSPHOR, 256);
    }

    fill_rect(x, 98, SCR_W - 4 - x, 1, C_BORDER, 256);
    draw_text(&F12, x, 102, "ROSTER", C_DIM, 256);
    clip_right = SCR_W;
    for (int t = 1; t <= NTYPES; t++) {
        int y = 116 + (t - 1) * 13;
        draw_piece_scr(t, x + 6.0f, y + 6.0f, 22 * 0.42f * 0.6f);
        draw_text(&F12, x + 16, y, TYPE_NAME[t], C_PHOSPHOR, 256);
    }
    clip_right = PF_W;

    fill_rect(x, 211, SCR_W - 4 - x, 1, C_BORDER, 256);
    draw_text(&F12, x, 215, laser_sight_on ? "X laser: on" : "X laser: off", laser_sight_on ? C_RED : C_DIM, 256);
}

static void draw_laser_sight(void)
{
    if (!laser_sight_on || state != ST_AIMING) return;
    float x = shooterX, y = shooterY;
    float vx = sinf_(aim_angle) * PROJECTILE_SPEED, vy = -cosf_(aim_angle) * PROJECTILE_SPEED;
    for (int i = 0; i < 220; i++) {
        x += vx;
        y += vy;
        if (x < offsetX + CELL / 2) {
            x = offsetX + CELL / 2;
            vx = -vx;
        } else if (x > GW - offsetX - CELL / 2) {
            x = GW - offsetX - CELL / 2;
            vx = -vx;
        }
        if (i % 3 == 0) pf_rect(x - 1, y - 1, 2, 2, C_RED, 141);   /* rgba(216,74,58,0.55) */
        if (y <= offsetY + CELL / 2) break;
        if (touching_piece(x, y, NULL, NULL)) break;
    }
}

static void render(void)
{
    /* playfield background, and the strip below the grid */
    fill_rect(0, 0, PF_W, SCR_H, 0x0c1420, 256);
    float below = offsetY + ROWS * ROWH;
    pf_rect(0, below, GW, GH - below, 0x182034, 256);

    /* danger line */
    float dx, dy;
    cell_px(DANGER_ROW, 0, &dx, &dy);
    float ly = (dy + CELL * 0.42f + 2) * S_SCALE;
    dashed_line(0, ly, PF_W, ly, 4 * S_SCALE, 3 * S_SCALE, C_RED, 128);

    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < cols_in_row(r); c++)
            if (grid[r][c]) {
                float x, y;
                cell_px(r, c, &x, &y);
                draw_piece(grid[r][c], x, y + row_slide_offset, CELL * 0.42f);
            }
    for (int i = 0; i < nfalling; i++) {
        Falling *p = &falling[i];
        draw_piece_rot(p->type, p->x * S_SCALE, p->y * S_SCALE, CELL * 0.42f * S_SCALE, p->angle);
    }
    for (int i = 0; i < nexplosions; i++) {
        Explosion *e = &explosions[i];
        float progress = 1 - (float)e->timer / e->max_timer;
        float radius = (4 + progress * 22) * S_SCALE, alpha = 1 - progress;
        float ex = e->x * S_SCALE, ey = e->y * S_SCALE;
        fill_disc(ex, ey, radius * 0.4f, 0xf4cf4a, (int)(alpha * 0.9f * 256));
        for (int k = 0; k < 8; k++) {
            float a = k / 8.0f * 2 * PI_F;
            draw_line(ex + cosf_(a) * radius * 0.5f, ey + sinf_(a) * radius * 0.5f, ex + cosf_(a) * radius,
                      ey + sinf_(a) * radius, 2 * S_SCALE, C_RED, (int)(alpha * 256));
        }
    }
    if (proj_active) draw_piece(proj_type, proj_x, proj_y, CELL * 0.42f);
    draw_laser_sight();

    /* shooter */
    pf_rect(shooterX - 14, shooterY + 6, 28, 8, 0x2c3a1c, 256);
    if (state == ST_AIMING) {
        float ex = shooterX + sinf_(aim_angle) * 26, ey = shooterY - cosf_(aim_angle) * 26;
        dashed_line(shooterX * S_SCALE, shooterY * S_SCALE, ex * S_SCALE, ey * S_SCALE, 3 * S_SCALE, 4 * S_SCALE,
                    C_PHOSPHOR, 102);
    }
    if (current_piece) draw_piece(current_piece, shooterX, shooterY, CELL * 0.42f);
    if (next_piece) {
        text_center(&F12, (int)((GW - 24) * S_SCALE), (int)((shooterY - 14) * S_SCALE) - 10, "next", C_PHOSPHOR, 128);
        draw_piece(next_piece, GW - 24, shooterY + 2, CELL * 0.32f);
    }

    /* the CRT scanlines over the playfield (the page's ::before overlay) */
    for (int y = 0; y < SCR_H; y += 3) fill_rect(0, y, PF_W, 1, 0, 16);

    if (show_help) {
        draw_help();
    } else if (state == ST_READY) {
        const char *l[2] = {"PRESS A TO START", "HELP: how to play"};
        overlay_lines(l, 2);
    } else if (state == ST_GAMEOVER) {
        if (entering_name) draw_name_entry();
        else draw_game_over();
    } else if (state == ST_LEVELCLEAR) {
        char b[32] = "level ", *p = fmt_int(b + 6, level + 1);
        memcpy(p, " filed", 7);
        const char *l[2] = {"LEVEL CLEAR", b};
        overlay_lines(l, 2);
    }
    draw_panel();
}

/* ================================================================ input */
static int stick_dir_x, stick_dir_y;     /* latched -1, 0, 1 */
static int hold_frames_y, hold_frames_lr;

/* the stick is noisy: latch past 80 / 176, release only back near the centre */
static void latch(int v, int *dir)
{
    if (v < 80) *dir = -1;
    else if (v > 176) *dir = 1;
    else if (v > 100 && v < 156) *dir = 0;
}

static int quit;

static void handle_input(const Input *in)
{
    int prev_x = stick_dir_x, prev_y = stick_dir_y;
    latch(in->sx, &stick_dir_x);
    latch(in->sy, &stick_dir_y);

    if (in->pressed & BTN_HOME) quit = 1;
    if (in->pressed & BTN_HELP) show_help = !show_help;
    if (show_help) {
        if (in->pressed & (BTN_A | BTN_B)) show_help = 0;
        return;
    }
    if (in->pressed & BTN_X) laser_sight_on = !laser_sight_on;

    if (entering_name) {
        /* up/down cycles the letter (repeats when held), left/right picks the slot */
        if (stick_dir_y && stick_dir_y != prev_y) {
            name_entry_cycle(-stick_dir_y);
            hold_frames_y = 0;
        } else if (stick_dir_y) {
            if (++hold_frames_y > 18 && hold_frames_y % 5 == 0) name_entry_cycle(-stick_dir_y);
        }
        if (stick_dir_x && stick_dir_x != prev_x) name_slot = (name_slot + (stick_dir_x > 0 ? 1 : 2)) % 3;
        if (in->pressed & (BTN_A | BTN_B)) name_entry_advance();
        return;
    }
    if (in->pressed & (BTN_A | BTN_B)) fire();
}

/* aiming: the stick turns the aim, faster the further it is pushed; L and R
   nudge it a little (and repeat when held) */
static void aim_step(const Input *in)
{
    if (entering_name || show_help) return;
    int v = in->sx - 128, dead = 20;
    int av = v < 0 ? -v : v;
    if (av > dead) {
        float t = minf(1, (float)(av - dead) / (110 - dead));
        float rate = 0.004f + 0.04f * t * t;
        aim_angle += v < 0 ? -rate : rate;
    }
    int lr = (in->held & BTN_R ? 1 : 0) - (in->held & BTN_L ? 1 : 0);
    if (lr) {
        if (hold_frames_lr == 0 || (hold_frames_lr > 15 && hold_frames_lr % 3 == 0)) aim_angle += lr * 0.012f;
        hold_frames_lr++;
    } else {
        hold_frames_lr = 0;
    }
    if (aim_angle < -AIM_CLAMP) aim_angle = -AIM_CLAMP;
    if (aim_angle > AIM_CLAMP) aim_angle = AIM_CLAMP;
}

/* ================================================================ main */
int main(int argc, char **argv)
{
    (void)argc, (void)argv;
    log_s("MATCH FILED starting");
    if (plat_init() < 0) {
        log_s("cannot start: no usable screen");
        return 1;
    }
    rng = plat_seed();
    load_leaderboard();
    log_i("leaderboard entries ", nleader);
    reset_game();

    const long step_us = 16667;
    long long last = now_us(), acc = 0;
    Input in;
    long long busy_sum = 0, busy_max = 0;
    for (int frame = 0; !quit; frame++) {
        if (test_frames && frame >= test_frames) break;
        long long t_start = now_us();
        plat_input(&in, frame);
        handle_input(&in);
        if (test_frames) {
            aim_step(&in);
            if (!show_help) update();
        } else {
            long long now = now_us();
            long long dt = now - last;
            last = now;
            if (dt > 250000) dt = 250000;
            acc += dt;
            int steps = 0;
            while (acc >= step_us && steps < 5) {
                aim_step(&in);
                if (!show_help) update();
                acc -= step_us;
                steps++;
            }
            if (steps == 5) acc = 0;
        }
#ifdef PROFILE
        static long long tr, tp, ta, n;
        long long t0 = now_us();
        render();
        long long t1 = now_us();
        plat_present(scr, frame);
        long long t2 = now_us();
        plat_audio(audio_gen);
        long long t3 = now_us();
        tr += t1 - t0, tp += t2 - t1, ta += t3 - t2, n++;
        if (n == 1000) {
            log_i("render us/frame ", (long)(tr / n));
            log_i("present us/frame ", (long)(tp / n));
            log_i("audio us/frame ", (long)(ta / n));
            tr = tp = ta = n = 0;
        }
#else
        render();
        plat_present(scr, frame);
        plat_audio(audio_gen);
#endif
        /* how long a frame's work takes, in the log every 10 s (a frame has 16.7 ms) */
        long long busy = now_us() - t_start;
        busy_sum += busy;
        if (busy > busy_max) busy_max = busy;
        if (frame % 600 == 599) {
            put_str(2, "frame time: average ");
            put_int(2, (long)(busy_sum / 600));
            put_str(2, " us, worst ");
            put_int(2, (long)busy_max);
            put_str(2, " us, level ");
            put_int(2, level);
            put_str(2, "\n");
            busy_sum = busy_max = 0;
        }
        if (!test_frames) {
            long long spent = now_us() - last;
            if (spent < step_us - 1000) sleep_us(step_us - 1000 - (long)spent);
        }
    }
    plat_close();
    log_i("quit at score ", score);
    return 0;
}
