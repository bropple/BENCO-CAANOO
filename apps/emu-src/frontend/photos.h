/* Pictures for the menus (2026-12-20, from the RG34XXSP's launcher, rg34xxsp_re
 * src/common/ui.h and photos.h, the user's request):
 *
 *  - the menu effects: the HOME menu comes on as an old TV's picture did, a line
 *    of light that widens, then opens to the box, bright at first; it closes back
 *    into its line when the game resumes (fx_present, fx_close). And the wipes:
 *    a step into a screen (a system's games, Favorites, Settings, Photos)
 *    slides it in from the right, a step back from the left (slide_next, for
 *    the next whole-screen present; slide_run). App setting "Menu effects";
 *  - PNG reading (png_load): the zlib format's inflate (RFC 1950/1951) and PNG's
 *    filters; gray, RGB, palette, gray+alpha and RGBA at every depth PNG allows
 *    (1-16 bits), not interlaced. Our
 *    own screenshots are stored (uncompressed) deflate; pictures from a PC are not;
 *  - tiles (tile_*): small pictures for the grid game lists, in art/<system>/ on
 *    the card: <game>.shot from a screenshot (the newest, or the one the player
 *    chose), <game>.box a box's front (the PC tool, boxart.py in the app folder). A tile is
 *    "BTL1", width, height (16-bit little-endian), flags (1: the player chose
 *    it), 3 zero bytes, then RGB565 pixels, little-endian;
 *  - the viewer (photo_viewer): a game's screenshots, photo/<game> NNN.png,
 *    newest first, from its HOME menu ("what was it the old man said?").
 *
 * Pictures in memory are B, G, R bytes, as ui_buf. Included by retro.c after the
 * drawing and input code; everything here is static, as there. */

/* ------------------------------------------------------------------ inflate */
typedef struct {
    const uint8_t *in;
    size_t in_n, in_at;
    uint32_t bitbuf;
    int bitcnt, err;
    uint8_t *out;
    size_t out_n, out_at;
} Inf;

static unsigned inf_bits(Inf *s, int need)
{
    uint32_t v = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->in_at >= s->in_n) { s->err = 1; return 0; }
        v |= (uint32_t)s->in[s->in_at++] << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = v >> need;
    s->bitcnt -= need;
    return v & ((1u << need) - 1);
}

typedef struct { short count[16], symbol[320]; } Huff;

static void huff_build(Huff *h, const uint8_t *len, int n)   /* canonical codes, as zlib's puff.c */
{
    short offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->symbol[offs[len[i]]++] = (short)i;
}

static int huff_decode(Inf *s, const Huff *h)
{
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)inf_bits(s, 1);
        int count = h->count[l];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count, first += count, first <<= 1, code <<= 1;
    }
    s->err = 1;
    return 0;
}

static void inf_codes(Inf *s, const Huff *lc, const Huff *dc)
{
    static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
                                             513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    while (!s->err) {
        int sym = huff_decode(s, lc);
        if (s->err) return;
        if (sym < 256) {
            if (s->out_at >= s->out_n) { s->err = 1; return; }
            s->out[s->out_at++] = (uint8_t)sym;
        } else if (sym == 256) return;
        else {
            sym -= 257;
            if (sym >= 29) { s->err = 1; return; }
            size_t len = lbase[sym] + inf_bits(s, lext[sym]);
            int d = huff_decode(s, dc);
            if (s->err || d >= 30) { s->err = 1; return; }
            size_t dist = dbase[d] + inf_bits(s, dext[d]);
            if (s->err || dist > s->out_at || len > s->out_n - s->out_at) { s->err = 1; return; }
            uint8_t *o = s->out + s->out_at;
            for (size_t i = 0; i < len; i++) o[i] = o[(ptrdiff_t)i - (ptrdiff_t)dist];
            s->out_at += len;
        }
    }
}

/* a zlib stream (2-byte header, deflate, Adler-32 unchecked) into out; 0 if it was all there */
static int inflate_zlib(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n)
{
    if (in_n < 2 || (in[0] & 15) != 8 || (in[0] << 8 | in[1]) % 31 || (in[1] & 32)) return -1;
    Inf s = {in, in_n, 2, 0, 0, 0, out, out_n, 0};
    static Huff lc, dc;                     /* 1.3 KB: not on the stack */
    int last;
    do {
        last = (int)inf_bits(&s, 1);
        int type = (int)inf_bits(&s, 2);
        if (s.err) break;
        if (type == 0) {                    /* stored: to the byte, LEN, NLEN, the bytes */
            s.bitbuf = 0, s.bitcnt = 0;
            if (s.in_n - s.in_at < 4) return -1;
            unsigned len = s.in[s.in_at] | s.in[s.in_at + 1] << 8, nlen = s.in[s.in_at + 2] | s.in[s.in_at + 3] << 8;
            s.in_at += 4;
            if ((len ^ 0xffff) != nlen || len > s.in_n - s.in_at || len > s.out_n - s.out_at) return -1;
            memcpy(s.out + s.out_at, s.in + s.in_at, len);
            s.in_at += len, s.out_at += len;
        } else if (type == 1) {             /* the fixed codes */
            uint8_t l[288];
            for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            huff_build(&lc, l, 288);
            memset(l, 5, 30);
            huff_build(&dc, l, 30);
            inf_codes(&s, &lc, &dc);
        } else if (type == 2) {             /* codes of its own, themselves coded */
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            int nlen = (int)inf_bits(&s, 5) + 257, ndist = (int)inf_bits(&s, 5) + 1, ncode = (int)inf_bits(&s, 4) + 4;
            if (s.err || nlen > 286 || ndist > 30) return -1;
            uint8_t l[320] = {0};
            for (int i = 0; i < ncode; i++) l[order[i]] = (uint8_t)inf_bits(&s, 3);
            huff_build(&lc, l, 19);
            memset(l, 0, sizeof l);
            for (int i = 0; i < nlen + ndist && !s.err;) {
                int sym = huff_decode(&s, &lc), rep = 0;
                uint8_t v = 0;
                if (sym < 16) { l[i++] = (uint8_t)sym; continue; }
                if (sym == 16) { if (!i) return -1; v = l[i - 1], rep = 3 + (int)inf_bits(&s, 2); }
                else if (sym == 17) rep = 3 + (int)inf_bits(&s, 3);
                else rep = 11 + (int)inf_bits(&s, 7);
                if (i + rep > nlen + ndist) return -1;
                while (rep--) l[i++] = v;
            }
            if (s.err || !l[256]) return -1;
            huff_build(&lc, l, nlen);
            huff_build(&dc, l + nlen, ndist);
            inf_codes(&s, &lc, &dc);
        } else return -1;
    } while (!last && !s.err);
    return s.err || s.out_at != s.out_n ? -1 : 0;
}

/* ------------------------------------------------------------------ PNG */
typedef struct { int w, h; uint8_t *px; } Pic;   /* B, G, R */
static void pic_free(Pic *p) { free(p->px), p->px = NULL, p->w = p->h = 0; }

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int png_load(const char *path, Pic *out)
{
    out->px = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct stat st;
    if (fstat(fileno(f), &st) || st.st_size < 45 || st.st_size > (16 << 20)) { fclose(f); return 0; }
    size_t n = (size_t)st.st_size;
    uint8_t *d = malloc(n), *z = malloc(n), *raw = NULL, pal[768] = {0};
    int ok = 0, w = 0, h = 0, ct = -1, ch = 0, dep = 8;
    size_t zn = 0;
    if (!d || !z || fread(d, 1, n, f) != n || memcmp(d, "\x89PNG\r\n\x1a\n", 8)) goto done;
    for (size_t at = 8; at + 12 <= n;) {
        uint32_t len = be32(d + at);
        const uint8_t *type = d + at + 4, *c = d + at + 8;
        if (len > n - at - 12) goto done;
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            w = (int)be32(c), h = (int)be32(c + 4), dep = c[8], ct = c[9];
            if (c[12] || w <= 0 || h <= 0 || (int64_t)w * h > 1 << 20) goto done;   /* not interlaced, 1 Mpixel */
            ch = ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : ct == 6 ? 4 : 0;
            if (!ch || (dep != 1 && dep != 2 && dep != 4 && dep != 8 && dep != 16) ||
                (dep < 8 && ch != 1) || (dep == 16 && ct == 3)) { ch = 0; goto done; }
        } else if (!memcmp(type, "PLTE", 4)) memcpy(pal, c, len < 768 ? len : 768);
        else if (!memcmp(type, "IDAT", 4)) memcpy(z + zn, c, len), zn += len;
        else if (!memcmp(type, "IEND", 4)) break;
        at += 12 + len;
    }
    if (!ch) goto done;
    size_t row = ((size_t)w * ch * dep + 7) / 8 + 1, unit = (size_t)(ch * dep / 8 ? ch * dep / 8 : 1);
    raw = malloc(row * h);
    out->px = malloc((size_t)w * h * 3);
    if (!raw || !out->px || inflate_zlib(z, zn, raw, row * h)) goto done;
    for (int y = 0; y < h; y++) {           /* the filters, undone in place */
        uint8_t *r = raw + y * row + 1, *up = y ? raw + (y - 1) * row + 1 : NULL;
        int ft = r[-1];
        if (ft > 4) goto done;
        for (size_t i = 0; i < row - 1; i++) {
            int a = i >= unit ? r[i - unit] : 0, b = up ? up[i] : 0, cc = up && i >= unit ? up[i - unit] : 0, v;
            if (ft == 0) continue;
            else if (ft == 1) v = a;
            else if (ft == 2) v = b;
            else if (ft == 3) v = (a + b) >> 1;
            else {
                int p = a + b - cc, pa = abs(p - a), pb = abs(p - b), pc = abs(p - cc);
                v = pa <= pb && pa <= pc ? a : pb <= pc ? b : cc;
            }
            r[i] = (uint8_t)(r[i] + v);
        }
        uint8_t *o = out->px + (size_t)y * w * 3;
        for (int x = 0; x < w; x++, o += 3) {
            int v[4], R, G, B, A = 255;     /* the samples: 8-bit (16: the high byte; under 8: one, unpacked) */
            if (dep < 8) {
                int bit = x * dep, m = (1 << dep) - 1;
                v[0] = r[bit >> 3] >> (8 - dep - (bit & 7)) & m;
                if (ct == 0) v[0] = v[0] * 255 / m;
            } else
                for (int k = 0; k < ch; k++)
                    if (dep == 8) v[k] = r[x * ch + k];
                    else {
                        const uint8_t *q = r + (x * ch + k) * 2;
                        v[k] = (int)(((unsigned)(q[0] << 8 | q[1]) * 255 + 32767) / 65535);
                    }
            if (ct == 3) R = pal[v[0] * 3], G = pal[v[0] * 3 + 1], B = pal[v[0] * 3 + 2];
            else if (ch <= 2) R = G = B = v[0], A = ch == 2 ? v[1] : 255;
            else R = v[0], G = v[1], B = v[2], A = ch == 4 ? v[3] : 255;
            o[0] = (uint8_t)(B * A / 255), o[1] = (uint8_t)(G * A / 255), o[2] = (uint8_t)(R * A / 255);   /* over black */
        }
    }
    out->w = w, out->h = h, ok = 1;
done:
    if (!ok) free(out->px), out->px = NULL;
    free(raw), free(z), free(d);
    fclose(f);
    return ok;
}

/* ------------------------------------------------------------------ scaling */
/* s (sw x sh, B G R, rows sstride bytes) shrunk to dw x dh by averaging each
   source box; also any size up, by repeating (the boxes are then one pixel) */
static void pic_scale(const uint8_t *s, int sw, int sh, int sstride, uint8_t *d, int dw, int dh, int dstride)
{
    static uint32_t acc[1024 * 3];
    if (sw > 1024) return;
    for (int y = 0; y < dh; y++) {
        int y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
        if (y1 <= y0) y1 = y0 + 1;
        memset(acc, 0, (size_t)sw * 3 * sizeof *acc);
        for (int j = y0; j < y1; j++) {
            const uint8_t *r = s + (size_t)j * sstride;
            for (int i = 0; i < sw * 3; i++) acc[i] += r[i];
        }
        uint8_t *o = d + (size_t)y * dstride;
        for (int x = 0; x < dw; x++) {
            int x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t b = 0, g = 0, r = 0, k = (uint32_t)((x1 - x0) * (y1 - y0));
            for (int i = x0; i < x1; i++) b += acc[i * 3], g += acc[i * 3 + 1], r += acc[i * 3 + 2];
            o[x * 3] = (uint8_t)((b + k / 2) / k), o[x * 3 + 1] = (uint8_t)((g + k / 2) / k), o[x * 3 + 2] = (uint8_t)((r + k / 2) / k);
        }
    }
}

static void fit_size(int w, int h, int bw, int bh, int *ow, int *oh)   /* as large as fits, its shape kept */
{
    if ((int64_t)w * bh > (int64_t)h * bw) *ow = bw, *oh = (int)(((int64_t)h * bw + w / 2) / w);
    else *oh = bh, *ow = (int)(((int64_t)w * bh + h / 2) / h);
    if (*ow < 1) *ow = 1;
    if (*oh < 1) *oh = 1;
}

/* ------------------------------------------------------------------ tiles */
#define TILE_SHOT_W 96                      /* a screenshot's tile: the 3 x 2 grid's box */
#define TILE_SHOT_H 72
#define TILE_BOX_W 64                       /* a box's front: the 4 x 2 grid's box (boxart.py in the app folder makes them) */
#define TILE_BOX_H 86
#define TILE_FLAG_CHOSEN 1

static void art_path(char *out, size_t n, const char *sys, const char *game, const char *ext)
{
    snprintf(out, n, "%s/art/%s/%s.%s", root_dir, sys, game, ext);
}

static int tile_flags(const char *path)     /* -1: none there */
{
    uint8_t h[12];
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int ok = fread(h, 1, 12, f) == 12 && !memcmp(h, "BTL1", 4);
    fclose(f);
    return ok ? h[8] : -1;
}

/* a picture (B G R) fit into the tile's box, as a tile file */
static int tile_write(const char *path, const uint8_t *px, int w, int h, int stride, int bw, int bh, int flags)
{
    int tw, th;
    fit_size(w, h, bw, bh, &tw, &th);
    uint8_t *small_ = malloc((size_t)tw * th * 3), *t = malloc(12 + (size_t)tw * th * 2);
    if (!small_ || !t) { free(small_), free(t); return -1; }
    pic_scale(px, w, h, stride, small_, tw, th, tw * 3);
    memcpy(t, "BTL1", 4);
    t[4] = (uint8_t)tw, t[5] = (uint8_t)(tw >> 8), t[6] = (uint8_t)th, t[7] = (uint8_t)(th >> 8);
    t[8] = (uint8_t)flags, t[9] = t[10] = t[11] = 0;
    for (int i = 0; i < tw * th; i++) {
        const uint8_t *s = small_ + i * 3;
        unsigned v = (unsigned)(s[2] & 0xf8) << 8 | (unsigned)(s[1] & 0xfc) << 3 | s[0] >> 3;
        t[12 + i * 2] = (uint8_t)v, t[13 + i * 2] = (uint8_t)(v >> 8);
    }
    char dir[600];
    snprintf(dir, sizeof dir, "%s/art", root_dir), mkdir(dir, 0755);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, mkdir(dir, 0755);
    int r = write_file(path, t, 12 + (size_t)tw * th * 2);
    free(small_), free(t);
    return r;
}

/* the screenshot just taken (RGB565): the game's tile, unless the player chose one */
static void tile_from_shot(const void *src, unsigned w, unsigned h, size_t pitch)
{
    const char *name = strrchr(game_base, '/');
    name = name ? name + 1 : game_base;
    char path[900];
    art_path(path, sizeof path, CORE_SYS, name, "shot");
    int fl = tile_flags(path);
    if (fl >= 0 && (fl & TILE_FLAG_CHOSEN)) return;
    uint8_t *px = malloc((size_t)w * h * 3);
    if (!px) return;
    for (unsigned y = 0; y < h; y++) {
        const uint16_t *s = (const uint16_t *)((const uint8_t *)src + y * pitch);
        uint8_t *d = px + (size_t)y * w * 3;
        for (unsigned x = 0; x < w; x++, d += 3) {
            unsigned c = s[x], r = c >> 11, g = (c >> 5) & 63, b = c & 31;
            d[0] = (uint8_t)(b << 3 | b >> 2), d[1] = (uint8_t)(g << 2 | g >> 4), d[2] = (uint8_t)(r << 3 | r >> 2);
        }
    }
    if (tile_write(path, px, (int)w, (int)h, (int)w * 3, TILE_SHOT_W, TILE_SHOT_H, 0) == 0) logf_("tile: %s\n", path);
    free(px);
}

/* ------------------------------------------------------------------ the menu effect */
static uint8_t fx_under[SCR_H * SCR_W * 3], fx_menu[SCR_H * SCR_W * 3], fx_old[SCR_H * SCR_W * 3], fx_slide[SCR_H * SCR_W * 3];
static int fx_bx, fx_by, fx_bw, fx_bh, fx_pending;

static double ease_out(double t) { t = 1 - t; return 1 - t * t * t; }
static inline uint8_t fx_lift(uint8_t v, unsigned k) { return (uint8_t)(v + ((255u - v) * k >> 8)); }   /* toward white, k/256 */

static void fx_wait(const uint8_t *shown)   /* a frame's time; the sound fed. Not a frame of the test's count */
{
    if (!test_frames) dsp_keep_fed();       /* tests: their sound file counts the frames */
    const char *dir = getenv("RETRO_FX_DUMP");
    if (dir) {                              /* tests: each step as a PPM */
        static int fx_n;
        char p[400];
        snprintf(p, sizeof p, "%s/fx_%03d.ppm", dir, ++fx_n);
        FILE *f = fopen(p, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
            for (int i = 0; i < SCR_W * SCR_H; i++) fputc(shown[i * 3 + 2], f), fputc(shown[i * 3 + 1], f), fputc(shown[i * 3], f);
            fclose(f);
        }
    }
    if (test_frames) return;
    double t = now_s();
    ui_next += 1.0 / 60;
    if (ui_next < t - 0.1) ui_next = t;
    while (now_s() < ui_next) {}
}

/* the game as it was (fx_under) darkening, and the box (from fx_menu): p 0 none .. 1 all */
static void fx_frame(double p)
{
    unsigned m = 256 - (unsigned)(170 * (p < 0 ? 0 : p));     /* to a third, as the menu's own darkening */
    for (int i = 0; i < SCR_W * SCR_H * 3; i++) ui_buf[i] = (uint8_t)(fx_under[i] * m >> 8);
    int cx = fx_bx + fx_bw / 2, cy = fx_by + fx_bh / 2;
    if (p <= 0) ;
    else if (p < 0.35) {                    /* the line */
        int lw = (int)(fx_bw * ease_out(p / 0.35)) & ~1;
        if (lw < 6) lw = 6;
        for (int y = cy - 2; y < cy + 2; y++) {
            unsigned k = y == cy - 1 || y == cy ? 256 : 110;
            uint8_t *o = ui_buf + (y * SCR_W + cx - lw / 2) * 3;
            for (int i = 0; i < lw * 3; i++) o[i] = fx_lift(o[i], k);
        }
    } else {                                /* it opens, and the glow goes */
        double v = ease_out((p - 0.35) / 0.65);
        int h = (int)(fx_bh * v + 0.5);
        h = h < 2 ? 2 : h > fx_bh ? fx_bh : h;
        unsigned k = (unsigned)(200 * (1 - v));
        for (int r = 0; r < h; r++) {
            const uint8_t *s = fx_menu + ((fx_by + r * fx_bh / h) * SCR_W + fx_bx) * 3;
            uint8_t *o = ui_buf + ((cy - h / 2 + r) * SCR_W + fx_bx) * 3;
            if (k) for (int i = 0; i < fx_bw * 3; i++) o[i] = fx_lift(s[i], k);
            else memcpy(o, s, (size_t)fx_bw * 3);
        }
    }
    present_buf(ui_buf, 0, SCR_H);
    fx_wait(ui_buf);
}

/* the picture on the screen, as it is (before the menu: fx_under) */
static void fx_grab_to(uint8_t *to)
{
    for (int y = 0; y < SCR_H; y++) {
        const uint8_t *s = fb + y * fb_stride;
        uint8_t *d = to + y * SCR_W * 3;
        if (fb_bpp == 2)
            for (int i = 0; i < SCR_W; i++, s += 2, d += 3) {
                unsigned v = s[0] | s[1] << 8;
                d[0] = (uint8_t)((v & 0x1f) << 3), d[1] = (uint8_t)((v >> 3) & 0xfc), d[2] = (uint8_t)((v >> 8) & 0xf8);
            }
        else memcpy(d, s, SCR_W * 3);
    }
}
static void fx_grab(void) { fx_grab_to(fx_under); }

/* the wipe: fx_old (the screen as it was, or slide_have_old: a picture the last
   program left, see slide_load) goes, src comes; dir 1 from the right, -1 from the left */
static void slide_run(int dir, const uint8_t *src)
{
    if (!app_fx) { slide_have_old = 0; return; }
    if (!slide_have_old) fx_grab_to(fx_old);
    slide_have_old = 0;
    enum { N = 12 };
    for (int i = 1; i < N; i++) {
        int off = (int)(ease_out(i / (double)N) * SCR_W + 0.5);
        for (int y = 0; y < SCR_H; y++) {
            uint8_t *o = fx_slide + y * SCR_W * 3;
            const uint8_t *a = fx_old + y * SCR_W * 3, *b = src + y * SCR_W * 3;
            if (dir > 0) memcpy(o, a + off * 3, (size_t)(SCR_W - off) * 3), memcpy(o + (SCR_W - off) * 3, b, (size_t)off * 3);
            else memcpy(o, b + (SCR_W - off) * 3, (size_t)off * 3), memcpy(o + off * 3, a, (size_t)(SCR_W - off) * 3);
        }
        present_buf(fx_slide, 0, SCR_H);
        fx_wait(fx_slide);
    }
}

/* Between programs (the system list and a system's game list are different
   programs, emu.gpe runs one after the other, and the screen is cleared between):
   the one leaving keeps its last picture in RETRO_PIC (a file in RAM, emu.gpe
   names it); the next, started with RETRO_SLIDE=1 or -1, slides from it. */
static void slide_save(void)
{
    const char *p = getenv("RETRO_PIC");
    if (!p || !*p || !app_fx) return;
    FILE *f = fopen(p, "wb");
    if (!f) return;
    if (fwrite(ui_buf, 1, sizeof ui_buf, f) != sizeof ui_buf) logf_("can't keep the picture in %s\n", p);
    fclose(f);
}
static void slide_load(void)                /* at the start */
{
    const char *p = getenv("RETRO_PIC"), *d = getenv("RETRO_SLIDE");
    int dir = d ? atoi(d) : 0;
    unsetenv("RETRO_SLIDE");                /* not for programs started from this one (a game's restart) */
    if (!dir || !p || !*p || !app_fx) return;
    FILE *f = fopen(p, "rb");
    if (!f) return;
    if (fread(fx_old, 1, sizeof fx_old, f) == sizeof fx_old) slide_have_old = 1, slide_next = dir > 0 ? 1 : -1;
    fclose(f);
}

static void fx_box(int x, int y, int w, int h)  /* where the menu's box is, on the screen */
{
    fx_bx = x < 0 ? 0 : x, fx_by = y < 0 ? 0 : y;
    fx_bw = x + w > SCR_W ? SCR_W - fx_bx : w, fx_bh = y + h > SCR_H ? SCR_H - fx_by : h;
}

/* the menu, drawn in ui_buf: shown through the effect the first time (fx_pending), else as it is */
static void fx_present(void)
{
    if (!fx_pending) { present(0, SCR_H); return; }   /* back from Settings or Photos: it slides */
    fx_pending = 0;
    memcpy(fx_menu, ui_buf, sizeof fx_menu);
    enum { N = 10 };
    for (int i = 1; i < N; i++) fx_frame(i / (double)N);
    memcpy(ui_buf, fx_menu, sizeof fx_menu);
    present_buf(ui_buf, 0, SCR_H);
}

static void fx_close(void)                  /* the box goes back into its line; the game, as it was */
{
    if (!app_fx) return;
    memcpy(fx_menu, ui_buf, sizeof fx_menu);
    enum { N = 8 };
    for (int i = 1; i <= N; i++) fx_frame(1 - i / (double)N);
}

/* ------------------------------------------------------------------ the viewer */
typedef struct { char *name; time_t when; } Photo;
static int photo_newer(const void *x, const void *y)
{
    const Photo *a = x, *b = y;
    return a->when != b->when ? (a->when < b->when ? 1 : -1) : strcasecmp(b->name, a->name);
}

static int photos_scan(const char *prefix, Photo **out)    /* photo/<prefix>*.png, newest first */
{
    int n = 0;
    size_t pl = strlen(prefix);
    DIR *d = opendir(photo_dir);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !dot || strcasecmp(dot, ".png") || strncmp(e->d_name, prefix, pl)) continue;
        char p[900];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", photo_dir, e->d_name);
        if (stat(p, &st)) continue;
        Photo *l = realloc(*out, (size_t)(n + 1) * sizeof **out);
        if (!l) break;
        *out = l, l[n].name = strdup(e->d_name), l[n].when = st.st_mtime, n++;
    }
    if (d) closedir(d);
    if (n) qsort(*out, (size_t)n, sizeof **out, photo_newer);
    return n;
}

static void photos_free(Photo *l, int n) { for (int i = 0; i < n; i++) free(l[i].name); free(l); }

static void photo_show(const Pic *p)        /* as large as fits: small ones in whole steps, so their pixels stay square */
{
    memset(ui_buf, 0, sizeof ui_buf);
    int k = p->w <= SCR_W && p->h <= SCR_H ? (SCR_W / p->w < SCR_H / p->h ? SCR_W / p->w : SCR_H / p->h) : 0, w, h;
    if (k >= 1) w = p->w * k, h = p->h * k;
    else fit_size(p->w, p->h, SCR_W, SCR_H, &w, &h);
    pic_scale(p->px, p->w, p->h, p->w * 3, ui_buf + ((SCR_H - h) / 2 * SCR_W + (SCR_W - w) / 2) * 3, w, h, SCR_W * 3);
}

static void shade(int y, int h)             /* the info bar's ground: the picture, darkened under C_BG */
{
    uint8_t *p = ui_buf + y * SCR_W * 3;
    const uint8_t bg[3] = {C_BG & 255, C_BG >> 8 & 255, C_BG >> 16};
    for (int i = 0; i < SCR_W * h * 3; i++) p[i] = (uint8_t)((p[i] * 40 + bg[i % 3] * 216) >> 8);
}

/* this game's screenshots; returns -1 if the test run ended in here */
static int photo_viewer(void)
{
    const char *base = strrchr(game_base, '/');
    base = base ? base + 1 : game_base;
    char prefix[610], note[60] = "";
    snprintf(prefix, sizeof prefix, "%s ", base);
    Photo *l = NULL;
    int n = photos_scan(prefix, &l), at = 0, load = 1, bar = 1, asking = 0, end = 0;
    Pic pic = {0};
    ui_next = now_s();
    for (;;) {
        if (!ui_begin()) { end = -1; break; }
        if (asking) {                       /* "delete this one?": B deletes, anything else keeps it */
            if (pressed & K_B) {
                char p[900];
                snprintf(p, sizeof p, "%s/%s", photo_dir, l[at].name);
                if (unlink(p)) snprintf(note, sizeof note, "Could not delete it"), logf_("delete %s: %s\n", p, strerror(errno));
                else {
                    logf_("deleted %s\n", p);
                    sync();
                    photos_free(l, n), l = NULL;
                    n = photos_scan(prefix, &l);
                    if (at >= n) at = n - 1;
                    if (at < 0) at = 0;
                    snprintf(note, sizeof note, "Deleted");
                }
                asking = 0, load = 1, pressed = repeat = 0;
            } else if (pressed & (K_A | K_X | K_Y | K_HOME | K_L | K_R) || (repeat & K_DIRS)) asking = 0, load = 1, pressed = repeat = 0;
        }
        if (pressed & (K_Y | K_HOME)) break;
        if (n && !asking) {
            int step = (repeat & (K_RIGHT | K_DOWN | K_R)) ? 1 : (repeat & (K_LEFT | K_UP | K_L)) ? n - 1 : 0;
            if (step && n > 1) at = (at + step) % n, load = 1, note[0] = 0;
            if (pressed & K_B) bar = !bar, load = 1;
            if (pressed & K_X) asking = 1, load = 1;
            if ((pressed & K_A) && pic.px) {
                char path[900];
                art_path(path, sizeof path, CORE_SYS, base, "shot");
                if (tile_write(path, pic.px, pic.w, pic.h, pic.w * 3, TILE_SHOT_W, TILE_SHOT_H, TILE_FLAG_CHOSEN) == 0)
                    snprintf(note, sizeof note, "The game list shows this one"), logf_("chosen: %s for %s\n", l[at].name, path);
                else snprintf(note, sizeof note, "Could not save it");
                bar = 1, load = 1;
            }
        }
        if (load) {
            on_ui();
            if (!n) {
                ui_frame("Photos", "Screenshot, in this menu, takes one", "Y back");
                text(8, 40, "No screenshots of this game yet.", C_TEXT);
            } else {
                static int shown = -1;
                static char shown_name[300];
                if (!pic.px || shown != at || strcmp(shown_name, l[at].name)) {
                    char p[900];
                    snprintf(p, sizeof p, "%s/%s", photo_dir, l[at].name);
                    pic_free(&pic);
                    if (!png_load(p, &pic)) logf_("can't read %s\n", p);
                    shown = at, snprintf(shown_name, sizeof shown_name, "%s", l[at].name);
                }
                if (pic.px) photo_show(&pic);
                else memset(ui_buf, 0, sizeof ui_buf), text(8, 100, "This picture can't be read", C_WARN);
                if (asking) {
                    int x = 30, y = 80, w = SCR_W - 60, h = 64;
                    fill(x, y, w, h, C_BG), fill(x, y, w, 1, C_WARN), fill(x, y + h - 1, w, 1, C_WARN);
                    text(x + 10, y + 8, "Delete this picture?", C_TEXT);
                    text_f(0, x + 10, y + 28, l[at].name, C_DIM, x + 10, x + w - 8);
                    small(x + 10, y + 44, "B delete   Y keep it", C_HEAD);
                } else if (bar) {
                    char t[40];
                    shade(SCR_H - 28, 28);
                    snprintf(t, sizeof t, "%d/%d", at + 1, n);
                    int tx = SCR_W - 6 - (int)strlen(t) * 6;
                    text_f(0, 6, SCR_H - 26, note[0] ? note : l[at].name, note[0] ? C_HEAD : C_TEXT, 6, tx - 6);
                    small(tx, SCR_H - 26, t, C_DIM);
                    small(6, SCR_H - 13, "A grid picture  X delete  B hide  Y back", C_DIM);
                }
            }
            present(0, SCR_H);
            load = 0;
        }
        ui_end();
    }
    pic_free(&pic);
    photos_free(l, n);
    return end;
}
