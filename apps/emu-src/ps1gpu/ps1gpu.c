/* ps1gpu: the PS1 emulator's GPU helper (p1gl.h says how it works).
 *
 * The emulator (ps1.bin) starts it as "ps1gpu.bin FD", FD its end of a socket
 * pair. It sets up GPH's OpenGL ES library off screen (glport.c's
 * glport_offscreen: the emulator keeps the display), makes the buffer objects
 * and textures, finds where they and GL's picture are in the chip's memory,
 * says so (p1gl_hello), then draws each frame it's sent into that one picture
 * (it never swaps).
 * It ends when the emulator closes its end.
 *
 * Built like gputest (gputest-src/build.sh): the firmware's glibc and GL,
 * gputest's hand-written declarations (glapi.h) and porting layer (glport.c).
 */
#include "../../gputest-src/glapi.h"
#include "p1gl.h"

#define GL_RGBA 0x1908
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define M1D_PHYS 0x06000000u
#define M1D_BYTES (8u << 20)
#define M2D_PHYS 0x06800000u
#define M2D_BYTES (24u << 20)

extern int glport_offscreen;
int mkdir(const char *path, unsigned mode);
extern void *m1d, *m2d;

void say(const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b + 8, sizeof b - 8, fmt, ap);
    va_end(ap);
    memcpy(b, "ps1gpu: ", 8);
    n += 8;
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    if (n > 8) (void)!write(1, b, (size_t)n);
}

long long now_us(void)
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (long long)t.tv_sec * 1000000 + t.tv_usec;
}

int *__errno_location(void);
struct pollfd { int fd; short events, revents; };
int poll(struct pollfd *p, unsigned long n, int ms);

/* the emulator waiting for a frame: SIGUSR1 (10). GL's waits for the chip
   are GLESOAL_Sleep(0), a whole 10 ms kernel tick each (DESIGN_RULES: the
   helper took 12-17 ms a frame on 1-6 ms of CPU, device 2026-12-14); while
   the emulator waits they spin instead, as they cost it nothing then */
extern volatile int oal_hurry;
static unsigned hurried;
static void on_hurry(int sig) { (void)sig; oal_hurry = 1, hurried++; }

static int io(int fd, void *b, size_t n, int out)
{
    uint8_t *p = b;
    while (n) {
        ssize_t r = out ? write(fd, p, n) : read(fd, p, n);
        if (r < 0 && *__errno_location() == 4) continue;     /* EINTR: the signal */
        if (r <= 0) return 0;
        p += r, n -= (size_t)r;
    }
    return 1;
}

static EGLDisplay dpy;
static EGLSurface surf;
/* GL's pictures. GPH's library keeps one surface (a second
   eglCreateWindowSurface hands back the first: device, 2026-12-14), a
   GLES_Surface with three color buffers that eglSwapBuffers turns through.
   Read from its code: +4 the buffer drawn in; from +8 a 40-byte record each
   (GLESOAL_Malloc2D's); BufferSwap gives GLESHAL_SetDisplayBuffer a record's
   words 5, 6 (halved) and 7 and the surface's word 46; CreateSurface makes a
   record with GLESOAL_Malloc2D(0, word 42, word 43, 512, 256, record). So:
   a fourth made the same way, and each picked by that call, with no swap
   (which waits for the display and turns the buffers on its own). */
void GLESHAL_SetDisplayBuffer(uint32_t a, uint32_t b, uint32_t c, uint32_t d);
int GLESOAL_Malloc2D(uint32_t type, uint32_t w, uint32_t h, uint32_t ax, uint32_t ay, void *rec);
static uint32_t buf_rec[P1GL_NPIC][10];
static int nsurf;
static void use_buffer(int k)
{
    uint32_t *sf = (uint32_t *)surf;
    if (k < 3) sf[1] = (uint32_t)k;
    GLESHAL_SetDisplayBuffer(buf_rec[k][5], buf_rec[k][6] >> 1, buf_rec[k][7], sf[46]);
}
#define GL_SCISSOR_TEST 0x0C11
#define GL_ONE_MINUS_DST_COLOR 0x0307
void glScissor(GLint x, GLint y, GLsizei w, GLsizei h);
static EGLContext ctx;

static int gl_start(void)
{
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (!eglInitialize(dpy, &major, &minor)) { say("eglInitialize failed: 0x%x\n", eglGetError()); return 0; }
    static const EGLint want[] = {EGL_RED_SIZE, 5, EGL_GREEN_SIZE, 6, EGL_BLUE_SIZE, 5,
                                  EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, want, &cfg, 1, &n) || n < 1)
        if (!eglGetConfigs(dpy, &cfg, 1, &n) || n < 1) { say("no EGL config\n"); return 0; }
    void *win = calloc(1, 16384);            /* GPH's OS_CreateWindow: 16 KB of nothing */
    surf = eglCreateWindowSurface(dpy, cfg, win, 0);
    if (surf == EGL_NO_SURFACE) { say("eglCreateWindowSurface failed: 0x%x\n", eglGetError()); return 0; }
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, 0);
    if (ctx == EGL_NO_CONTEXT) { say("eglCreateContext failed: 0x%x\n", eglGetError()); return 0; }
    if (!eglMakeCurrent(dpy, surf, surf, ctx)) { say("eglMakeCurrent failed: 0x%x\n", eglGetError()); return 0; }
    uint32_t *sf = (uint32_t *)surf;
    for (int i = 0; i < 3; i++) memcpy(buf_rec[i], (uint8_t *)surf + 8 + 40 * i, 40);
    nsurf = 3;
    say("GL's surface: drawing in buffer %u, %u x %u bytes, %u; buffers' records:\n",
        (unsigned)sf[1], (unsigned)sf[42], (unsigned)sf[43], (unsigned)sf[46]);
    if (sf[1] > 2 || sf[42] < 640 || sf[42] > 4096 || sf[43] < 240 || sf[43] > 1024) {
        say("  not as expected: one picture only\n");
        nsurf = 1;
        return 1;
    }
    if (GLESOAL_Malloc2D(0, sf[42], sf[43], 512, 256, buf_rec[3])) nsurf = 4;
    else say("  a fourth: GLESOAL_Malloc2D failed\n");
    for (int i = 0; i < nsurf; i++) {
        say("  %d:", i);
        for (int k = 0; k < 10; k++) say(" %08x", (unsigned)buf_rec[i][k]);
        say("\n");
    }
    return 1;
}

static void gl_end(void)
{
    if (!dpy) return;
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (ctx) eglDestroyContext(dpy, ctx);
    if (surf) eglDestroySurface(dpy, surf);
    eglTerminate(dpy);
}

/* the textures: each made with a marker in texels (0, 0) and (1, 0), then
   found at a tile's start in the 2D memory, as stored or as ARGB1555 */
static GLuint tex[P1GL_NTEX];
static uint16_t to1555(uint16_t v) { return (uint16_t)((v & 1) << 15 | v >> 1); }
static int find_textures(struct p1gl_hello *h)
{
    /* as many as GL makes, up to P1GL_NTEX: 8 were too few for Mega Man Legends'
       rooms, which use more (texture page, palette) pairs a frame than 24 slots
       (device, 2026-12-14) */
    int made = 0;
    glGenTextures(P1GL_NTEX, tex);
    while (glGetError()) {}
    for (int i = 0; i < P1GL_NTEX; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, P1GL_TEX, P1GL_TEX, 0, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 0);
        uint16_t mk[2] = {(uint16_t)(0xA5A0 + i * 2), (uint16_t)(0x5A50 + i * 2)};    /* alpha bit 0 */
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, mk);
        if (glGetError()) break;
        made++;
    }
    glFinish();
    int found[2] = {0, 0};
    uint32_t at[2][P1GL_NTEX] = {{0}};
    static uint32_t page[1024];
    for (unsigned k = 0; k < M2D_BYTES / 2048; k += 2) {
        memcpy(page, (uint8_t *)m2d + k * 2048, 4096);
        for (int half = 0; half < 2; half++) {
            uint16_t a = (uint16_t)page[half * 512], b = (uint16_t)(page[half * 512] >> 16);
            for (int f = 0; f < 2; f++)
                for (int i = 0; i < made; i++) {
                    uint16_t m0 = (uint16_t)(0xA5A0 + i * 2), m1 = (uint16_t)(0x5A50 + i * 2);
                    if (f) m0 = to1555(m0), m1 = to1555(m1);
                    if (a == m0 && b == m1 && !at[f][i]) at[f][i] = M2D_PHYS + (k + half) * 2048, found[f]++;
                }
        }
    }
    int f = found[1] > found[0];
    say("textures: %d made; %d found as stored, %d as ARGB1555\n", made, found[0], found[1]);
    int n = 0;
    while (n < made && at[f][n]) n++;
    if (n < 8) return 0;
    h->ntex = n;
    h->fmt = f ? P1GL_FMT_ARGB1555 : P1GL_FMT_RGBA5551;
    memcpy(h->tex_phys, at[f], sizeof h->tex_phys);
    return 1;
}

/* the buffer objects: made with a marker in the first vertex, found in the 1D memory */
static GLuint vbo[2];
static int find_buffers(struct p1gl_hello *h)
{
    p1gl_vertex *v = calloc(P1GL_VMAX, sizeof *v);
    if (!v) return 0;
    glGenBuffers(2, vbo);
    for (int b = 0; b < 2; b++) {
        v[0].x = 0x7a11, v[0].y = (int16_t)(0x3c5e + b), v[0].u = 0x1357, v[0].v = 0x2468;
        glBindBuffer(GL_ARRAY_BUFFER, vbo[b]);
        glBufferData(GL_ARRAY_BUFFER, P1GL_VMAX * sizeof *v, v, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glFinish();
    free(v);
    static uint32_t chunk[1024];
    for (unsigned p = 0; p < M1D_BYTES / 4096; p++) {
        memcpy(chunk, (uint8_t *)m1d + p * 4096, 4096);
        for (int i = 0; i < 1023; i++)
            if ((chunk[i] & 0xfffeffffu) == 0x3c5e7a11u && chunk[i + 1] == 0x24681357u) {
                int b = chunk[i] >> 16 & 1;
                if (!h->vbo_phys[b]) h->vbo_phys[b] = M1D_PHYS + p * 4096 + i * 4;
            }
    }
    say("vertex buffers at 0x%08x, 0x%08x\n", (unsigned)h->vbo_phys[0], (unsigned)h->vbo_phys[1]);
    return h->vbo_phys[0] && h->vbo_phys[1];
}

/* GL's pictures: cleared to a color, the corner of the 2D memory's tile starts that hold it */
/* (the tile starts that change between two clears of the picture drawn in;
   not glReadPixels' color: which buffer it reads is the library's business) */
#define NBAND ((int)(M2D_BYTES / 131072))
static uint16_t starts[NBAND * 64];
static void clear_to(int r, int g, int b)
{
    glClearColorx(r * 257, g * 257, b * 257, 65536);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
}
static uint32_t find_picture(int k)
{
    volatile uint16_t *m = m2d;
    clear_to(200, 16, 8);
    for (int i = 0; i < NBAND * 64; i++) starts[i] = m[i * 1024];
    clear_to(8, 16, 200);
    int row0 = 999, col0 = 99, n = 0;
    for (int i = 0; i < NBAND * 64; i++)
        if (m[i * 1024] != starts[i]) {
            n++;
            if (i / 64 < row0) row0 = i / 64;
            if (i % 64 < col0) col0 = i % 64;
        }
    say("picture %d: %d tile starts changed by a clear, from tile row %d, column %d\n", k, n, row0, col0);
    return n >= 70 && n <= 90 ? M2D_PHYS + (uint32_t)row0 * 131072 + (uint32_t)col0 * 2048 : 0;
}

/* ---- where a pixel and a texel really are inside a 32x32 tile ----
   GPU test 7 only checked the picture's corners; on the device Mega Man
   Legends came out with its columns scrambled (2026-12-14). So, at each
   start: one-pixel stripes coded with their column, then their row, drawn
   and read back from GL's picture; then a texture written with coded
   texels in the expected order, drawn 1:1 and read back. */
#define PW 320
#define PH 240
static uint16_t probe_a[80 * 1024], probe_b[80 * 1024];   /* 10 x 8 tiles, as read */
static void read_tiles(uint32_t phys, uint16_t *out)
{
    for (int ty = 0; ty < 8; ty++)
        for (int tx = 0; tx < 10; tx++)
            memcpy(out + (ty * 10 + tx) * 1024, (uint8_t *)m2d + (phys - M2D_PHYS) + ty * 131072 + tx * 2048, 2048);
}

static void stripes(int across)
{
    static int16_t v[PW * 12];
    static uint8_t c[PW * 24];
    int n = across ? PH : PW;
    for (int i = 0; i < n; i++) {
        int x0 = across ? 0 : i, y0 = across ? i : 0, x1 = across ? PW : i + 1, y1 = across ? i + 1 : PH;
        int16_t q[12] = {x0, y0, x1, y0, x0, y1, x1, y0, x1, y1, x0, y1};
        memcpy(v + i * 12, q, sizeof q);
        int r5 = i & 31, g6 = i >> 5;
        for (int k = 0; k < 6; k++) {
            uint8_t *p = c + (i * 6 + k) * 4;
            p[0] = (uint8_t)(r5 << 3 | r5 >> 2), p[1] = (uint8_t)(g6 << 2 | g6 >> 4), p[3] = 255;
            p[2] = across ? 255 : 0;           /* rows blue 31, columns 0: which pass a picture holds */
        }
    }
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, c);
    glDrawArrays(GL_TRIANGLES, 0, n * 6);
}

static int decode565(uint16_t w) { return (w >> 5 & 63) << 5 | w >> 11; }   /* the stripes' code */

/* idx[] from coordinates read per word of tile (0,0); then every tile checked */
static int build_map(const char *what, const uint16_t *xs, const uint16_t *ys, uint16_t *idx)
{
    static uint8_t seen[1024];
    static uint16_t m[1024];
    memset(seen, 0, sizeof seen);
    int bad = 0;
    for (int i = 0; i < 1024; i++) {
        int x = xs[i], y = ys[i];
        if (x >= 32 || y >= 32 || seen[y * 32 + x]) { bad++; continue; }
        seen[y * 32 + x] = 1, m[y * 32 + x] = (uint16_t)i;
    }
    if (!bad) memcpy(idx, m, sizeof m);
    /* how the word's place is made from x and y: each of its 10 bits' pixel */
    char bits[120] = "", *p = bits;
    for (int b = 0; b < 10; b++)
        p += snprintf(p, (size_t)(bits + sizeof bits - p), " %d,%d", xs[1 << b], ys[1 << b]);
    int same = !bad;
    for (int k = 0; k < 1024 && same; k++)
        if (m[k] != p1gl_def_idx(k & 31, k >> 5)) same = 0;
    say("%s: inside a tile, word bits 0-9 hold pixel%s; %s\n", what, bits,
        bad ? "not a 32x32 tile: the old guess kept" : same ? "as guessed" : "NOT as guessed: measured order used");
    return !bad;
}

/* a pass drawn into both pictures (drawn, finished, swapped: twice); the
   first device run of the probe found a pass in neither picture, the next in
   the picture not expected (2026-12-14) */
static void tex_quad(int unused);
static void twice(void (*draw)(int), int arg)
{
    for (int k = 0; k < 2; k++) {           /* no swaps now: both times into surface 0's picture */
        draw(arg);
        glFinish();
    }
}

/* both pictures read (for the dump: raw[slot], raw[slot + 1]); the one whose tile
   (0, 0) passes ok() into out */
static uint16_t raw[4][80 * 1024];
static int pick(struct p1gl_hello *h, int slot, int (*ok)(const uint16_t *), uint16_t *out)
{
    for (int p = 0; p < 1; p++) read_tiles(h->pic_phys[p], raw[slot + p]);
    for (int p = 0; p < 1; p++)
        if (ok(raw[slot + p])) { memcpy(out, raw[slot + p], sizeof raw[0]); return p; }
    return -1;
}
/* tile (0, 0) of a stripes pass: every word a code under 32, blue 0 (columns) or 31 (rows) */
static int ok_stripes(const uint16_t *t, int blue)
{
    for (int i = 0; i < 1024; i++)
        if ((t[i] & 31) != blue || decode565(t[i]) >= 32) return 0;
    return 1;
}
static int ok_cols(const uint16_t *t) { return ok_stripes(t, 0); }
static int ok_rows(const uint16_t *t) { return ok_stripes(t, 31); }
static int ok_tex(const uint16_t *t)        /* texels of tile (0, 0): green 0, blue the row, mostly not 31 */
{
    int n = 0;
    for (int i = 0; i < 1024; i++) n += (t[i] >> 5 & 63) == 0 && (t[i] & 31) != 31;
    return n > 900;
}

static void tex_quad(int unused)
{
    (void)unused;
    static int16_t qv[12] = {0, 0, PW, 0, 0, PH, PW, 0, PW, PH, 0, PH};
    static uint8_t qc[24];
    memset(qc, 255, sizeof qc);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, qv);
    glTexCoordPointer(2, GL_SHORT, 0, qv);  /* texel = pixel (the texture matrix is 1/512) */
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, qc);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

/* does white drawn with GL_ONE_MINUS_DST_COLOR (P1GL_INV) give 1 - B? A
   clear, then a quad over it, compared with a clear to the inverse: the
   word at picture 0's first tile start */
static int test_invert(struct p1gl_hello *h)
{
    volatile uint16_t *w = (volatile uint16_t *)((uint8_t *)m2d + (h->pic_phys[0] - M2D_PHYS));
    use_buffer(0);
    glViewport(0, 0, 320, 240);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthox(0, 320 << 16, 240 << 16, 0, -65536, 65536);
    glMatrixMode(GL_MODELVIEW);
    clear_to(55, 155, 207);
    uint16_t want = w[0];
    clear_to(200, 100, 48);
    uint16_t before = w[0];
    static const int16_t v[12] = {0, 0, 320, 0, 0, 240, 320, 0, 320, 240, 0, 240};
    static uint8_t c[24];
    memset(c, 255, sizeof c);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, c);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ZERO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glFinish();
    uint16_t got = w[0];
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    /* every bit flipped (the device: c305 gave 3cfa, 2026-12-14), or each
       5-6-5 channel within 1 of the inverse's clear (its colors rounded) */
    int ok = got == (uint16_t)~before;
    if (!ok) {
        int d[3] = {(got >> 11) - (want >> 11), (got >> 5 & 63) - (want >> 5 & 63), (got & 31) - (want & 31)};
        ok = d[0] >= -1 && d[0] <= 1 && d[1] >= -1 && d[1] <= 1 && d[2] >= -1 && d[2] <= 1;
    }
    say("invert: %04x drawn over with white as 1 - B gave %04x, the inverse cleared is %04x: %s\n", before, got, want,
        ok && before != want ? "works (subtract exact)" : "not (subtract approximated)");
    return ok && before != want;
}

static void probe_layout(struct p1gl_hello *h)
{
    long long t0 = now_us();
    for (int k = 0; k < 1024; k++) h->pic_idx[k] = h->tex_idx[k] = p1gl_def_idx(k & 31, k >> 5);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthox(0, PW << 16, PH << 16, 0, -65536, 65536);
    glMatrixMode(GL_MODELVIEW);
    glViewport(0, 0, PW, PH);
    glDisable(GL_BLEND);

    /* columns (blue 0), then rows (blue 31) */
    twice(stripes, 0);
    int pc = pick(h, 0, ok_cols, probe_a);
    twice(stripes, 1);
    int pr = pick(h, 2, ok_rows, probe_b);
    say("probe: the columns found in picture %d, the rows in picture %d (-1: in neither)\n", pc, pr);
    int pic_ok = 0;
    if (pc >= 0 && pr >= 0) {
        static uint16_t xs[1024], ys[1024];
        for (int i = 0; i < 1024; i++) xs[i] = (uint16_t)decode565(probe_a[i]), ys[i] = (uint16_t)decode565(probe_b[i]);
        pic_ok = build_map("GL's picture", xs, ys, h->pic_idx);
    }
    if (pic_ok) {
        int off = 0, checked = 0;            /* every tile the same way? */
        for (int t = 0; t < 80; t++)
            for (int i = 0; i < 1024; i++) {
                int x = decode565(probe_a[t * 1024 + i]), y = decode565(probe_b[t * 1024 + i]);
                int ex = (t % 10) * 32, ey = (t / 10) * 32;
                if (ey + 32 > PH && (y < ey || y >= PH)) continue;   /* below the picture's 240 rows */
                checked++;
                if (x < ex || x >= ex + 32 || y < ey || y >= ey + 32 || h->pic_idx[(y - ey) * 32 + (x - ex)] != i) off++;
            }
        say("GL's picture: %d of %d pixels elsewhere than tile (0, 0) says\n", off, checked);
    } else {                                /* for a look at home: both pictures after each pass */
        mkdir("logs", 0755);
        int fd = open("logs/ps1gpu_probe.bin", 01 | 0100 | 01000, 0644);   /* O_WRONLY | O_CREAT | O_TRUNC */
        if (fd >= 0) {
            int ok = io(fd, raw, sizeof raw, 1);
            close(fd);
            if (ok) say("probe: the pictures as read are in logs/ps1gpu_probe.bin (columns: picture 0, 1; rows: 0, 1)\n");
        }
    }

    /* a texture written in the expected order: texel (X, Y) coded, drawn 1:1 */
    if (h->fmt == P1GL_FMT_RGBA5551 && pic_ok) {
        uint8_t *tm = (uint8_t *)m2d + (h->tex_phys[0] - M2D_PHYS);
        static uint16_t t[1024];
        for (int ty = 0; ty < 8; ty++)
            for (int tx = 0; tx < 10; tx++) {
                for (int y = 0; y < 32; y++)
                    for (int x = 0; x < 32; x++) {
                        int X = tx * 32 + x, Y = ty * 32 + y, g5 = (X >> 5 & 3) | (Y >> 5 & 7) << 2;
                        t[p1gl_def_idx(x, y)] = (uint16_t)((X & 31) << 11 | g5 << 6 | (Y & 31) << 1 | 1);
                    }
                memcpy(tm + ty * 131072 + tx * 2048, t, 2048);
            }
        twice(tex_quad, 0);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        int pt = pick(h, 0, ok_tex, probe_a);
        if (pt < 0) say("textures: the texture pass found in neither picture: the old guess kept\n");
        else {
            /* pixel (x, y) = texel (x, y) as the chip reads it; it showed the code of (X, Y),
               which we had put at the expected place of (X, Y): that's (x, y)'s real place */
            int toff = 0;
            static uint16_t px[1024], py[1024];   /* per word of the texture's tile: the texel the chip took it for */
            for (int k = 0; k < 1024; k++) px[k] = py[k] = 99;
            for (int k = 0; k < 1024; k++) {
                uint16_t w = probe_a[h->pic_idx[k]];
                int X = w >> 11, Y = w & 31, g = w >> 5 & 63, x = k & 31, y = k >> 5;
                if (g >> 1 || X != x || Y != y) toff++;
                if (g >> 1) continue;            /* from another tile */
                px[p1gl_def_idx(X, Y)] = (uint16_t)x, py[p1gl_def_idx(X, Y)] = (uint16_t)y;
            }
            say("textures: %d of 1024 texels of tile (0, 0) drawn from elsewhere than expected\n", toff);
            if (toff && !build_map("textures", px, py, h->tex_idx))
                for (int k = 0; k < 1024; k++) h->tex_idx[k] = p1gl_def_idx(k & 31, k >> 5);
        }
    }

    glClearColorx(0, 0, 0, 65536);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    say("layout probe: %lld ms\n", (now_us() - t0) / 1000);
}

static int set_up(struct p1gl_hello *h)
{
    glport_offscreen = 1;
    if (!gl_start()) return snprintf(h->msg, sizeof h->msg, "GL didn't start"), 0;
    glDisable(GL_DITHER);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ALPHA_TEST);
    glAlphaFuncx(GL_GREATER, 0);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    if (!find_textures(h)) return snprintf(h->msg, sizeof h->msg, "textures not found"), 0;
    if (!find_buffers(h)) return snprintf(h->msg, sizeof h->msg, "vertex buffers not found"), 0;
    glViewport(0, 0, 320, 240);
    /* each buffer's picture */
    h->npic = 0;
    for (int k = 0; k < nsurf; k++) {
        use_buffer(k);
        uint32_t a = find_picture(k);
        int dup = !a;
        for (int i = 0; i < h->npic; i++) dup |= h->pic_phys[i] == a;
        if (dup) { say("buffer %d: its picture not found apart from the others: not used\n", k); break; }
        h->pic_phys[h->npic++] = a;
    }
    nsurf = h->npic ? h->npic : 1;
    use_buffer(0);
    glClearColorx(0, 0, 0, 65536);
    say("%d pictures, GL's buffers, drawn without swaps\n", h->npic);
    for (int i = 0; i < h->npic; i++) say("  picture %d at 0x%08x\n", i, (unsigned)h->pic_phys[i]);
    if (!h->npic) return snprintf(h->msg, sizeof h->msg, "GL's pictures not found"), 0;
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glScalex(65536 / P1GL_TEX, 65536 / P1GL_TEX, 65536);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    probe_layout(h);
    h->invert = test_invert(h);
    /* every picture black to start with */
    for (int k = nsurf - 1; k >= 0; k--) {
        use_buffer(k);
        glViewport(0, 0, 320, 240);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
    }
    glEnable(GL_SCISSOR_TEST);
    return 1;
}

static void blend(int b)
{
    static const GLenum s[6] = {GL_ONE, GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_SRC_ALPHA, GL_ONE_MINUS_DST_COLOR};
    static const GLenum d[6] = {GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ZERO};
    static int on;
    if (b < 0 || b > P1GL_INV) b = P1GL_OPAQUE;
    if (b == P1GL_OPAQUE) { if (on) glDisable(GL_BLEND), on = 0; return; }
    if (!on) glEnable(GL_BLEND), on = 1;
    glBlendFunc(s[b], d[b]);
}

int main(int argc, char **argv)
{
    int fd = 0;
    for (const char *p = argc > 1 ? argv[1] : ""; *p >= '0' && *p <= '9'; p++) fd = fd * 10 + (*p - '0');
    if (fd < 3) { say("usage: ps1gpu.bin FD (the emulator starts it)\n"); return 2; }
    signal(10, on_hurry);
    long long t0 = now_us();
    static struct p1gl_hello h;
    h.magic = P1GL_MAGIC;
    h.ok = set_up(&h);
    say("%s in %lld ms\n", h.ok ? "ready" : h.msg, (now_us() - t0) / 1000);
    if (!io(fd, &h, sizeof h, 1) || !h.ok) { gl_end(); return 1; }

    static struct p1gl_cmd cmd[P1GL_CMAX];
    struct p1gl_frame f;
    uint32_t n = 0, switches = 0;
    int ow = 0, oh = 0, cur_tex = -1, cur_blend = -1, cur_pic = 0;
    static int16_t rect[P1GL_NPIC][4];
    while (io(fd, &f, sizeof f, 0) && f.magic == P1GL_MAGIC) {
        unsigned nc = f.ncmd;
        if (nc > P1GL_CMAX) nc = P1GL_CMAX;
        if (nc && !io(fd, cmd, nc * sizeof *cmd, 0)) break;
        long long t = now_us();
        if (f.ow != ow || f.oh != oh) {
            ow = f.ow, oh = f.oh;
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glOrthox(0, ow << 16, oh << 16, 0, -65536, 65536);
            glMatrixMode(GL_MODELVIEW);
        }
        int pic = f.pic < nsurf ? f.pic : 0;
        if (pic != cur_pic) use_buffer(pic), cur_pic = pic, switches++;
        /* the frame's place moved since this picture's last: all of it black first */
        if (rect[pic][0] != f.vx || rect[pic][1] != f.vy || rect[pic][2] != f.vw || rect[pic][3] != f.vh) {
            rect[pic][0] = f.vx, rect[pic][1] = f.vy, rect[pic][2] = f.vw, rect[pic][3] = f.vh;
            glScissor(0, 0, 320, 240);
            glViewport(0, 0, 320, 240);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glViewport(f.vx, 240 - f.vy - f.vh, f.vw, f.vh);
        glScissor(f.vx, 240 - f.vy - f.vh, f.vw, f.vh);
        glBindBuffer(GL_ARRAY_BUFFER, vbo[f.vbo & 1]);
        glVertexPointer(2, GL_SHORT, sizeof(p1gl_vertex), (void *)0);
        glTexCoordPointer(2, GL_SHORT, sizeof(p1gl_vertex), (void *)4);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(p1gl_vertex), (void *)8);
        for (unsigned i = 0; i < nc; i++) {
            if (cmd[i].tex != cur_tex && cmd[i].tex < h.ntex) glBindTexture(GL_TEXTURE_2D, tex[cur_tex = cmd[i].tex]);
            if (cmd[i].blend != cur_blend) blend(cur_blend = cmd[i].blend);
            if (cmd[i].first + cmd[i].count <= P1GL_VMAX) glDrawArrays(GL_TRIANGLES, (GLint)cmd[i].first, (GLsizei)cmd[i].count);
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glFinish();                         /* the picture is read as soon as we reply; no swap */
        struct rusage ru;
        getrusage(0, &ru);
        long long cpu = (long long)(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000000 + ru.ru_utime.tv_usec + ru.ru_stime.tv_usec;
        struct p1gl_done d = {P1GL_MAGIC, f.frame, 0, (uint32_t)(now_us() - t), (uint32_t)cpu};
        n++;
        if (!io(fd, &d, sizeof d, 1)) break;
        /* no frame waiting: whatever the emulator waited for is done */
        struct pollfd pf = {fd, 1, 0};
        if (oal_hurry && poll(&pf, 1, 0) == 0) oal_hurry = 0;
    }
    say("%u frames drawn, %u changes of picture, hurried %u times; the emulator has gone\n", (unsigned)n,
        (unsigned)switches, hurried);
    gl_end();
    return 0;
}
