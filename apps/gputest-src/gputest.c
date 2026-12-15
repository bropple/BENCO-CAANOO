/* GPU test: is the Caanoo's 3D engine any use to us?
 *
 * The firmware has an OpenGL ES 1.1 library from GPH (libopengles_lite.so) for
 * the Pollux's 3D engine, which no program of ours has used. This program:
 *   1. saves the display controller's registers (read only; put back at the
 *      end, after a crash, or when it is stuck: see mlc_restore);
 *   2. sets up EGL and GL through our own porting layer (glport.c) and logs
 *      what the library says it is;
 *   3. draws known pictures and reads pixels back: does it draw right?
 *   4. times what an emulator would ask of it, 2 s each;
 *   5. shows the results until a button (or 60 s), then puts everything back.
 * Version 2 (the first run's findings, DESIGN_RULES.md): every frame took a
 * whole number of ~9.5 ms kernel ticks, and uploading a frame cost 14-23 ms
 * of CPU in the GL library. So it:
 *   - times the tests twice: "T", GPH's sleeps (a tick each), and "S", short
 *     waits (glport.c's GLESOAL_Sleep spins 100 us instead);
 *   - finds where a texture's texels live in the 2D memory (find_layout: a
 *     256x256 texture whose texels hold their own position, changed once,
 *     the memory compared), then writes SNES and GBA frames there itself, by
 *     two mappings of that memory, checks the GPU draws them right and times
 *     them (maps_test), and runs them as tests ("direct").
 * Version 3 (the second run: the layout is tiles of 2x2 quads, our table
 * write took 5.7 ms a SNES frame, and swaps keep a 9.44 ms beat whatever the
 * sleeps do):
 *   - writers made for the layout (put_quads in C, put_quads_asm with ldm/stm)
 *     raced against the table one, by three mappings (uncached; cached and
 *     flushed; cached, not flushed: is it cached at all?), each checked;
 *   - the screen's refresh measured without the GPU (measure_refresh: the
 *     framebuffer layer's settings applied again, unchanged, and the "apply
 *     at the next vsync" bit timed);
 *   - a bar moving across the screen at 60 a second, drawn by the CPU into
 *     the framebuffer, by the GPU at 60 a second and by the GPU at its own
 *     beat: smooth or not is for the eye, the frame times for the log.
 * Version 4 (the third run: the screen refreshes at ~105.4 Hz, our clock seems
 * to step with the 10 ms tick, and a bar drawn by the CPU looked jittery where
 * the GPU's looked smooth): no GPU (--gl runs version 3); display_round:
 *   - the LCD's timing read from the display controller (DPC, 0xC0003000:
 *     registers from notaz's pollux_set.c) and the refresh worked out;
 *   - the refresh measured over 300 vsyncs, and our clocks' steps;
 *   - a bar moving at 60 a second, the whole picture copied each frame as
 *     the emulators do, four ways: paced by the clock (as now); paced by
 *     the vsyncs but copied mid-screen; copied just after a vsync; drawn in
 *     a second picture and swapped at a vsync (as notaz's emulators do).
 * Version 5 (the fourth run: the LCD runs at 105.66 Hz by its timing registers,
 * tearing is what looked bad, and the clock is a 10 ms staircase): round5
 * (--display runs version 4):
 *   - timer 3 (0xC0001980) as a free-running 900 kHz counter, set up as
 *     notaz's soc_pollux.c does (only if it isn't running already), checked
 *     against the vsyncs; its registers put back at the end;
 *   - three ways of pacing 60 frames a second under an uneven load (3-11 ms
 *     of work a frame, like a game), every picture swapped in at a vsync:
 *     the clock (as the emulators now), timer 3, and timer 3 aimed at the
 *     right refresh;
 *   - the LCD at about 60 Hz (pixel clock divider 40, VTOTAL 265) and about
 *     120 Hz (20, 266), 6 s each with a bar moving one step a refresh, then
 *     the timing put back (and on any crash or exit).
 * Version 6 (towards the PS1's GL renderer, gpu-gles): round6, with GL (the
 * earlier rounds: --gl 3, --display 4, --round5 5):
 *   - see-through textures (RGBA 5551, 4444) with the alpha test;
 *   - the PS1's blend modes (average, add, add a quarter; subtract has no
 *     GL ES 1.1 blend: the nearest tried);
 *   - a texture brightened by its vertex color, x2 (GL_COMBINE, RGB_SCALE);
 *   - reading the screen back, and copying it into a texture: how fast;
 *   - where the library puts textures in the 2D memory (a two-texel marker
 *     in each, found at a tile's start), and one written there by us;
 *   - what a small draw call costs the CPU (a PS1 frame is thousands).
 * The log (stdout; gputest.gpe keeps it as log.txt) has everything.
 * Built against the firmware's glibc, not our musl: see build.sh.
 * --selftest PPM: draws the results screen from made-up numbers into a picture
 * file, without the hardware (test.sh, under qemu). */
#include "glapi.h"
#include "../matchfiled-src/src/font.h"

int *__errno_location(void);
#define ERRNO (*__errno_location())

/* glport.c's counts, and what it mapped */
extern int oal_swaps, oal_wait_fails, oal_waits, oal_sleeps, oal_sleep_mode;
extern long long oal_wait_us, oal_wait_tries, oal_sleep_ms, oal_sleep_us;
extern void *m2d, *m1d;

/* ---- the log ---- */
static char step_now[80] = "start";
static int finished;

void say(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    if (n > 0) (void)!write(1, b, (size_t)n);
}

long long now_us(void)
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (long long)t.tv_sec * 1000000 + t.tv_usec;
}

static double cpu_s(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}

static void step(const char *s)
{
    snprintf(step_now, sizeof step_now, "%s", s);
    say("-- %s\n", s);
    alarm(20);                      /* the watchdog: on_signal */
}

/* ---- the display controller (MLC), saved and put back ----
   Primary MLC at physical 0xC0004000 (DESIGN_RULES.md): top control 0x00 (bit 3
   applies), RGB layer 0 0x0C-0x3C (control 0x24), layer 1, the framebuffer,
   0x40-0x70 (control 0x58), the video layer 0x74-0xBC (control 0x7C); a
   control's bit 4 applies it. 0x3C and 0x70 are palette ports: never written. */
static volatile uint32_t *mlc;
static uint32_t mlc_saved[0xC0 / 4];

static int skip_reg(int o) { return o == 0x3C || o == 0x70 || o == 0x88; }
static uint32_t cmp_mask(int o)
{
    return o == 0 ? ~(1u << 3) : (o == 0x24 || o == 0x58 || o == 0x7C) ? ~(1u << 4) : ~0u;
}

static void mlc_save(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) { say("MLC: /dev/mem won't open (errno %d): nothing to put back\n", ERRNO); return; }
    void *p = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0004000);
    close(fd);
    if (p == MAP_FAILED) { say("MLC: can't map the registers: nothing to put back\n"); return; }
    mlc = p;
    say("MLC registers before:");
    for (int o = 0; o < 0xC0; o += 4) {
        mlc_saved[o / 4] = mlc[o / 4];
        say("%s%03x %08x", o % 32 ? "  " : "\n  ", o, (unsigned)mlc_saved[o / 4]);
    }
    say("\n");
}

static int mlc_diff(const char *when)
{
    if (!mlc) return 0;
    int n = 0;
    for (int o = 0; o < 0xC0; o += 4) {
        if (skip_reg(o)) continue;
        uint32_t m = cmp_mask(o), v = mlc[o / 4];
        if ((v & m) != (mlc_saved[o / 4] & m)) {
            if (!n++) say("MLC registers changed %s:", when);
            say(" %03x %08x->%08x", o, (unsigned)mlc_saved[o / 4], (unsigned)v);
        }
    }
    say(n ? "\n" : "MLC registers %s: as they were\n", when);
    return n;
}

/* only what changed, then applied; also from the signal handler */
static void mlc_restore(void)
{
    if (!mlc) return;
    int l0 = 0, l1 = 0, l2 = 0, top = 0;
    for (int o = 0; o < 0xC0; o += 4) {
        if (skip_reg(o)) continue;
        uint32_t m = cmp_mask(o);
        if ((mlc[o / 4] & m) == (mlc_saved[o / 4] & m)) continue;
        if (o == 0) top = 1;
        else if (o < 0x40) l0 = 1;
        else if (o < 0x74) l1 = 1;
        else l2 = 1;
        if (o != 0 && o != 0x24 && o != 0x58 && o != 0x7C) mlc[o / 4] = mlc_saved[o / 4];
    }
    if (l0) mlc[0x24 / 4] = mlc_saved[0x24 / 4] | 1u << 4;
    if (l1) mlc[0x58 / 4] = mlc_saved[0x58 / 4] | 1u << 4;
    if (l2) mlc[0x7C / 4] = mlc_saved[0x7C / 4] | 1u << 4;
    if (top || l0 || l1 || l2) mlc[0] = (mlc_saved[0] & ~(1u << 3)) | 1u << 3;
}

static void (*hw_restore)(void);    /* version 5: the LCD's timing and timer 3 put back */

static void on_signal(int sig)
{
    if (sig == SIGALRM) say("STUCK too long in: %s\n", step_now);
    else say("CRASHED (signal %d) in: %s\n", sig, step_now);
    if (hw_restore) hw_restore();
    mlc_restore();
    say("display registers put back\n");
    _exit(128 + sig);
}

static void at_exit(void *unused)
{
    (void)unused;
    if (finished) return;
    say("the program ended in: %s (the GL library quit?)\n", step_now);
    if (hw_restore) hw_restore();
    mlc_restore();
}

/* ---- buttons ---- */
static int evfd = -1;
static int button_pressed(void)
{
    struct input_event e;
    int hit = 0;
    while (evfd >= 0 && read(evfd, &e, sizeof e) == (ssize_t)sizeof e)
        if (e.type == 1 && e.value == 1) hit = 1;
    return hit;
}

/* ---- text, RGB565 ---- */
#define RGB(r, g, b) (uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | (b) >> 3)
static void text(uint16_t *px, int stride, int x, int y, const char *s, uint16_t color)
{
    for (; *s; s++, x += FONT12_W) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        for (int r = 0; r < FONT12_H; r++) {
            unsigned bits = font12_bits[c - 32][r];
            for (int b = 0; b < FONT12_W; b++)
                if (bits >> b & 1) px[(y + r) * stride + x + b] = color;
        }
    }
}

/* ---- results ---- */
typedef struct { char name[24]; double fps, ms, cpu; char rate[16]; } Result;
static Result res[32];
static int nres;
static char checks[4][60];          /* the lines above the table */
static char renderer[60] = "?";
static const char *title = "GPU TEST 4";

#define BG RGB(11, 20, 8)
#define GREEN RGB(120, 185, 70)
#define PHOS RGB(205, 234, 176)
#define DIM RGB(79, 122, 51)
#define RED RGB(230, 90, 70)

static void draw_results(uint16_t *px, int stride)
{
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 320; x++) px[y * stride + x] = BG;
    for (int y = 0; y < 14; y++)
        for (int x = 0; x < 320; x++) px[y * stride + x] = GREEN;
    text(px, stride, 4, 1, title, BG);
    text(px, stride, 76, 1, renderer, BG);
    int y = 17;
    for (int i = 0; i < 4; i++)
        if (checks[i][0]) text(px, stride, 4, y, checks[i], strstr(checks[i], "WRONG") ? RED : PHOS), y += 12;
    char l[64];
    snprintf(l, sizeof l, "%-17s%6s%6s%5s %s", "test", "/s", "ms", "CPU", "rate");
    text(px, stride, 4, y, l, DIM), y += 12;
    for (int i = 0; i < nres && y <= 240 - 25; i++, y += 10) {     /* 14 rows under 4 lines */
        snprintf(l, sizeof l, "%-17.17s%6.1f%6.1f%4.0f%% %s", res[i].name, res[i].fps, res[i].ms,
                 res[i].cpu, res[i].rate);
        text(px, stride, 4, y, l, PHOS);
    }
    text(px, stride, 4, 227, "Any button: back to the menu. All in log.txt", GREEN);
}

/* ---- GL ---- */
static EGLDisplay dpy;
static EGLSurface surf;
static EGLContext ctx;
static GLuint tex_check, tex_big, tex_label;
static int drawtex_ok;
static uint16_t *up[2], *label_px;  /* 256x224 frames for the GL library's upload */

static const short quad_v[8] = {0, 0, 320, 0, 0, 240, 320, 240};
static const short quad_t[8] = {0, 0, 1, 0, 0, 1, 1, 1};
#define NTRI 4000
static short *tri_v, *tri_t;
static GLubyte *tri_c;

static void gl_error(const char *where)
{
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) say("GL error 0x%x after %s\n", e, where);
}

static GLuint make_tex(int w, int h, const uint16_t *px, GLenum filter)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px);
    gl_error("a texture upload");
    return t;
}

/* the check texture: four colored quarters, a checker and a gradient */
static uint16_t check_texel(int x, int y)
{
    static const uint16_t q[4] = {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 255)};
    uint16_t c = q[(y >= 128) * 2 + (x >= 128)];
    if (((x >> 4) ^ (y >> 4)) & 1) c = (uint16_t)((c >> 1) & 0x7BEF);   /* half as bright */
    if ((x & 127) >= 120) c = RGB((x & 7) * 32, (y & 127) * 2, 128);
    return c;
}

static void pattern(uint16_t *px, int w, int h, int shift)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            px[y * w + x] = (uint16_t)(((x + shift) >> 3 & 1) ? RGB(x & 255, y & 255, 160) : RGB(40, 60, (x * 2) & 255));
}

static void ortho(void)
{
    glViewport(0, 0, 320, 240);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrthox(0, 320 << 16, 240 << 16, 0, -65536, 65536);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
}

static void quad_textured(void)
{
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, quad_v);
    glTexCoordPointer(2, GL_SHORT, 0, quad_t);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/* a rectangle on screen showing w x h texels of a tw x th texture */
static void quad_tex(int x0, int y0, int x1, int y1, int w, int h, int tw, int th)
{
    short v[8] = {(short)x0, (short)y0, (short)x1, (short)y0, (short)x0, (short)y1, (short)x1, (short)y1};
    GLfixed s = (GLfixed)((w << 16) / tw), t = (GLfixed)((h << 16) / th);
    GLfixed tc[8] = {0, 0, s, 0, 0, t, s, t};
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v);
    glTexCoordPointer(2, GL_FIXED, 0, tc);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
/* ... of the 512x256 texture */
static void quad_part(int x0, int y0, int x1, int y1, int w, int h) { quad_tex(x0, y0, x1, y1, w, h, 512, 256); }

static void rect_color(int x0, int y0, int x1, int y1, GLfixed r, GLfixed g, GLfixed b)
{
    short v[8] = {(short)x0, (short)y0, (short)x1, (short)y0, (short)x0, (short)y1, (short)x1, (short)y1};
    glDisable(GL_TEXTURE_2D);
    glColor4x(r, g, b, 65536);
    glEnableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glColor4x(65536, 65536, 65536, 65536);
}

/* the test's name, top left, while it runs */
static void label_set(const char *s)
{
    for (int i = 0; i < 256 * 16; i++) label_px[i] = BG;
    text(label_px, 256, 2, 2, s, GREEN);
    glBindTexture(GL_TEXTURE_2D, tex_label);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 16, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, label_px);
    GLint crop[4] = {0, 16, 256, -16};          /* DrawTex's part of it, top row first */
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, crop);
}
static void label_draw(void)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_label);
    if (drawtex_ok) glDrawTexiOES(0, 240 - 16, 0, 256, 16);
    else {
        short v[8] = {0, 0, 256, 0, 0, 16, 256, 16};
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_COLOR_ARRAY);
        glVertexPointer(2, GL_SHORT, 0, v);
        glTexCoordPointer(2, GL_SHORT, 0, quad_t);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}

/* ---- what is timed ---- */
static int linear, blend, frame_no;

static void d_clear(int n) { (void)n; glClear(GL_COLOR_BUFFER_BIT); }

static void d_fill(int n)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_check);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    if (blend) glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), glColor4x(65536, 65536, 65536, 32768);
    for (int i = 0; i < n; i++) quad_textured();
    if (blend) glDisable(GL_BLEND), glColor4x(65536, 65536, 65536, 65536);
}

static int tri_tex, tri_color;
static void d_tris(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, tri_v);
    if (tri_tex) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex_check);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_SHORT, 0, tri_t);
    } else glDisable(GL_TEXTURE_2D), glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    if (tri_color) glEnableClientState(GL_COLOR_ARRAY), glColorPointer(4, GL_UNSIGNED_BYTE, 0, tri_c);
    else glDisableClientState(GL_COLOR_ARRAY);
    if (blend) glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, n * 3);
    if (blend) glDisable(GL_BLEND);
    glDisableClientState(GL_COLOR_ARRAY);
}

static void run(const char *name, void (*draw)(int), int arg, double units, const char *unit, double div)
{
    step(name);
    label_set(name);
    for (int i = 0; i < 3; i++) draw(arg), label_draw(), eglSwapBuffers(dpy, surf);
    glFinish();
    int swaps0 = oal_swaps, sleeps0 = oal_sleeps;
    long long wait0 = oal_wait_us, tries0 = oal_wait_tries, sms0 = oal_sleep_ms, sus0 = oal_sleep_us;
    double c0 = cpu_s();
    long long t0 = now_us(), calls = 0, t;
    int frames = 0;
    do {
        long long s = now_us();
        draw(arg);
        label_draw();
        calls += now_us() - s;
        eglSwapBuffers(dpy, surf);
        frames++;
        t = now_us();
    } while (t - t0 < 2000000);
    glFinish();
    t = now_us();
    double secs = (t - t0) / 1e6, cpu = (cpu_s() - c0) / secs * 100;
    gl_error(name);
    Result *r = &res[nres < 32 ? nres++ : 31];
    snprintf(r->name, sizeof r->name, "%s", name);
    r->fps = frames / secs, r->ms = secs * 1000 / frames, r->cpu = cpu;
    r->rate[0] = 0;
    if (unit) snprintf(r->rate, sizeof r->rate, "%.1f %s", units * frames / secs / div, unit);
    int sw = oal_swaps - swaps0, sl = oal_sleeps - sleeps0;
    say("%-24s %4d frames in %.2f s: %.1f a second, %.2f ms each, CPU busy %.0f%%, in GL calls %.2f ms a frame,"
        " display waits %.2f ms (%lld tries) a frame; %.1f sleeps a frame, asked %lld ms, took %.2f ms%s%s\n",
        name, frames, secs, r->fps, r->ms, cpu, calls / 1000.0 / frames,
        sw ? (oal_wait_us - wait0) / 1000.0 / sw : 0.0, sw ? (oal_wait_tries - tries0) / sw : 0,
        (double)sl / frames, sl ? (oal_sleep_ms - sms0) / sl : 0, (oal_sleep_us - sus0) / 1000.0 / frames,
        unit ? "; " : "", r->rate);
}

/* read one pixel, y from the top */
static uint32_t pixel(int x, int y)
{
    GLubyte p[4] = {1, 2, 3, 4};
    glReadPixels(x, 239 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return (uint32_t)p[0] << 16 | p[1] << 8 | p[2];
}
static int near(uint32_t got, uint32_t want)
{
    for (int s = 0; s < 24; s += 8) {
        int d = (int)(got >> s & 255) - (int)(want >> s & 255);
        if (d < -12 || d > 12) return 0;
    }
    return 1;
}
static uint32_t rgb888(uint16_t t)
{
    return (uint32_t)((t >> 11) * 255 / 31) << 16 | (uint32_t)((t >> 5 & 63) * 255 / 63) << 8 | (t & 31) * 255 / 31;
}

/* checks[0]: one line for the three */
static void checks_run(void)
{
    int wrong = 0;
    step("checks: colors drawn and read back");
    glClearColorx(0, 0, 65536, 65536);                      /* blue */
    glClear(GL_COLOR_BUFFER_BIT);
    rect_color(0, 0, 160, 240, 65536, 0, 0);                /* red left half */
    rect_color(160, 0, 320, 40, 0, 65536, 0);               /* green top right */
    glFinish();
    uint32_t a = pixel(80, 120), b = pixel(240, 120), c = pixel(240, 20);
    int ok = near(a, 0xff0000) && near(b, 0x0000ff) && near(c, 0x00ff00);
    say("read back: left %06x (red ff0000), right %06x (blue 0000ff), top right %06x (green 00ff00): %s\n",
        (unsigned)a, (unsigned)b, (unsigned)c, ok ? "right" : "WRONG");
    wrong += !ok;
    gl_error("the color check");
    eglSwapBuffers(dpy, surf);
    usleep(500000);

    step("checks: a texture drawn and read back");
    glClearColorx(0, 0, 0, 65536);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_check);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    quad_textured();
    glFinish();
    /* screen (x, y) shows texel (x * 256 / 320, y * 256 / 240) */
    static const int at[4][2] = {{40, 30}, {200, 30}, {40, 150}, {200, 150}};
    int good = 0;
    for (int i = 0; i < 4; i++) {
        int x = at[i][0], y = at[i][1];
        uint32_t want = rgb888(check_texel(x * 256 / 320, y * 256 / 240)), got = pixel(x, y);
        good += near(got, want);
        say("texture at (%d, %d): %06x, its texel %06x\n", x, y, (unsigned)got, (unsigned)want);
    }
    wrong += good != 4;
    gl_error("the texture check");
    eglSwapBuffers(dpy, surf);
    usleep(500000);

    step("checks: DrawTex (a texture straight to the screen)");
    glClear(GL_COLOR_BUFFER_BIT);
    glGetError();
    glBindTexture(GL_TEXTURE_2D, tex_big);
    GLint crop[4] = {0, 240, 320, -240};
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, crop);
    glDrawTexiOES(0, 0, 0, 320, 240);
    GLenum e = glGetError();
    glFinish();
    uint32_t got = pixel(4, 4), want = rgb888(up[0][4 * 256 + 4]);
    drawtex_ok = e == GL_NO_ERROR;
    say("DrawTex: error 0x%x, pixel (4, 4) %06x, wanted %06x (%s)\n", e, (unsigned)got, (unsigned)want,
        near(got, want) ? "right" : "not the same: upside down, or not drawn");
    wrong += !drawtex_ok || !near(got, want);
    eglSwapBuffers(dpy, surf);
    usleep(500000);
    snprintf(checks[0], sizeof checks[0], wrong ? "Drawing: WRONG (see log)" : "Draws right: colors, textures, DrawTex");
}

/* ---- version 2: frames written into texture memory by us ---- */
#define M2D_PHYS 0x06800000u
#define M2D_BYTES (24u << 20)       /* glport.c's */
static GLuint tex_probe;
static uint32_t *toff;              /* each probe texel's byte offset in the 2D memory (y * 256 + x) */
static int t_rows;                  /* a plain layout: toff = toff[0] + y * t_stride + 2x */
static uint32_t t_stride, t_lo, t_hi;
static uint16_t *fr[2];             /* 256x224 frames (a 240x160 one is their start) */
static int t_formula;               /* toff = toff[0] + tile_off(x, y) */

/* where texel (x, y) is from the texture's start, in bytes (the second run) */
static uint32_t tile_off(int x, int y)
{
    return 2u * (uint32_t)((x & 1) | (y & 1) << 1 | (x >> 1 & 15) << 2 | (y >> 1 & 15) << 6 | (x >> 5) << 10 | (y >> 5) << 16);
}

static int find_layout(void)
{
    step("where a texture's texels are in the 2D memory");
    alarm(60);
    uint16_t *a = malloc(65536 * 2);
    uint32_t *snap = malloc(M2D_BYTES);
    toff = malloc(65536 * 4);
    if (!a || !snap || !toff) { say("out of memory\n"); free(a), free(snap); return 0; }
    for (int i = 0; i < 65536; i++) a[i] = (uint16_t)i;        /* texel (x, y) holds y * 256 + x */
    glGenTextures(1, &tex_probe);
    glBindTexture(GL_TEXTURE_2D, tex_probe);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 256, 256, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, a);
    glFinish();
    volatile uint32_t *m = m2d;
    const uint32_t n = M2D_BYTES / 4;
    long long t0 = now_us();
    for (uint32_t i = 0; i < n; i++) snap[i] = m[i];
    long long dt = now_us() - t0;
    say("read the 24 MB of 2D memory in %lld ms (%.1f MB/s)\n", dt / 1000, 24.0 * 1048576 / (dt + 1));
    for (int i = 0; i < 65536; i++) a[i] = (uint16_t)~i;       /* every bit of every texel flipped */
    t0 = now_us();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, a);
    glFinish();
    say("the GL library's upload of 256x256: %lld ms\n", (now_us() - t0) / 1000);
    memset(toff, 0xff, 65536 * 4);
    int found = 0, other = 0, twice = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = m[i], p = snap[i];
        if (c == p) continue;
        for (int k = 0; k < 2; k++) {
            uint16_t ph = (uint16_t)(p >> 16 * k), ch = (uint16_t)(c >> 16 * k);
            if (ph == ch) continue;
            if ((uint16_t)(ph ^ ch) != 0xffff) other++;
            else if (toff[ph] != ~0u) twice++;
            else toff[ph] = i * 4 + 2 * k, found++;
        }
    }
    free(snap), free(a);
    say("found %d of the 65536 texels (%d twice); %d other halfwords changed\n", found, twice, other);
    if (found != 65536) {
        snprintf(checks[1], sizeof checks[1], "Texture memory: WRONG, %d of 65536 found", found);
        return 0;
    }
    t_lo = ~0u, t_hi = 0;
    for (int i = 0; i < 65536; i++) {
        if (toff[i] < t_lo) t_lo = toff[i];
        if (toff[i] > t_hi) t_hi = toff[i];
    }
    t_stride = toff[256] - toff[0];
    t_rows = 1;
    for (int y = 0; y < 256 && t_rows; y++)
        for (int x = 0; x < 256; x++)
            if (toff[y * 256 + x] != toff[0] + y * t_stride + 2u * x) { t_rows = 0; break; }
    say("texture at physical 0x%08x-0x%08x (%u KB), texel (0, 0) at 0x%08x: %s, rows %u bytes apart\n",
        M2D_PHYS + t_lo, M2D_PHYS + t_hi + 1, (t_hi - t_lo + 2) >> 10, M2D_PHYS + toff[0],
        t_rows ? "plain rows" : "NOT plain rows", t_stride);
    /* the layout, for working it out from the log: offsets from texel (0, 0), in texels */
    static const int at[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 31, 32, 63, 64, 127, 128, 255};
    say("texel offsets (in texels from (0, 0)), x across, y down:\n      ");
    for (int i = 0; i < 16; i++) say("%8d", at[i]);
    for (int j = 0; j < 16; j++) {
        say("\n%5d ", at[j]);
        for (int i = 0; i < 16; i++) say("%8d", ((int)toff[at[j] * 256 + at[i]] - (int)toff[0]) / 2);
    }
    say("\nfirst row, x 0-63:");
    for (int x = 0; x < 64; x++) say(" %d", ((int)toff[x] - (int)toff[0]) / 2);
    say("\nfirst column, y 0-31:");
    for (int y = 0; y < 32; y++) say(" %d", ((int)toff[y * 256] - (int)toff[0]) / 2);
    say("\n");
    t_formula = 1;
    for (int y = 0; y < 256 && t_formula; y++)
        for (int x = 0; x < 256; x++)
            if (toff[y * 256 + x] != toff[0] + tile_off(x, y)) { t_formula = 0; break; }
    say("the tile formula (DESIGN_RULES.md) %s\n", t_formula ? "matches every texel" : "does NOT match");
    snprintf(checks[1], sizeof checks[1], "Texture layout: %s", t_formula ? "32x32 tiles of 2x2, formula right"
             : t_rows ? "plain rows" : "WRONG: not the formula");
    return 1;
}

/* the writers: a frame (w even, h even, 4-byte-aligned rows) into the probe texture */
typedef void (*Writer)(uint8_t *b, const uint16_t *src, int w, int h);

static void put_table(uint8_t *b, const uint16_t *src, int w, int h)
{
    for (int y = 0; y < h; y++) {
        const uint32_t *o = toff + y * 256;
        const uint16_t *sp = src + y * w;
        for (int x = 0; x < w; x++) *(volatile uint16_t *)(b + o[x]) = sp[x];
    }
}

/* two rows at a time: a 2x2 quad is rows y and y + 1's words at x, one after
   the other; a tile's 16 quads across are 128 bytes in a row; the next tile
   2048 bytes on; the next band of 32 rows 128 KB on */
static uint32_t *quad_row(uint8_t *b, int y) { return (uint32_t *)(b + toff[0] + (uint32_t)(y >> 5) * 131072 + (uint32_t)(y >> 1 & 15) * 128); }

static void put_quads(uint8_t *b, const uint16_t *src, int w, int h)
{
    for (int y = 0; y < h; y += 2) {
        const uint32_t *r0 = (const uint32_t *)(src + y * w), *r1 = (const uint32_t *)(src + (y + 1) * w);
        uint32_t *d = quad_row(b, y);
        for (int x = 0; x < w; x += 32, d += 512, r0 += 16, r1 += 16) {
            int q = (w - x) / 2 < 16 ? (w - x) / 2 : 16;
            for (int k = 0; k < q; k++) d[2 * k] = r0[k], d[2 * k + 1] = r1[k];
        }
    }
}

/* the same, a whole tile's row of quads as 4 x (ldm 4 + ldm 4, stm 8) */
static void quads16_asm(uint32_t *d, const uint32_t *r0, const uint32_t *r1)
{
    __asm__ volatile(
        "ldmia %1!, {r3, r5, r7, r9}\n\tldmia %2!, {r4, r6, r8, r10}\n\tstmia %0!, {r3-r10}\n\t"
        "ldmia %1!, {r3, r5, r7, r9}\n\tldmia %2!, {r4, r6, r8, r10}\n\tstmia %0!, {r3-r10}\n\t"
        "ldmia %1!, {r3, r5, r7, r9}\n\tldmia %2!, {r4, r6, r8, r10}\n\tstmia %0!, {r3-r10}\n\t"
        "ldmia %1!, {r3, r5, r7, r9}\n\tldmia %2!, {r4, r6, r8, r10}\n\tstmia %0!, {r3-r10}\n\t"
        : "+r"(d), "+r"(r0), "+r"(r1) : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "memory");
}
static void put_quads_asm(uint8_t *b, const uint16_t *src, int w, int h)
{
    for (int y = 0; y < h; y += 2) {
        const uint32_t *r0 = (const uint32_t *)(src + y * w), *r1 = (const uint32_t *)(src + (y + 1) * w);
        uint32_t *d = quad_row(b, y);
        for (int x = 0; x < w; x += 32, d += 512, r0 += 16, r1 += 16) {
            if (w - x >= 32) { quads16_asm(d, r0, r1); continue; }
            for (int k = 0; k < (w - x) / 2; k++) d[2 * k] = r0[k], d[2 * k + 1] = r1[k];
        }
    }
}

typedef struct { const char *name; uint8_t *base; int flush; } Map;
typedef struct { const char *name; Writer put; } Way;
static Map maps[3];
static int nmaps;
static const Way ways[3] = {{"table", put_table}, {"quads", put_quads}, {"quads asm", put_quads_asm}};
static int best_map = -1, best_way = -1;
static double best_ms;

static void put_frame(int m, int wy, const uint16_t *src, int w, int h)
{
    ways[wy].put(maps[m].base, src, w, h);
    if (maps[m].flush) syscall(ARM_CACHEFLUSH, maps[m].base + t_lo, maps[m].base + t_hi + 2, 0);
}

/* the probe texture drawn 1:1, nearest, and read back against what was written */
static int drawn_right(const uint16_t *src)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_probe);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    quad_tex(0, 0, 256, 224, 256, 224, 256, 256);
    glFinish();
    static const int at[6][2] = {{5, 5}, {100, 50}, {250, 220}, {37, 199}, {128, 112}, {255, 223}};
    int good = 0;
    for (int i = 0; i < 6; i++) good += near(pixel(at[i][0], at[i][1]), rgb888(src[at[i][1] * 256 + at[i][0]]));
    return good == 6;
}

static void add_result(const char *name, double fps, double ms, double cpu, const char *rate)
{
    Result *r = &res[nres < 32 ? nres++ : 31];
    snprintf(r->name, sizeof r->name, "%s", name);
    r->fps = fps, r->ms = ms, r->cpu = cpu;
    snprintf(r->rate, sizeof r->rate, "%s", rate);
}

static void maps_test(void)
{
    step("writing frames into the texture ourselves: 3 writers x 3 mappings");
    uint32_t first = t_lo & ~4095u, last = (t_hi + 2 + 4095) & ~4095u;
    size_t len = last - first;
    maps[nmaps++] = (Map){"uncached (the GL library's, O_SYNC)", (uint8_t *)m2d, 0};
    int fd = open("/dev/mem", O_RDWR);
    void *p = fd >= 0 ? mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(M2D_PHYS + first)) : MAP_FAILED;
    if (fd >= 0) close(fd);
    if (p != MAP_FAILED) {
        maps[nmaps++] = (Map){"no O_SYNC, cache flushed", (uint8_t *)p - first, 1};
        maps[nmaps++] = (Map){"no O_SYNC, not flushed", (uint8_t *)p - first, 0};
    } else say("/dev/mem without O_SYNC: no mapping (errno %d)\n", ERRNO);
    uint16_t *ram = malloc(256 * 256 * 2);
    long long t0 = now_us();
    for (int k = 0; k < 30; k++) memcpy(ram, fr[k & 1], 256 * 224 * 2);
    say("for comparison, a 256x224 frame copied to ordinary memory: %.2f ms\n", (now_us() - t0) / 30000.0);
    free(ram);
    double way_best[3] = {0, 0, 0};
    for (int wy = 0; wy < 3; wy++) {
        if (wy && !t_formula) { say("%s: skipped (the layout isn't the formula)\n", ways[wy].name); continue; }
        for (int m = 0; m < nmaps; m++) {
            put_frame(m, wy, fr[0], 256, 224);
            int a = drawn_right(fr[0]);
            put_frame(m, wy, fr[1], 256, 224);
            int b = drawn_right(fr[1]);
            eglSwapBuffers(dpy, surf);
            t0 = now_us();
            for (int k = 0; k < 30; k++) put_frame(m, wy, fr[k & 1], 256, 224);
            double ms = (now_us() - t0) / 30000.0;
            say("%-9s via %-36s %5.2f ms a 256x224 frame (%5.1f MB/s); drawn right: %s, %s\n", ways[wy].name,
                maps[m].name, ms, 256 * 224 * 2 / 1000.0 / ms, a ? "yes" : "NO", b ? "yes" : "NO (an old frame)");
            if (!(a && b)) continue;
            if (!way_best[wy] || ms < way_best[wy]) way_best[wy] = ms;
            if (best_way < 0 || ms < best_ms) best_way = wy, best_map = m, best_ms = ms;
        }
    }
    for (int wy = 0; wy < 3; wy++) {
        char nm[24], rate[16];
        snprintf(nm, sizeof nm, "write %s", ways[wy].name);
        if (way_best[wy]) snprintf(rate, sizeof rate, "%.1f MB/s", 256 * 224 * 2 / 1000.0 / way_best[wy]);
        else snprintf(rate, sizeof rate, "WRONG/skipped");
        add_result(nm, way_best[wy] ? 1000 / way_best[wy] : 0, way_best[wy], 100, rate);
    }
    if (best_way >= 0) {
        snprintf(checks[2], sizeof checks[2], "Best write: %.2f ms a SNES frame (%s)", best_ms, ways[best_way].name);
        say("the fastest that draws right: %s via %s\n", ways[best_way].name, maps[best_map].name);
    } else snprintf(checks[2], sizeof checks[2], "Our own write: WRONG, never drawn right");
}

/* our own write, then on screen scaled: 0 the SNES's 256x224 to 320x240, 1 the
   GBA's 240x160 to 320x213; d_table: the same, the table writer (round 2's) */
static void direct(int kind, int wy, int m)
{
    put_frame(m, wy, fr[frame_no++ & 1], kind ? 240 : 256, kind ? 160 : 224);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex_probe);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (kind) glClear(GL_COLOR_BUFFER_BIT), quad_tex(0, 13, 320, 226, 240, 160, 256, 256);
    else quad_tex(0, 0, 320, 240, 256, 224, 256, 256);
}
static void d_direct(int kind) { direct(kind, best_way, best_map); }
static void d_table(int kind) { direct(kind, 0, 0); }

/* ---- the screen's refresh, and moving pictures ---- */
static double refresh_ms;

/* the framebuffer layer's settings applied again, unchanged: its "apply" bit
   (CONTROL1 bit 4) clears at the next vsync. 60 of them timed. */
static void measure_refresh(void)
{
    step("the screen's refresh (no GPU)");
    if (!mlc) { say("no registers mapped\n"); return; }
    volatile uint32_t *c = &mlc[0x58 / 4];
    uint32_t v = *c & ~(1u << 4);
    double mn = 1e9, mx = 0;
    long long first = 0, t = 0;
    int n = 0;
    for (int i = 0; i <= 60; i++) {
        *c = v | 1u << 4;
        long long s = now_us();
        while (*c & 1u << 4)
            if (now_us() - s > 100000) { say("the apply bit didn't clear in 100 ms: no answer\n"); return; }
        long long now = now_us();
        if (i == 0) first = now;
        else {
            double d = (now - t) / 1000.0;
            if (d < mn) mn = d;
            if (d > mx) mx = d;
            n++;
        }
        t = now;
    }
    refresh_ms = (t - first) / 1000.0 / n;
    say("screen refresh: %.3f ms (%.2f Hz), %.2f-%.2f ms\n", refresh_ms, 1000 / refresh_ms, mn, mx);
}

/* frame times: their spread, for the log and a row */
static void intervals(const char *name, const long long *ts, int n, double secs, double cpu)
{
    double mn = 1e9, mx = 0;
    int bucket[5] = {0};                       /* <12, 12-17, 17-22, 22-30, more (ms) */
    for (int i = 1; i < n; i++) {
        double d = (ts[i] - ts[i - 1]) / 1000.0;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
        bucket[d < 12 ? 0 : d < 17 ? 1 : d < 22 ? 2 : d < 30 ? 3 : 4]++;
    }
    double mean = n > 1 ? (ts[n - 1] - ts[0]) / 1000.0 / (n - 1) : 0;
    say("%s: %d frames in %.2f s, each %.2f ms on average (%.2f-%.2f); under 12 ms %d, 12-17 %d, 17-22 %d,"
        " 22-30 %d, more %d; CPU %.0f%%\n", name, n, secs, mean, mn, mx, bucket[0], bucket[1], bucket[2],
        bucket[3], bucket[4], cpu);
    char rate[16];
    snprintf(rate, sizeof rate, "%.1f-%.1f ms", mn, mx);
    add_result(name, n / secs, mean, cpu, rate);
}

/* wait for a moment: a sleep can run a whole tick or more late (~10-13 ms,
   DESIGN_RULES.md), so sleep only while it's further than that, then spin;
   at 60 a second that's nearly always a spin (the CPU column says 100%) */
static void wait_until(long long t)
{
    while (t - now_us() > 25000) usleep(1000);
    while (now_us() < t) {}
}

#define ANIM_FRAMES 240                 /* 4 s at 60 */
#define BAR_W 16

/* the CPU, straight into the 24-bit framebuffer (BGR, 960 bytes a row), at 60 a second */
static void anim_fb(void)
{
    step("moving bar: the CPU into the framebuffer, 60 a second");
    int fd = open("/dev/fb0", O_RDWR);
    uint8_t *fb = fd >= 0 ? mmap(0, 230400, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (fd >= 0) close(fd);
    if (fb == MAP_FAILED) { say("no framebuffer\n"); return; }
    uint16_t *lab = malloc(320 * 16 * 2);
    for (int i = 0; i < 320 * 16; i++) lab[i] = BG;
    text(lab, 320, 4, 2, "CPU into the framebuffer, 60 a second", GREEN);
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 320; x++) {
            uint16_t c = y < 16 ? lab[y * 320 + x] : RGB(20, 30, 60);
            uint8_t *p = fb + y * 960 + x * 3;
            p[0] = (uint8_t)((c & 31) << 3), p[1] = (uint8_t)((c >> 5 & 63) << 2), p[2] = (uint8_t)((c >> 11) << 3);
        }
    free(lab);
    uint8_t bg[3];
    memcpy(bg, fb + 120 * 960, 3);
    static long long ts[ANIM_FRAMES];
    double c0 = cpu_s();
    long long t0 = now_us() + 20000;
    int old = -1;
    for (int i = 0; i < ANIM_FRAMES; i++) {
        wait_until(t0 + i * 16667LL);
        int x = (i * 4) % (320 - BAR_W);
        for (int y = 16; y < 240; y++) {
            if (old >= 0)
                for (int k = 0; k < BAR_W; k++) {
                    uint8_t *p = fb + y * 960 + (old + k) * 3;
                    p[0] = bg[0], p[1] = bg[1], p[2] = bg[2];
                }
            for (int k = 0; k < BAR_W; k++) {
                uint8_t *p = fb + y * 960 + (x + k) * 3;
                p[0] = p[1] = p[2] = 255;
            }
        }
        old = x;
        ts[i] = now_us();
    }
    intervals("bar CPU fb 60/s", ts, ANIM_FRAMES, (ts[ANIM_FRAMES - 1] - ts[0]) / 1e6, (cpu_s() - c0) /
              ((ts[ANIM_FRAMES - 1] - t0) / 1e6) * 100);
    memset(fb, 0, 230400);
    munmap(fb, 230400);
}

/* the GPU: paced at 60 a second (pace 1), or as fast as swaps go, the bar
   placed by the time (pace 0) */
static void anim_gl(int pace)
{
    const char *name = pace ? "bar GPU 60/s" : "bar GPU own beat";
    step(pace ? "moving bar: the GPU, 60 a second" : "moving bar: the GPU at its own beat");
    label_set(pace ? "GPU, 60 a second" : "GPU, its own beat");
    glClearColorx(20 << 8, 30 << 8, 60 << 8, 65536);
    static long long ts[ANIM_FRAMES * 2];
    double c0 = cpu_s();
    long long t0 = now_us() + 20000;
    int n = 0;
    for (int i = 0; n < ANIM_FRAMES * 2; i++) {
        if (pace) {
            if (i >= ANIM_FRAMES) break;
            wait_until(t0 + i * 16667LL);
        } else if (now_us() - t0 > 4000000) break;
        int x = pace ? (i * 4) % (320 - BAR_W) : (int)((now_us() - t0) * 240 / 1000000) % (320 - BAR_W);
        if (x < 0) x = 0;
        glClear(GL_COLOR_BUFFER_BIT);
        rect_color(x, 16, x + BAR_W, 240, 65536, 65536, 65536);
        label_draw();
        eglSwapBuffers(dpy, surf);
        ts[n++] = now_us();
    }
    glClearColorx(0, 0, 0, 65536);
    intervals(name, ts, n, (ts[n - 1] - ts[0]) / 1e6, (cpu_s() - c0) / ((ts[n - 1] - t0) / 1e6) * 100);
}

static int gl_start(void)
{
    step("eglGetDisplay");
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    step("eglInitialize");
    if (!eglInitialize(dpy, &major, &minor)) { say("eglInitialize failed: 0x%x\n", eglGetError()); return 0; }
    say("EGL %d.%d; vendor \"%s\", version \"%s\", extensions \"%s\"\n", major, minor,
        eglQueryString(dpy, EGL_VENDOR), eglQueryString(dpy, EGL_VERSION), eglQueryString(dpy, EGL_EXTENSIONS));
    static const EGLint want[] = {EGL_RED_SIZE, 5, EGL_GREEN_SIZE, 6, EGL_BLUE_SIZE, 5,
                                  EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    step("eglChooseConfig");
    if (!eglChooseConfig(dpy, want, &cfg, 1, &n) || n < 1) {
        say("no 565 config (0x%x); taking the first\n", eglGetError());
        if (!eglGetConfigs(dpy, &cfg, 1, &n) || n < 1) return 0;
    }
    step("eglCreateWindowSurface (sets up the 3D engine: glport.c)");
    void *win = calloc(1, 16384);            /* GPH's OS_CreateWindow: 16 KB of nothing */
    surf = eglCreateWindowSurface(dpy, cfg, win, 0);
    if (surf == EGL_NO_SURFACE) { say("eglCreateWindowSurface failed: 0x%x\n", eglGetError()); return 0; }
    step("eglCreateContext");
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, 0);
    if (ctx == EGL_NO_CONTEXT) { say("eglCreateContext failed: 0x%x\n", eglGetError()); return 0; }
    step("eglMakeCurrent");
    if (!eglMakeCurrent(dpy, surf, surf, ctx)) { say("eglMakeCurrent failed: 0x%x\n", eglGetError()); return 0; }
    say("GL vendor \"%s\", renderer \"%s\", version \"%s\"\n", glGetString(GL_VENDOR), glGetString(GL_RENDERER),
        glGetString(GL_VERSION));
    snprintf(renderer, sizeof renderer, "%.40s", (const char *)glGetString(GL_RENDERER));
    mlc_diff("with GL set up");
    return 1;
}

static void gl_end(void)
{
    step("cleanup: eglTerminate");
    if (dpy) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (ctx) eglDestroyContext(dpy, ctx);
        if (surf) eglDestroySurface(dpy, surf);
        eglTerminate(dpy);
    }
    alarm(0);
    if (mlc_diff("after GL's cleanup")) {
        mlc_restore();
        mlc_diff("after ours");
    }
}

static void make_tris(void)
{
    uint32_t s = 12345;
    for (int i = 0; i < NTRI; i++) {
        s = s * 1103515245 + 12345;
        int x = (int)(s >> 8) % 296 + 4, y = (int)(s >> 20) % 210 + 4, k = 8 + (int)(s >> 4) % 9;
        short *v = tri_v + i * 6, *t = tri_t + i * 6;
        v[0] = (short)x, v[1] = (short)y, v[2] = (short)(x + k), v[3] = (short)y, v[4] = (short)x, v[5] = (short)(y + k);
        t[0] = 0, t[1] = 0, t[2] = 1, t[3] = 0, t[4] = 0, t[5] = 1;
        for (int j = 0; j < 3; j++) {
            GLubyte *c = tri_c + (i * 3 + j) * 4;
            c[0] = (GLubyte)(s >> (j * 3)), c[1] = (GLubyte)(s >> (8 + j)), c[2] = (GLubyte)(s >> (16 + j)), c[3] = 160;
        }
    }
}

/* the timed tests (GPH's sleeps: the second run found short waits change nothing) */
static void tests(void)
{
    glClearColorx(0, 0, 0, 65536);
    linear = 0, blend = 0;
    run("clear", d_clear, 0, 0, 0, 1);
    run("fill x16", d_fill, 16, 16 * 76800, "Mpx/s", 1e6);
    tri_tex = 1, tri_color = 0;
    run("4000 triangles", d_tris, 4000, 4000, "k tri/s", 1e3);
    tri_tex = 0;
    if (best_way >= 0) {
        run("SNES table write", d_table, 0, 256 * 224 * 2, "MB/s up", 1e6);
        run("SNES best write", d_direct, 0, 256 * 224 * 2, "MB/s up", 1e6);
        run("GBA best write", d_direct, 1, 240 * 160 * 2, "MB/s up", 1e6);
    }
}

/* the writers against each other, in ordinary memory, the layout from the
   formula: the tile writers (and the assembly's register order) checked
   without the hardware */
static int writers_agree(void)
{
    toff = malloc(65536 * 4);
    uint16_t *src = malloc(256 * 224 * 2), *out[3];
    for (int i = 0; i < 65536; i++) toff[i] = 4096 + tile_off(i & 255, i >> 8);
    for (int i = 0; i < 256 * 224; i++) src[i] = (uint16_t)(i * 2654435761u >> 16);
    int bad = 0;
    for (int f = 0; f < 2; f++) {               /* a SNES frame, then a GBA one */
        int w = f ? 240 : 256, h = f ? 160 : 224;
        for (int k = 0; k < 3; k++) {
            out[k] = calloc(4096 + (1u << 20), 1);    /* the texture spans 912 KB */
            ways[k].put((uint8_t *)out[k], src, w, h);
        }
        for (int y = 0; y < 256; y++)
            for (int x = 0; x < 256; x++) {
                uint16_t want = x < w && y < h ? src[y * w + x] : 0;
                for (int k = 0; k < 3; k++)
                    if (out[k][toff[y * 256 + x] / 2] != want && bad++ < 5)
                        say("writer %s, %dx%d, texel (%d, %d): %04x, wanted %04x\n", ways[k].name, w, h, x, y,
                            out[k][toff[y * 256 + x] / 2], want);
            }
        for (int k = 0; k < 3; k++) free(out[k]);
    }
    say(bad ? "writers: %d texels wrong\n" : "writers agree: table, quads and quads asm, SNES and GBA sizes\n", bad);
    return !bad;
}

static int selftest(const char *path)
{
    if (!writers_agree()) return 1;
    snprintf(renderer, sizeof renderer, "(selftest: made-up numbers)");
    snprintf(checks[0], sizeof checks[0], "Screen 105.36 Hz measured, 105.41 from its timing");
    snprintf(checks[1], sizeof checks[1], "Clock: see the log");
    snprintf(checks[2], sizeof checks[2], "Which bars looked smooth? 1 is like now.");
    static const char *const names[] = {"bar 1 clock", "bar 2 mid-screen", "bar 3 after vsync", "bar 4 swapped"};
    for (int i = 0; i < 4; i++) {
        Result *r = &res[nres++];
        snprintf(r->name, sizeof r->name, "%s", names[i]);
        r->fps = 60.0 - i * 0.03, r->ms = 1000 / r->fps, r->cpu = 100 - i * 30;
        snprintf(r->rate, sizeof r->rate, "%.1f-%.1f ms", 9.4 + i * 0.1, 20.1 - i * 0.4);
    }
    uint16_t *px = malloc(320 * 240 * 2);
    draw_results(px, 320);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 1;
    (void)!write(fd, "P6\n320 240\n255\n", 15);
    for (int i = 0; i < 320 * 240; i++) {
        uint32_t c = rgb888(px[i]);
        uint8_t rgb[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
        (void)!write(fd, rgb, 3);
    }
    close(fd);
    say("selftest: wrote %s\n", path);
    return 0;
}

/* ---- version 4: the display without the GPU ---- */
static volatile uint16_t *dpc;      /* 0xC0003000, read only */
static volatile uint32_t *clkregs;  /* 0xC000F000 (the PLLs), read only */
static double hz_computed, hz_measured;

static void *map_regs(uint32_t phys, int prot)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return 0;
    void *p = mmap(0, 0x1000, prot, MAP_SHARED, fd, phys);
    close(fd);
    return p == MAP_FAILED ? 0 : p;
}

/* the LCD's timing (notaz's pollux_set.c: lcd_timings at 0x307c, eight 16-bit
   registers HTOTAL HSWIDTH HASTART HAEND VTOTAL VSWIDTH VASTART VAEND; the
   pixel clock's divider at 0x31c4 bits 4-9, less one; the PLLs at 0xF004 and
   0xF008, 27 MHz x M / (P x 2^S): P bits 18-23, M 8-17, S 0-7) */
static void lcd_timing(void)
{
    step("the LCD's timing (reading registers)");
    dpc = map_regs(0xC0003000, PROT_READ);
    clkregs = map_regs(0xC000F000, PROT_READ);
    if (!dpc || !clkregs) { say("can't map the registers\n"); return; }
    say("DPC 0x307c-0x308a:");
    for (int i = 0; i < 8; i++) say(" %u", dpc[0x7c / 2 + i]);
    say("; 0x308c %04x; 0x31c0 %04x %04x, 0x31c4 %04x %04x\n", dpc[0x8c / 2], dpc[0x1c0 / 2], dpc[0x1c2 / 2],
        dpc[0x1c4 / 2], dpc[0x1c6 / 2]);
    double pll[2];
    for (int n = 0; n < 2; n++) {
        uint32_t v = clkregs[1 + n];
        uint32_t p = v >> 18 & 0x3f, m = v >> 8 & 0x3ff, sd = v & 0xff;
        pll[n] = p && sd < 8 ? 27e6 * m / ((double)p * (1 << sd)) : 0;
        say("PLL%d %08x: P %u, M %u, S %u: %.3f MHz\n", n, (unsigned)v, p, m, sd, pll[n] / 1e6);
    }
    unsigned ht = dpc[0x7c / 2], vt = dpc[0x84 / 2], clk = dpc[0x1c4 / 2];
    unsigned div = (clk >> 4 & 0x3f) + 1, src = clk >> 1 & 7;
    say("pixel clock: divider %u, source bits %u (0 PLL0, 1 PLL1, if it's laid out as I think)\n", div, src);
    for (int n = 0; n < 2; n++)
        if (pll[n] && ht && vt)
            say("  from PLL%d: %.3f MHz, a frame of %u x %u: %.2f Hz (%u x %u: %.2f Hz)\n", n, pll[n] / div / 1e6,
                ht + 1, vt + 1, pll[n] / div / ((ht + 1.0) * (vt + 1.0)), ht, vt, pll[n] / div / ((double)ht * vt));
    if (src < 2 && pll[src] && ht && vt) hz_computed = pll[src] / div / ((ht + 1.0) * (vt + 1.0));
}

/* the next vsync: layer 1's settings applied again, unchanged (its apply bit
   clears at the vsync); 0 if it didn't within 100 ms */
static int vsync(void)
{
    volatile uint32_t *c = &mlc[0x58 / 4];
    *c = (*c & ~(1u << 4)) | 1u << 4;
    long long s = now_us();
    int n = 0;
    while (*c & 1u << 4)
        if (++n % 64 == 0 && now_us() - s > 100000) return 0;
    return 1;
}

static long long mono_us(void)
{
    struct { long sec, nsec; } t;
    syscall(263, 1, &t);                    /* clock_gettime(CLOCK_MONOTONIC): not in glibc 2.7's libc */
    return (long long)t.sec * 1000000 + t.nsec / 1000;
}

/* how a clock moves: 300 ms of reading it as fast as we can */
static void clock_steps(const char *name, long long (*f)(void))
{
    long long t0 = f(), last = t0, reads = 0, mx = 0, mn = 1 << 30;
    int steps = 0, tiny = 0, small = 0, mid = 0, big = 0;
    while (last - t0 < 300000 && reads < 30000000) {
        long long t = f();
        reads++;
        if (t == last) continue;
        long long d = t - last;
        last = t, steps++;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
        if (d < 100) tiny++;
        else if (d < 1000) small++;
        else if (d < 5000) mid++;
        else big++;
    }
    say("%s: %lld reads in %.0f ms, %d changes: under 0.1 ms %d, 0.1-1 %d, 1-5 %d, 5 or more %d; steps %lld-%lld us\n",
        name, reads, (last - t0) / 1000.0, steps, tiny, small, mid, big, mn, mx);
}

static void refresh_and_clocks(void)
{
    step("the refresh over 300 vsyncs, and our clocks");
    long res[2] = {0, 0};
    syscall(264, 1, res);                   /* clock_getres(CLOCK_MONOTONIC) */
    say("clock_getres(CLOCK_MONOTONIC): %ld s %ld ns\n", res[0], res[1]);
    clock_steps("gettimeofday", now_us);
    clock_steps("clock_gettime(MONOTONIC)", mono_us);
    if (!mlc) return;
    static long long ts[301];
    if (!vsync()) { say("no vsync seen\n"); return; }
    for (int i = 0; i <= 300; i++) {
        if (!vsync()) { say("no vsync seen\n"); return; }
        ts[i] = now_us();
    }
    int b[6] = {0};                 /* <5, 5-9, 9-10, 10-11, 11-15, more */
    double mn = 1e9, mx = 0;
    for (int i = 1; i <= 300; i++) {
        double d = (ts[i] - ts[i - 1]) / 1000.0;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
        b[d < 5 ? 0 : d < 9 ? 1 : d < 10 ? 2 : d < 11 ? 3 : d < 15 ? 4 : 5]++;
    }
    hz_measured = 300e6 / (ts[300] - ts[0]);
    say("300 vsyncs in %.1f ms: %.2f Hz (%.3f ms each); each by our clock %.2f-%.2f ms: under 5 %d, 5-9 %d,"
        " 9-10 %d, 10-11 %d, 11-15 %d, more %d\n", (ts[300] - ts[0]) / 1000.0, hz_measured, 1000 / hz_measured,
        mn, mx, b[0], b[1], b[2], b[3], b[4], b[5]);
}

/* the bars: a 24-bit picture in ordinary memory, the whole of it copied each frame */
#define FB_PHYS 0x05600000u
#define FB2_OFF 0x40000u            /* the second picture: 256 KB on (notaz's emulators use 600 KB past the framebuffer) */
#define FB_BYTES 230400
static uint8_t *scr;                /* FB_PHYS, 512 KB: the framebuffer, then the second picture */
static uint8_t *pic;
static uint8_t bg3[3] = {60, 30, 20};

static void pic_label(const char *s)
{
    uint16_t lab[320 * 16];
    for (int i = 0; i < 320 * 16; i++) lab[i] = BG;
    text(lab, 320, 4, 2, s, GREEN);
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 320; x++) {
            uint8_t *p = pic + y * 960 + x * 3;
            if (y < 16) {
                uint16_t c = lab[y * 320 + x];
                p[0] = (uint8_t)((c & 31) << 3), p[1] = (uint8_t)((c >> 5 & 63) << 2), p[2] = (uint8_t)((c >> 11) << 3);
            } else p[0] = bg3[0], p[1] = bg3[1], p[2] = bg3[2];
        }
}
static int bar_old = -1;
static void pic_bar_px(int px)
{
    int x = px % (320 - BAR_W);
    for (int y = 16; y < 240; y++) {
        if (bar_old >= 0)
            for (int k = 0; k < BAR_W; k++) memcpy(pic + y * 960 + (bar_old + k) * 3, bg3, 3);
        memset(pic + y * 960 + x * 3, 255, BAR_W * 3);
    }
    bar_old = x;
}
static void pic_bar(int frame) { pic_bar_px(frame * 4); }

/* way 0: paced by the clock, copied whenever (the emulators now); 1: a new
   frame at the vsyncs (60 a second out of the refreshes), copied 4 ms after
   one (mid-screen); 2: copied just after a vsync; 3: copied into the second
   picture, swapped at the next vsync */
static void bar_run(int way)
{
    static const char *const names[4] = {"bar 1 clock", "bar 2 mid-screen", "bar 3 after vsync", "bar 4 swapped"};
    static const char *const labels[4] = {"1: paced by the clock, copied any time", "2: by the vsyncs, copied mid-screen",
                                          "3: copied just after a vsync", "4: two pictures, swapped at a vsync"};
    step(labels[way]);
    bar_old = -1;
    pic_label(labels[way]);
    memcpy(scr, pic, FB_BYTES);
    memcpy(scr + FB2_OFF, pic, FB_BYTES);
    static long long ts[ANIM_FRAMES];
    int held[3] = {0, 0, 0};        /* frames shown 1, 2, 3+ refreshes (ways 1-3) */
    double c0 = cpu_s();
    long long t0 = now_us() + 20000;
    long long copy_us = 0;
    int shown = 0;                  /* way 3: the picture being shown */
    if (way == 0) {
        for (int i = 0; i < ANIM_FRAMES; i++) {
            wait_until(t0 + i * 16667LL);
            pic_bar(i);
            long long s = now_us();
            memcpy(scr, pic, FB_BYTES);
            ts[i] = now_us(), copy_us += ts[i] - s;
        }
    } else {
        double per = (hz_measured > 50 ? hz_measured : 105.4) / 60;  /* refreshes a frame */
        int frame = -1, since = 0;
        for (long n = 0; frame < ANIM_FRAMES - 1; n++) {
            if (!vsync()) { say("no vsync seen\n"); break; }
            since++;
            int f = (int)(n / per);
            if (f == frame) continue;
            if (frame >= 0) held[since > 3 ? 2 : since - 1]++;
            since = 0, frame = f;
            pic_bar(f);
            if (way == 1) { long long w = now_us() + 4000; while (now_us() < w) {} }
            long long s = now_us();
            if (way == 3) {
                shown ^= 1;
                memcpy(scr + (shown ? FB2_OFF : 0), pic, FB_BYTES);
                mlc[0x6c / 4] = FB_PHYS + (shown ? FB2_OFF : 0);   /* taken at the next vsync (the loop's) */
            } else memcpy(scr, pic, FB_BYTES);
            ts[f] = now_us(), copy_us += ts[f] - s;
        }
        if (way == 3) { mlc[0x6c / 4] = FB_PHYS; vsync(); }
    }
    double secs = (ts[ANIM_FRAMES - 1] - ts[0]) / 1e6;
    intervals(names[way], ts, ANIM_FRAMES, secs, (cpu_s() - c0) / ((ts[ANIM_FRAMES - 1] - t0) / 1e6) * 100);
    say("  copying a picture: %.2f ms%s", copy_us / 1000.0 / ANIM_FRAMES, way ? "" : "\n");
    if (way) say("; frames shown for 1 refresh %d, 2 %d, 3 or more %d\n", held[0], held[1], held[2]);
}

static void show_results_fb(void)
{
    uint16_t *px = malloc(320 * 240 * 2);
    draw_results(px, 320);
    for (int i = 0; i < 320 * 240; i++) {
        uint16_t c = px[i];
        uint8_t *p = scr + (i / 320) * 960 + (i % 320) * 3;
        p[0] = (uint8_t)((c & 31) << 3), p[1] = (uint8_t)((c >> 5 & 63) << 2), p[2] = (uint8_t)((c >> 11) << 3);
    }
    free(px);
}

static int display_round(void)
{
    snprintf(renderer, sizeof renderer, "the display, no GPU");
    lcd_timing();
    refresh_and_clocks();
    step("the bars");
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    void *p = fd >= 0 ? mmap(0, 0x80000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, FB_PHYS) : MAP_FAILED;
    if (fd >= 0) close(fd);
    pic = malloc(FB_BYTES);
    if (p == MAP_FAILED || !pic || !mlc || mlc_saved[0x6c / 4] != FB_PHYS || !hz_measured) {
        say("can't run the bars (mapping %s, display address %08x)\n", p == MAP_FAILED ? "failed" : "ok",
            mlc ? (unsigned)mlc_saved[0x6c / 4] : 0u);
        return 1;
    }
    scr = p;
    for (int w = 0; w < 4; w++) bar_run(w);
    snprintf(checks[0], sizeof checks[0], "Screen %.2f Hz measured, %.2f from its timing", hz_measured, hz_computed);
    snprintf(checks[1], sizeof checks[1], "Clock: see the log");
    snprintf(checks[2], sizeof checks[2], "Which bars looked smooth? 1 is like now.");
    step("results");
    alarm(0);
    show_results_fb();
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    memset(scr, 0, FB_BYTES);
    return 0;
}

/* ---- version 5: timer 3, pacing, the LCD at 60 and 120 Hz ---- */
static volatile uint32_t *tmr;          /* 0xC0001000: timer 3 at 0x980 */
#define T3(o) tmr[(0x980 + (o)) / 4]
static uint32_t t3_saved[5];            /* 0x00 0x04 0x08 0x40 0x44 */
static int t3_mine;
static double t3_rate;                  /* counts a second */
static uint32_t t3_last;
static unsigned long long t3_total;
static volatile uint16_t *dpc_rw;
static uint16_t dpc_vt_saved, dpc_clk_saved;
static int lcd_changed;

static long long hw_us(void)
{
    T3(0x08) = 0x48;                    /* running, latch the count (clock select 0: /2) */
    uint32_t c = T3(0);
    t3_total += (uint32_t)(c - t3_last);
    t3_last = c;
    return (long long)(t3_total * 1e6 / t3_rate);
}

static void lcd_put_back(void)
{
    if (!lcd_changed || !dpc_rw) return;
    dpc_rw[0x1c4 / 2] = dpc_clk_saved;
    dpc_rw[0x84 / 2] = dpc_vt_saved;
    lcd_changed = 0;
}
static void t3_put_back(void)
{
    if (!t3_mine) return;
    T3(0x08) = 0x23;                    /* stop, clear the interrupt (notaz's timer_cleanup) */
    T3(0x00) = 0;
    T3(0x44) = t3_saved[4];
    T3(0x40) = t3_saved[3];
    t3_mine = 0;
}
static void hw_put_back(void) { lcd_put_back(); t3_put_back(); }

static int t3_start(void)
{
    step("timer 3");
    tmr = map_regs(0xC0001000, PROT_READ | PROT_WRITE);
    if (!tmr || !clkregs) { say("can't map the timer\n"); return 0; }
    static const int off[5] = {0x00, 0x04, 0x08, 0x40, 0x44};
    for (int i = 0; i < 5; i++) t3_saved[i] = T3(off[i]);
    say("timer 3 before: count %08x, 04 %08x, control %08x, clocks %08x, divider %08x\n", (unsigned)t3_saved[0],
        (unsigned)t3_saved[1], (unsigned)t3_saved[2], (unsigned)t3_saved[3], (unsigned)t3_saved[4]);
    if (t3_saved[2] & 8) { say("timer 3 is running already (someone's): left alone\n"); return 0; }
    uint32_t v = clkregs[2];
    uint32_t p = v >> 18 & 0x3f, m = v >> 8 & 0x3ff, sd = v & 0xff;
    double pll1 = p && sd < 8 ? 27e6 * m / ((double)p * (1 << sd)) : 0;
    int d = (int)(pll1 / 2 / 900000 + 0.5);
    if (d < 1 || d > 256) { say("PLL1 %.0f Hz: no divider for timer 3\n", pll1); return 0; }
    t3_rate = pll1 / 2 / d;
    hw_restore = hw_put_back;
    t3_mine = 1;
    T3(0x44) = (uint32_t)(d - 1) << 4 | 2;     /* PLL1 / d */
    T3(0x40) = 0x0c;                           /* clocks on */
    T3(0x08) = 0x68;                           /* run, clear the interrupt, latch; /2 */
    t3_last = T3(0);
    long long a = hw_us(), g = now_us();
    while (now_us() - g < 50000) {}
    long long b = hw_us();
    say("timer 3: PLL1 %.3f MHz / 2 / %d = %.1f counts a second; 50 ms by the clock = %.2f ms by it\n", pll1 / 1e6,
        d, t3_rate, (b - a) / 1000.0);
    if (b - a < 20000 || b - a > 80000) { say("timer 3 doesn't count right: not used\n"); t3_put_back(); return 0; }
    return 1;
}

static double vs_ms;                    /* a refresh, by timer 3 */
static long long vs_t0;                 /* a vsync's time, by timer 3 */

static int vsync_lock(int n)
{
    if (!vsync()) return 0;
    long long a = hw_us(), prev = a;
    double mn = 1e9, mx = 0;
    for (int i = 0; i < n; i++) {
        if (!vsync()) return 0;
        long long t = hw_us();
        double d = (t - prev) / 1000.0;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
        prev = t;
    }
    vs_ms = (prev - a) / 1000.0 / n, vs_t0 = prev;
    say("  %d vsyncs by timer 3: %.4f ms each (%.3f Hz), %.3f-%.3f ms\n", n, vs_ms, 1000 / vs_ms, mn, mx);
    return 1;
}

/* the refresh a swap at time t shows from (the first vsync after it) */
static long long refresh_at(long long t) { return (long long)((t - vs_t0) / (vs_ms * 1000)) + 1; }

/* 60 frames a second, 300 of them, each 3-11 ms of "work", the picture copied
   into the hidden one and swapped in. way 0: paced by the clock (retro.c's
   wait), swapped when drawn; 1: paced by timer 3, swapped when drawn; 2:
   timer 3, the swap held until just after the vsync before the frame's
   refresh */
static void pace_run(int way)
{
    static const char *const names[3] = {"pace clock", "pace timer", "pace timer+vsync"};
    static const char *const labels[3] = {"A: paced by the clock (as now), swapped",
                                          "B: paced by timer 3, swapped", "C: timer 3, aimed at the refresh"};
    step(labels[way]);
    bar_old = -1;
    pic_label(labels[way]);
    memcpy(scr, pic, FB_BYTES);
    memcpy(scr + FB2_OFF, pic, FB_BYTES);
    mlc[0x6c / 4] = FB_PHYS;
    vsync_lock(30);
    enum { N = 300 };
    static long long flip_t[N];
    uint32_t rnd = 12345;
    int shown = 0;
    double per = 1000.0 / 60 / vs_ms;           /* refreshes a frame */
    long long start = hw_us() + 20000, nxt_clock = now_us() + 20000, late = 0;
    long long r0 = refresh_at(start);
    while (hw_us() < start) {}
    for (int n = 0; n < N; n++) {
        rnd = rnd * 1103515245 + 12345;
        long long work = 3000 + (rnd >> 8) % 8000, w0 = hw_us();
        while (hw_us() - w0 < work) {}
        pic_bar(n);
        while (mlc[0x58 / 4] & 1u << 4) {}       /* the last swap taken (the hidden picture is free) */
        shown ^= 1;
        memcpy(scr + (shown ? FB2_OFF : 0), pic, FB_BYTES);
        if (way == 2) {                          /* aim: refresh r0 + ceil(n * per) */
            long long want = r0 + (long long)(n * per + 0.999);
            long long open = vs_t0 + (long long)((want - 1) * vs_ms * 1000) + 300;   /* just after the vsync before */
            if (hw_us() > open + (long long)(vs_ms * 1000)) late++;
            while (hw_us() < open) {}
        }
        mlc[0x6c / 4] = FB_PHYS + (shown ? FB2_OFF : 0);
        mlc[0x58 / 4] = (mlc[0x58 / 4] & ~(1u << 4)) | 1u << 4;
        flip_t[n] = hw_us();
        if (way == 0) { nxt_clock += 16667; while (now_us() < nxt_clock) {} }
        else if (way == 1) { long long t = start + (long long)((n + 1) * 16666.67); while (hw_us() < t) {} }
    }
    while (mlc[0x58 / 4] & 1u << 4) {}
    mlc[0x6c / 4] = FB_PHYS;
    vsync();
    int held[5] = {0};                           /* 0, 1, 2, 3, 4+ refreshes */
    for (int n = 1; n < N; n++) {
        long long h = refresh_at(flip_t[n]) - refresh_at(flip_t[n - 1]);
        held[h < 0 ? 0 : h > 4 ? 4 : h]++;
    }
    say("%s: shown for 0 refreshes (never) %d, 1 %d, 2 %d, 3 %d, 4+ %d (ideal: 1 %d, 2 %d)%s\n", names[way], held[0],
        held[1], held[2], held[3], held[4], (int)((N - 1) * (2 - per) + 0.5), (int)((N - 1) * (per - 1) + 0.5),
        way == 2 ? "" : "");
    if (way == 2) say("  frames ready too late for their refresh: %lld\n", late);
    char rate[16];
    snprintf(rate, sizeof rate, "%d/%d/%d/%d", held[0], held[1], held[2], held[3] + held[4]);
    add_result(names[way], 60, 16.67, 100, rate);
}

/* the LCD at another refresh: divider and VTOTAL, 6 s of a bar moving a step
   each refresh (swapped at each vsync), then put back */
static void lcd_try(const char *name, int div, int vtotal, int stepx)
{
    char l[60];
    snprintf(l, sizeof l, "%s: back to normal in 6 s", name);
    step(l);
    alarm(30);
    bar_old = -1;
    pic_label(l);
    memcpy(scr, pic, FB_BYTES);
    memcpy(scr + FB2_OFF, pic, FB_BYTES);
    long long t0 = hw_us();
    lcd_changed = 1;
    dpc_rw[0x84 / 2] = (uint16_t)vtotal;
    dpc_rw[0x1c4 / 2] = (uint16_t)((dpc_clk_saved & ~0x3f0u) | (unsigned)(div - 1) << 4);
    int ok = vsync() && vsync_lock(60);
    double hz = ok ? 1000 / vs_ms : 0;
    say("%s: divider %d, VTOTAL %d: %s\n", name, div, vtotal, ok ? "vsyncs seen" : "NO vsync: put back at once");
    int shown = 0, frames = 0;
    while (ok && hw_us() - t0 < 6000000) {
        pic_bar_px(frames++ * stepx);
        shown ^= 1;
        memcpy(scr + (shown ? FB2_OFF : 0), pic, FB_BYTES);
        mlc[0x6c / 4] = FB_PHYS + (shown ? FB2_OFF : 0);
        if (!vsync()) { say("vsyncs stopped\n"); break; }     /* the swap, taken at this vsync */
    }
    lcd_put_back();
    mlc[0x6c / 4] = FB_PHYS;
    vsync();
    vsync_lock(60);
    say("%s: %d pictures in 6 s; back to %.2f Hz\n", name, frames, 1000 / vs_ms);
    char rate[16];
    snprintf(rate, sizeof rate, "%.2f Hz", hz);
    add_result(name, hz, hz ? 1000 / hz : 0, 0, ok ? rate : "no vsync");
}

static int round5(void)
{
    snprintf(renderer, sizeof renderer, "timer, pacing, 60/120 Hz");
    title = "GPU TEST 5";
    lcd_timing();
    if (!mlc || !dpc || mlc_saved[0x6c / 4] != FB_PHYS) { say("the registers aren't as expected: nothing done\n"); return 1; }
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    void *p = fd >= 0 ? mmap(0, 0x80000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, FB_PHYS) : MAP_FAILED;
    if (fd >= 0) close(fd);
    pic = malloc(FB_BYTES);
    if (p == MAP_FAILED || !pic) { say("can't map the screen\n"); return 1; }
    scr = p;
    if (!t3_start()) {
        snprintf(checks[0], sizeof checks[0], "Timer 3: not usable (see the log)");
        return 1;
    }
    snprintf(checks[0], sizeof checks[0], "Timer 3: %.0f counts a second", t3_rate);
    step("the refresh by timer 3");
    vsync_lock(200);
    double native = 1000 / vs_ms;
    for (int w = 0; w < 3; w++) pace_run(w);
    dpc_rw = map_regs(0xC0003000, PROT_READ | PROT_WRITE);
    if (dpc_rw) {
        dpc_vt_saved = dpc_rw[0x84 / 2], dpc_clk_saved = dpc_rw[0x1c4 / 2];
        if (dpc_vt_saved == 262 && (dpc_clk_saved & 0x3f0) == 22 << 4) {
            lcd_try("LCD 60 Hz", 40, 265, 4);
            usleep(1500000);
            lcd_try("LCD 120 Hz", 20, 266, 2);
        } else say("the LCD's timing isn't what the fourth run read: not changed\n");
    }
    snprintf(checks[1], sizeof checks[1], "Screen %.2f Hz; rate column: held 0/1/2/3+", native);
    snprintf(checks[2], sizeof checks[2], "A, B, C, 60 Hz, 120 Hz: how did each look?");
    step("results");
    alarm(0);
    mlc[0x6c / 4] = FB_PHYS;
    vsync();
    show_results_fb();
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    memset(scr, 0, FB_BYTES);
    hw_put_back();
    say("timer 3 and the LCD put back\n");
    return 0;
}

/* ---- version 6: what the PS1's GL renderer needs ---- */
#define FX(v) ((GLfixed)((v) * 65536 / 255))
static void rect_rgba(int x0, int y0, int x1, int y1, int r, int g, int b, int a)
{
    short v[8] = {(short)x0, (short)y0, (short)x1, (short)y0, (short)x0, (short)y1, (short)x1, (short)y1};
    glDisable(GL_TEXTURE_2D);
    glColor4x(FX(r), FX(g), FX(b), FX(a));
    glEnableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glColor4x(65536, 65536, 65536, 65536);
}
static int ok6, bad6;
static void verdict(int ok) { if (ok) ok6++; else bad6++; }

static void formats6(void)
{
    step("see-through textures");
    static const struct { const char *name; GLenum fmt, type; uint16_t opaque; } f[3] = {
        {"RGBA 5551", GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 0xF801},
        {"RGBA 4444", GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, 0xF00F},
        {"RGB 565 (no alpha: all opaque)", GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 0xF800}};
    static uint16_t px[32 * 32];
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 32 * 32; k++) px[k] = (k % 32) < 16 ? f[i].opaque : 0;
        GLuint t;
        glGetError();
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)f[i].fmt, 32, 32, 0, f[i].fmt, f[i].type, px);
        GLenum e = glGetError();
        glClear(GL_COLOR_BUFFER_BIT);
        rect_rgba(0, 0, 64, 64, 0, 0, 255, 255);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_ALPHA_TEST);
        glAlphaFuncx(GL_GREATER, 0);
        quad_tex(0, 0, 64, 64, 32, 32, 32, 32);
        glDisable(GL_ALPHA_TEST);
        glFinish();
        uint32_t l = pixel(16, 32), r = pixel(48, 32);
        int ok = !e && near(l, 0xff0000) && near(r, i < 2 ? 0x0000ff : 0x000000);
        say("%s: upload error 0x%x; left %06x (red), right %06x (%s): %s\n", f[i].name, e, (unsigned)l, (unsigned)r,
            i < 2 ? "blue: see-through" : "black: opaque", ok ? "right" : "WRONG");
        if (i < 2) verdict(ok);
        eglSwapBuffers(dpy, surf);
    }
}

static void blends6(void)
{
    step("the PS1's blend modes");
    static const struct { const char *name; GLenum s, d; int a; uint32_t want; int exact; } m[4] = {
        {"0.5B + 0.5F (alpha 0.5)", GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, 128, 0x506060, 1},
        {"B + F (one, one)", GL_ONE, GL_ONE, 255, 0xa0c0c0, 1},
        {"B + 0.25F (alpha 0.25, one)", GL_SRC_ALPHA, GL_ONE, 64, 0x7060a8, 1},
        {"B - F: no subtract; B x (1 - F) instead", GL_ZERO, GL_ONE_MINUS_SRC_COLOR, 255, 0x48208c, 0}};
    /* B (96, 64, 160), F (64, 128, 32) */
    for (int i = 0; i < 4; i++) {
        glClear(GL_COLOR_BUFFER_BIT);
        rect_rgba(0, 0, 64, 64, 96, 64, 160, 255);
        glEnable(GL_BLEND);
        glBlendFunc(m[i].s, m[i].d);
        rect_rgba(0, 0, 64, 64, 64, 128, 32, m[i].a);
        glDisable(GL_BLEND);
        glFinish();
        uint32_t got = pixel(32, 32);
        int ok = near(got, m[i].want);
        say("blend %s: %06x, wanted %06x: %s\n", m[i].name, (unsigned)got, (unsigned)m[i].want,
            ok ? "right" : m[i].exact ? "WRONG" : "not that either");
        if (m[i].exact) verdict(ok);
        eglSwapBuffers(dpy, surf);
    }
}

static void modulate6(void)
{
    step("a texture brightened by its vertex color, x2");
    static uint16_t px[32 * 32];
    for (int k = 0; k < 32 * 32; k++) px[k] = RGB(100, 100, 100);
    GLuint t = make_tex(32, 32, px, GL_NEAREST);
    for (int scale = 1; scale <= 2; scale++) {
        glGetError();
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, t);
        if (scale == 2) {
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
            glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
            glTexEnvi(GL_TEXTURE_ENV, GL_SRC0_RGB, GL_TEXTURE);
            glTexEnvi(GL_TEXTURE_ENV, GL_SRC1_RGB, GL_PRIMARY_COLOR);
            glTexEnvx(GL_TEXTURE_ENV, GL_RGB_SCALE, 2 << 16);
        }
        GLenum e = glGetError();
        glColor4x(FX(192), FX(192), FX(192), 65536);
        quad_tex(0, 0, 64, 64, 32, 32, 32, 32);
        glColor4x(65536, 65536, 65536, 65536);
        glFinish();
        uint32_t got = pixel(32, 32), want = scale == 2 ? 0x969696 : 0x4b4b4b;
        int ok = !e && near(got, want);
        say("modulate x%d: error 0x%x, %06x, wanted %06x: %s\n", scale, e, (unsigned)got, (unsigned)want,
            ok ? "right" : "WRONG");
        verdict(ok);
        if (scale == 2) {
            glTexEnvx(GL_TEXTURE_ENV, GL_RGB_SCALE, 1 << 16);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        }
        eglSwapBuffers(dpy, surf);
    }
}

static void readback6(void)
{
    step("reading the screen back; copying it into a texture");
    GLint rf = 0, rt = 0;
    glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_FORMAT_OES, &rf);
    glGetIntegerv(GL_IMPLEMENTATION_COLOR_READ_TYPE_OES, &rt);
    glGetError();
    static uint8_t buf[320 * 240 * 4];
    glClear(GL_COLOR_BUFFER_BIT);
    rect_rgba(0, 0, 160, 240, 255, 0, 0, 255);
    rect_rgba(160, 0, 320, 240, 0, 255, 0, 255);
    glFinish();
    long long t0 = now_us();
    for (int i = 0; i < 10; i++) glReadPixels(0, 0, 320, 240, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    double ms = (now_us() - t0) / 10000.0;
    say("glReadPixels 320x240 RGBA: %.2f ms (error 0x%x); first pixel %02x%02x%02x; the library's own read format"
        " 0x%x, type 0x%x\n", ms, glGetError(), buf[0], buf[1], buf[2], rf, rt);
    char rate[16];
    snprintf(rate, sizeof rate, "%.1f MB/s", 320 * 240 * 4 / 1000.0 / ms);
    add_result("read screen", 1000 / ms, ms, 100, rate);
    if (rf == GL_RGB && rt == GL_UNSIGNED_SHORT_5_6_5) {
        t0 = now_us();
        for (int i = 0; i < 10; i++) glReadPixels(0, 0, 320, 240, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, buf);
        ms = (now_us() - t0) / 10000.0;
        say("glReadPixels 320x240 RGB565: %.2f ms (error 0x%x)\n", ms, glGetError());
        add_result("read screen 565", 1000 / ms, ms, 100, "");
    }
    static uint16_t z[256 * 256];
    GLuint t = make_tex(256, 256, z, GL_NEAREST);
    glGetError();
    t0 = now_us();
    for (int i = 0; i < 10; i++) {
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 32, 0, 256, 240);
        glFinish();
    }
    ms = (now_us() - t0) / 10000.0;
    GLenum e = glGetError();
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, t);
    quad_tex(0, 0, 256, 240, 256, 240, 256, 256);
    glFinish();
    /* screen x 32-159 was red, 160-287 green; the copy's x 0-127 red, 128-255 green (rows: either way up) */
    uint32_t a = pixel(60, 120), b = pixel(200, 120);
    int ok = !e && near(a, 0xff0000) && near(b, 0x00ff00);
    say("glCopyTexSubImage2D 256x240: %.2f ms (error 0x%x); drawn back %06x %06x: %s\n", ms, e, (unsigned)a,
        (unsigned)b, ok ? "right" : "WRONG");
    verdict(ok);
    add_result("copy to texture", 1000 / ms, ms, 100, ok ? "right" : "WRONG");
    eglSwapBuffers(dpy, surf);
}

/* the 2D memory is one surface 2048 texels wide (4096 bytes a row, in 32x32
   tiles of 2 KB, a band of 32 rows 128 KB): a texture is a rectangle in it */
static long tex_find(uint16_t m0, uint16_t m1)
{
    volatile uint16_t *m = m2d;
    for (long k = 0; k < (long)(M2D_BYTES / 2048); k++)
        if (m[k * 1024] == m0 && m[k * 1024 + 1] == m1) return k * 2048;
    return -1;
}
static GLuint tex_alloc(int w, int h, int id, long *off)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 0);
    uint16_t mk[2] = {(uint16_t)(0xA5A0 + id), (uint16_t)(0x5A50 + id)};
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, mk);
    glFinish();
    long t0 = now_us();
    *off = tex_find(mk[0], mk[1]);
    say("  %3dx%-3d texture %u: %s", w, h, t, *off < 0 ? "not found at a tile's start" : "");
    if (*off >= 0)
        say("at physical 0x%08lx: tile column %ld, row %ld (texel %ld, %ld of the surface)", M2D_PHYS + *off,
            (*off % 131072) / 2048, *off / 131072, (*off % 131072) / 2048 * 32, *off / 131072 * 32);
    say(" (looked %ld ms)\n", (now_us() - t0) / 1000);
    return t;
}

static void placement6(void)
{
    step("where textures go (a marker in each)");
    alarm(60);
    static const int sz[8][2] = {{256, 256}, {64, 64}, {512, 256}, {32, 32}, {32, 32}, {128, 64}, {256, 256}, {16, 16}};
    GLuint t[8];
    long off[8];
    int found = 0;
    for (int i = 0; i < 8; i++) found += (t[i] = tex_alloc(sz[i][0], sz[i][1], i, &off[i]), off[i] >= 0);
    glDeleteTextures(1, &t[1]);
    long again;
    GLuint t2 = tex_alloc(64, 64, 9, &again);
    say("the 64x64 deleted and made again: %s\n", again == off[1] ? "the same place" : "somewhere else");
    /* one written by us: texture 5 (128x64), its own position's tiles */
    int ok = 0;
    if (off[5] >= 0) {
        uint8_t *b = (uint8_t *)m2d + off[5];
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 128; x++)
                *(volatile uint16_t *)(b + tile_off(x, y)) = (uint16_t)(((x >> 3) ^ (y >> 3)) & 1 ? RGB(255, 200, 0) : RGB(0, 80, 255));
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, t[5]);
        quad_tex(0, 0, 128, 64, 128, 64, 128, 64);
        glFinish();
        ok = near(pixel(4, 4), 0x0050ff) && near(pixel(12, 4), 0xffc800) && near(pixel(100, 60), 0xffc800) &&
             near(pixel(116, 52), 0x0050ff);    /* (124, 52) was yellow: round 6's first run checked wrong */
        say("texture 128x64 written by us at its place, drawn: %s\n", ok ? "right" : "WRONG");
        eglSwapBuffers(dpy, surf);
    }
    verdict(ok && found == 8);
    snprintf(checks[1], sizeof checks[1], "Textures found %d of 8; ours written: %s", found, ok ? "right" : "WRONG");
    (void)t2;
}

/* a PS1-like frame: n quads, each its own draw call, the texture changed every 16 */
static GLuint tex4[4];
static void d_calls(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    for (int i = 0; i < n; i++) {
        if (i % 16 == 0) glBindTexture(GL_TEXTURE_2D, tex4[(i / 16) & 3]);
        int x = (i * 37) % 300, y = (i * 53) % 220;
        quad_tex(x, y, x + 16, y + 16, 16, 16, 32, 32);
    }
}

static int round6(void)
{
    title = "GPU TEST 6";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    formats6();
    blends6();
    modulate6();
    readback6();
    placement6();
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    run("500 draw calls", d_calls, 500, 500, "k calls/s", 1e3);
    run("2000 draw calls", d_calls, 2000, 2000, "k calls/s", 1e3);
    snprintf(checks[0], sizeof checks[0], "PS1 needs: %d right, %d WRONG", ok6, bad6);
    snprintf(checks[2], sizeof checks[2], "Per draw call: see \"in GL calls\" in the log");
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 7: round 6's misses, batching, where GL's picture is ---- */
static uint32_t pixel_avg(int x, int y)     /* 4x4 around (x, y), y from the top */
{
    GLubyte p[4 * 4 * 4];
    glReadPixels(x - 2, 239 - y - 1, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, p);
    unsigned c[3] = {0, 0, 0};
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) c[k] += p[i * 4 + k];
    return (c[0] + 8) / 16 << 16 | (c[1] + 8) / 16 << 8 | (c[2] + 8) / 16;
}

static void blends7(void)
{
    step("the PS1's blend modes, dithering on and off");
    static const struct { const char *name; GLenum s, d; int a; uint32_t want; } m[4] = {
        {"0.5B + 0.5F", GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, 128, 0x506060},
        {"B + F", GL_ONE, GL_ONE, 255, 0xa0c0c0},
        {"B + 0.25F", GL_SRC_ALPHA, GL_ONE, 64, 0x7060a8},
        {"B x (1 - F)", GL_ZERO, GL_ONE_MINUS_SRC_COLOR, 255, 0x48208c}};
    for (int dith = 1; dith >= 0; dith--) {
        if (dith) glEnable(GL_DITHER); else glDisable(GL_DITHER);
        for (int i = 0; i < 4; i++) {
            glClear(GL_COLOR_BUFFER_BIT);
            rect_rgba(0, 0, 64, 64, 96, 64, 160, 255);
            glEnable(GL_BLEND);
            glBlendFunc(m[i].s, m[i].d);
            rect_rgba(0, 0, 64, 64, 64, 128, 32, m[i].a);
            glDisable(GL_BLEND);
            glFinish();
            uint32_t one = pixel(32, 32), avg = pixel_avg(32, 32), one2 = pixel(33, 32);
            int ok = near(one, m[i].want) && near(one2, m[i].want);
            say("dithering %s, %-12s one pixel %06x, its neighbor %06x, 4x4 average %06x; wanted %06x: %s\n",
                dith ? "on: " : "off:", m[i].name, (unsigned)one, (unsigned)one2, (unsigned)avg,
                (unsigned)m[i].want, ok ? "right" : "WRONG");
            if (!dith) verdict(ok);
            eglSwapBuffers(dpy, surf);
        }
    }
}

/* the PS1's x2 by drawing twice: the second time added (one, one) */
static void double7(void)
{
    step("a texture brightened x2 by drawing it twice");
    static uint16_t px[32 * 32];
    for (int k = 0; k < 32 * 32; k++) px[k] = RGB(100, 100, 100);
    GLuint t = make_tex(32, 32, px, GL_NEAREST);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, t);
    glColor4x(FX(192), FX(192), FX(192), 65536);
    quad_tex(0, 0, 64, 64, 32, 32, 32, 32);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    quad_tex(0, 0, 64, 64, 32, 32, 32, 32);
    glDisable(GL_BLEND);
    glColor4x(65536, 65536, 65536, 65536);
    glFinish();
    uint32_t got = pixel_avg(32, 32);
    int ok = near(got, 0x969696);
    say("modulate x1 drawn twice, added: %06x, wanted 969696: %s\n", (unsigned)got, ok ? "right" : "WRONG");
    verdict(ok);
    eglSwapBuffers(dpy, surf);
}

static int tex7_ok;
static void checker7(long off, int phase)
{
    uint8_t *b = (uint8_t *)m2d + off;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 128; x++)
            *(volatile uint16_t *)(b + tile_off(x, y)) =
                (uint16_t)((((x >> 3) ^ (y >> 3)) + phase) & 1 ? RGB(255, 200, 0) : RGB(0, 80, 255));
}
static int checker7_drawn(GLuint t, int phase, int corner_white)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, t);
    quad_tex(0, 0, 128, 64, 128, 64, 128, 64);
    glFinish();
    uint32_t a = phase ? 0xffc800 : 0x0050ff, b = phase ? 0x0050ff : 0xffc800;
    int ok = near(pixel(12, 4), b) && near(pixel(100, 60), b) && near(pixel(116, 52), a);
    ok = ok && (corner_white ? near(pixel(0, 0), 0xffffff) : near(pixel(4, 4), a));
    eglSwapBuffers(dpy, surf);
    return ok;
}
static void texwrite7(void)
{
    step("our own writes to a texture, after it was drawn once");
    long off;
    GLuint t = tex_alloc(128, 64, 7, &off);
    if (off < 0) { say("not found: no test\n"); verdict(0); return; }
    checker7(off, 0);
    int before = checker7_drawn(t, 0, 0);
    uint16_t m0 = ((volatile uint16_t *)((uint8_t *)m2d + off))[0];
    say("written before its first draw: %s (texel 0 after drawing: %04x; the library's marker a5a7, ours 029f)\n",
        before ? "right" : "WRONG", m0);
    checker7(off, 1);
    int after = checker7_drawn(t, 1, 0);
    say("written after a draw: %s\n", after ? "right" : "WRONG");
    checker7(off, 0);
    int again = checker7_drawn(t, 0, 0);
    say("written again, the other way round: %s\n", again ? "right" : "WRONG");
    static const uint16_t w4[4] = {0xffff, 0xffff, 0xffff, 0xffff};
    glBindTexture(GL_TEXTURE_2D, t);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, w4);
    int mixed = checker7_drawn(t, 0, 1);
    say("then glTexSubImage2D on a 2x2 corner: ours %s\n",
        mixed ? "kept (the library changed only the corner)" : "LOST (the library put back its own copy)");
    tex7_ok = after && again;
    verdict(tex7_ok);
}

/* 2000 textured, colored quads as triangles, b7 of them a call */
#define NQ7 2000
static short *v7;
static GLfixed *t7;
static GLubyte *c7;
static int b7, b7_tex, b7_blend;
static void batch7_make(void)
{
    v7 = malloc(NQ7 * 6 * 2 * sizeof *v7), t7 = malloc(NQ7 * 6 * 2 * sizeof *t7), c7 = malloc(NQ7 * 6 * 4);
    static const int cx[6] = {0, 1, 0, 1, 1, 0}, cy[6] = {0, 0, 1, 0, 1, 1};
    for (int i = 0; i < NQ7; i++) {
        int x = (i * 37) % 300, y = (i * 53) % 220;
        for (int k = 0; k < 6; k++) {
            int j = i * 6 + k;
            v7[j * 2] = (short)(x + 16 * cx[k]), v7[j * 2 + 1] = (short)(y + 16 * cy[k]);
            t7[j * 2] = cx[k] << 15, t7[j * 2 + 1] = cy[k] << 15;
            c7[j * 4] = (GLubyte)(128 + i % 128), c7[j * 4 + 1] = (GLubyte)(255 - i % 128), c7[j * 4 + 2] = 200,
            c7[j * 4 + 3] = 255;
        }
    }
}
static void d_batch(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v7);
    glTexCoordPointer(2, GL_FIXED, 0, t7);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, c7);
    glBindTexture(GL_TEXTURE_2D, tex4[0]);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int i = 0, k = 0; i < n; i += b7, k++) {
        if (b7_tex) glBindTexture(GL_TEXTURE_2D, tex4[k & 3]);
        if (b7_blend) { if (k & 1) glEnable(GL_BLEND); else glDisable(GL_BLEND); }
        glDrawArrays(GL_TRIANGLES, i * 6, (n - i < b7 ? n - i : b7) * 6);
    }
    glDisable(GL_BLEND);
    glDisableClientState(GL_COLOR_ARRAY);
}
static double batch7_run(const char *name, int b, int tex, int blend)
{
    b7 = b, b7_tex = tex, b7_blend = blend;
    run(name, d_batch, NQ7, NQ7, "k quads/s", 1e3);
    return res[nres - 1].ms;
}

/* where GL's picture is: cleared to a color, the 2D memory's tile starts that hold it */
static uint16_t read565(void)
{
    uint16_t v = 0;
    glReadPixels(100, 100, 1, 1, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, &v);
    return v;
}
static long find_clear(uint16_t c, const char *what)
{
    volatile uint16_t *m = m2d;
    long first = -1;
    int nb = 0, row0 = 99, col0 = 99;
    say("%s, cleared to %04x: at tile starts", what, c);
    for (int band = 0; band < 48; band++) {
        int run0 = -1;
        for (int col = 0; col <= 64; col++) {
            int hit = col < 64 && m[(band * 64 + col) * 1024] == c;
            if (hit && run0 < 0) run0 = col;
            if (!hit && run0 >= 0) {
                if (nb++ < 12) say(" [row %d, columns %d-%d]", band, run0, col - 1);
                if (band < row0) row0 = band;
                if (run0 < col0) col0 = run0;
                first = (long)row0 * 131072 + col0 * 2048;
                run0 = -1;
            }
        }
    }
    say(nb ? "\n" : " none\n");
    return first;
}
static double read7_ms;
static int where7(void)
{
    step("where GL's picture is in memory");
    glDisable(GL_DITHER);
    glClearColorx(FX(8), FX(16), FX(200), 65536);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    long a = find_clear(read565(), "picture A");
    eglSwapBuffers(dpy, surf);
    glClearColorx(FX(200), FX(16), FX(8), 65536);
    glClear(GL_COLOR_BUFFER_BIT);
    rect_rgba(0, 0, 64, 32, 0, 0, 255, 255);           /* blue, top left */
    rect_rgba(256, 208, 320, 240, 0, 255, 0, 255);     /* green, bottom right */
    glFinish();
    long b = find_clear(read565(), "picture B, after a swap");
    if (a >= 0 && b >= 0) say("pictures A and B: %s\n", a == b ? "the same place" : "two places (the swap flips between them)");
    glClearColorx(0, 0, 0, 65536);
    if (b < 0) return 0;
    uint8_t *base = (uint8_t *)m2d + b;
    static uint16_t lin[320 * 240] __attribute__((aligned(4)));
    long long t0 = now_us();
    for (int r = 0; r < 10; r++)
        for (int y = 0; y < 240; y += 2)
            for (int x = 0; x < 320; x += 2) {
                const volatile uint32_t *q = (const volatile uint32_t *)(base + tile_off(x, y));
                uint32_t p0 = q[0], p1 = q[1];
                lin[y * 320 + x] = (uint16_t)p0, lin[y * 320 + x + 1] = (uint16_t)(p0 >> 16);
                lin[(y + 1) * 320 + x] = (uint16_t)p1, lin[(y + 1) * 320 + x + 1] = (uint16_t)(p1 >> 16);
            }
    read7_ms = (now_us() - t0) / 10000.0;
    t0 = now_us();
    for (int r = 0; r < 10; r++)
        for (int y = 0; y < 240; y += 2)
            for (int tx = 0; tx < 10; tx++) {
                uint32_t w[32];
                memcpy(w, base + tile_off(tx * 32, y), 128);
                uint32_t *o0 = (uint32_t *)(lin + y * 320 + tx * 32), *o1 = (uint32_t *)(lin + (y + 1) * 320 + tx * 32);
                for (int q = 0; q < 16; q++) o0[q] = w[2 * q], o1[q] = w[2 * q + 1];
            }
    double fast = (now_us() - t0) / 10000.0;
    say("read 128 bytes at a time: %.2f ms (one texel pair at a time: %.2f)\n", fast, read7_ms);
    if (fast < read7_ms) read7_ms = fast;
    uint16_t tl = lin[16 * 320 + 16], bl = lin[223 * 320 + 16], br = lin[224 * 320 + 300], tr = lin[16 * 320 + 300];
    const char *way = tl == 0x001f && br == 0x07e0 ? "the right way up"
                      : bl == 0x001f && lin[16 * 320 + 300] == 0x07e0 ? "upside down" : "neither (see the values)";
    say("picture B at physical 0x%08lx (texel %ld, %ld), read from memory in %.2f ms: top left %04x, bottom left %04x,"
        " top right %04x, bottom right %04x (blue 001f top left, green 07e0 bottom right): %s\n",
        M2D_PHYS + b, (b % 131072) / 2048 * 32, b / 131072 * 32, read7_ms, tl, bl, tr, br, way);
    eglSwapBuffers(dpy, surf);
    return tl == 0x001f && br == 0x07e0 ? 1 : bl == 0x001f ? 2 : 0;
}

static int round7(void)
{
    title = "GPU TEST 7";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    alarm(60);
    blends7();
    double7();
    texwrite7();
    int way = where7();
    alarm(0);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    double ms16 = batch7_run("2000 quads, 16 a call", 16, 1, 0);
    batch7_run("16 a call, one texture", 16, 0, 0);
    batch7_run("64 a call", 64, 1, 0);
    batch7_run("64 a call, blend changes", 64, 1, 1);
    batch7_run("256 a call", 256, 1, 0);
    double ms1 = batch7_run("2000 quads in 1 call", NQ7, 0, 0);
    snprintf(checks[0], sizeof checks[0], "PS1 needs: %d right, %d WRONG", ok6, bad6);
    if (way) snprintf(checks[1], sizeof checks[1], "Picture read from memory: %.1f ms%s", read7_ms, way == 2 ? ", upside down" : "");
    else snprintf(checks[1], sizeof checks[1], "Picture in memory: WRONG, see the log");
    snprintf(checks[2], sizeof checks[2], "2000 quads: %.1f ms in 1 call, %.1f in 16s", ms1, ms16);
    step("results");
    alarm(0);       /* round 7's first run: the watchdog ended it on this screen */
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 8: where a batch's CPU time goes ---- */
static short *v8, *ts8;     /* 4 vertices a quad (for indices); texel coordinates, 6 a quad */
static GLfixed *t8, *vf8;
static GLubyte *c8;
static unsigned short *i8;
static GLuint vbo8[3];
static int m8;
static const char *const m8_name[10] = {
    "1 call (round 7's)", "no color array", "no texture", "indices, 4 a quad", "texel coordinates (short)",
    "screen in fixed, no matrices", "buffer object, made once", "buffer object, each frame", "64 a call, no changes",
    "64 a call, blend func"};
static void batch8_make(void)
{
    v8 = malloc(NQ7 * 4 * 2 * sizeof *v8), t8 = malloc(NQ7 * 4 * 2 * sizeof *t8), c8 = malloc(NQ7 * 4 * 4);
    i8 = malloc(NQ7 * 6 * sizeof *i8), ts8 = malloc(NQ7 * 6 * 2 * sizeof *ts8), vf8 = malloc(NQ7 * 6 * 2 * sizeof *vf8);
    static const int cx[4] = {0, 1, 0, 1}, cy[4] = {0, 0, 1, 1}, tri[6] = {0, 1, 2, 1, 3, 2};
    for (int i = 0; i < NQ7; i++) {
        int x = (i * 37) % 300, y = (i * 53) % 220;
        for (int k = 0; k < 4; k++) {
            int j = i * 4 + k;
            v8[j * 2] = (short)(x + 16 * cx[k]), v8[j * 2 + 1] = (short)(y + 16 * cy[k]);
            t8[j * 2] = cx[k] << 15, t8[j * 2 + 1] = cy[k] << 15;
            memcpy(c8 + j * 4, c7 + i * 24, 4);
        }
        for (int k = 0; k < 6; k++) i8[i * 6 + k] = (unsigned short)(i * 4 + tri[k]);
    }
    for (int j = 0; j < NQ7 * 6; j++) {
        ts8[j * 2] = (short)(t7[j * 2] >> 11), ts8[j * 2 + 1] = (short)(t7[j * 2 + 1] >> 11);  /* 0 or 16 */
        vf8[j * 2] = (GLfixed)(((long long)v7[j * 2] << 16) / 160 - 65536);
        vf8[j * 2 + 1] = (GLfixed)(65536 - ((long long)v7[j * 2 + 1] << 16) / 120);
    }
    glGenBuffers(3, vbo8);
    glBindBuffer(GL_ARRAY_BUFFER, vbo8[0]);
    glBufferData(GL_ARRAY_BUFFER, NQ7 * 6 * 2 * 2, v7, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, vbo8[1]);
    glBufferData(GL_ARRAY_BUFFER, NQ7 * 6 * 2 * 4, t7, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, vbo8[2]);
    glBufferData(GL_ARRAY_BUFFER, NQ7 * 6 * 4, c7, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl_error("making buffer objects");
}
static void d8(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    if (m8 == 2) glDisable(GL_TEXTURE_2D); else glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex4[0]);
    glEnableClientState(GL_VERTEX_ARRAY);
    if (m8 == 2) glDisableClientState(GL_TEXTURE_COORD_ARRAY); else glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    if (m8 == 1) glDisableClientState(GL_COLOR_ARRAY); else glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_SHORT, 0, v7);
    glTexCoordPointer(2, GL_FIXED, 0, t7);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, c7);
    switch (m8) {
    case 3:
        glVertexPointer(2, GL_SHORT, 0, v8);
        glTexCoordPointer(2, GL_FIXED, 0, t8);
        glColorPointer(4, GL_UNSIGNED_BYTE, 0, c8);
        glDrawElements(GL_TRIANGLES, n * 6, GL_UNSIGNED_SHORT, i8);
        break;
    case 4:
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glScalex(65536 / 32, 65536 / 32, 65536);
        glTexCoordPointer(2, GL_SHORT, 0, ts8);
        glDrawArrays(GL_TRIANGLES, 0, n * 6);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        break;
    case 5:
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glVertexPointer(2, GL_FIXED, 0, vf8);
        glDrawArrays(GL_TRIANGLES, 0, n * 6);
        ortho();
        break;
    case 6: case 7:
        glBindBuffer(GL_ARRAY_BUFFER, vbo8[0]);
        if (m8 == 7) glBufferData(GL_ARRAY_BUFFER, n * 6 * 2 * 2, v7, GL_DYNAMIC_DRAW);
        glVertexPointer(2, GL_SHORT, 0, 0);
        glBindBuffer(GL_ARRAY_BUFFER, vbo8[1]);
        if (m8 == 7) glBufferData(GL_ARRAY_BUFFER, n * 6 * 2 * 4, t7, GL_DYNAMIC_DRAW);
        glTexCoordPointer(2, GL_FIXED, 0, 0);
        glBindBuffer(GL_ARRAY_BUFFER, vbo8[2]);
        if (m8 == 7) glBufferData(GL_ARRAY_BUFFER, n * 6 * 4, c7, GL_DYNAMIC_DRAW);
        glColorPointer(4, GL_UNSIGNED_BYTE, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, n * 6);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        break;
    case 8: case 9:
        glEnable(GL_BLEND);
        for (int i = 0, k = 0; i < n; i += 64, k++) {
            if (m8 == 9) glBlendFunc(GL_ONE, k & 1 ? GL_ONE : GL_ZERO);
            else glBlendFunc(GL_ONE, GL_ZERO);
            glDrawArrays(GL_TRIANGLES, i * 6, (n - i < 64 ? n - i : 64) * 6);
        }
        glDisable(GL_BLEND);
        break;
    default:
        glDrawArrays(GL_TRIANGLES, 0, n * 6);
    }
    glDisableClientState(GL_COLOR_ARRAY);
}
static double cpu8[10];
static int round8(void)
{
    title = "GPU TEST 8";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    alarm(60);
    int way = where7();
    alarm(0);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    batch8_make();
    /* the buffer objects last: the library's least used calls */
    static const int order[10] = {0, 1, 2, 3, 4, 5, 8, 9, 6, 7};
    for (int k = 0; k < 10; k++) {
        m8 = order[k];
        run(m8_name[m8], d8, NQ7, NQ7, "k quads/s", 1e3);
        Result *r = &res[nres - 1];
        cpu8[m8] = r->cpu * r->ms / 100;
        say("  CPU %.2f ms a frame: %.2f us a quad\n", cpu8[m8], cpu8[m8] * 1000 / NQ7);
    }
    int best = 0;
    for (int i = 1; i < 8; i++)
        if (i != 2 && cpu8[i] < cpu8[best]) best = i;
    snprintf(checks[0], sizeof checks[0], "2000 quads: CPU %.1f ms; best %.1f", cpu8[0], cpu8[best]);
    snprintf(checks[1], sizeof checks[1], "(%s)", m8_name[best]);
    if (way) snprintf(checks[2], sizeof checks[2], "Picture read from memory: %.1f ms%s", read7_ms, way == 2 ? ", upside down" : "");
    else snprintf(checks[2], sizeof checks[2], "Picture in memory: WRONG, see the log");
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 9: what a buffer object keeps, and where ---- */
#define M1D_BYTES9 (8u << 20)
static uint32_t *s1d_old, *s1d_new, *s2d_old, *s2d_new;     /* 1D memory; a sum of each 4 KB of the 2D */
static void snap9(uint32_t *d1, uint32_t *d2)
{
    memcpy(d1, m1d, M1D_BYTES9);
    static uint32_t pg[1024];
    for (unsigned p = 0; p < M2D_BYTES / 4096; p++) {
        memcpy(pg, (uint8_t *)m2d + p * 4096, 4096);
        uint32_t h = 0;
        for (int i = 0; i < 1024; i++) h = h * 31 + pg[i];
        d2[p] = h;
    }
}
static float as_float(uint32_t w) { float f; memcpy(&f, &w, 4); return f; }
/* what changed since the last snapshot: runs of 1D words (gaps under 8 joined), 2D pages */
static void diff9(const char *what)
{
    snap9(s1d_new, s2d_new);
    say("%s:\n", what);
    const unsigned n = M1D_BYTES9 / 4;
    int runs = 0, words = 0;
    for (unsigned i = 0; i < n; i++) {
        if (s1d_new[i] == s1d_old[i]) continue;
        unsigned a = i, e = i;
        while (++i < n && i - e < 8)
            if (s1d_new[i] != s1d_old[i]) e = i;
        words += (int)(e - a + 1);
        if (runs++ < 10) {
            say("  1D physical 0x%08x, %u words:", 0x06000000u + a * 4, e - a + 1);
            for (unsigned k = a; k <= e && k < a + 24; k++) say(" %08x", (unsigned)s1d_new[k]);
            say("\n   as floats:");
            for (unsigned k = a; k <= e && k < a + 12; k++) say(" %g", (double)as_float(s1d_new[k]));
            say("\n");
        }
        i = e;
    }
    int pages = 0;
    say("  1D: %d runs, %d words changed; 2D: 4 KB pages changed:", runs, words);
    for (unsigned p = 0; p < M2D_BYTES / 4096; p++)
        if (s2d_new[p] != s2d_old[p] && pages++ < 16) say(" 0x%08x", (unsigned)(M2D_PHYS + p * 4096));
    say(" (%d)\n", pages);
    uint32_t *t = s1d_old; s1d_old = s1d_new, s1d_new = t;
    t = s2d_old; s2d_old = s2d_new, s2d_new = t;
}
static int same9(int dx)    /* buffer objects vs our arrays, 16 points, moved dx pixels */
{
    uint32_t a[16];
    for (int pass = 0; pass < 2; pass++) {
        m8 = pass ? 6 : 0;
        glLoadIdentity();
        glTranslatex(dx << 16, 0, 0);
        d8(NQ7);
        glLoadIdentity();
        glFinish();
        int bad = 0;
        for (int k = 0; k < 16; k++) {
            uint32_t p = pixel(10 + k % 4 * 80, 10 + k / 4 * 60);
            if (!pass) a[k] = p; else bad += p != a[k];
        }
        eglSwapBuffers(dpy, surf);
        if (pass) return bad;
    }
    return 0;
}
static int moved9;
static void d9(int n)       /* the buffer objects drawn somewhere else each frame */
{
    glLoadIdentity();
    glTranslatex((moved9++ & 7) << 16, 0, 0);
    m8 = 6;
    d8(n);
    glLoadIdentity();
}
static int round9(void)
{
    title = "GPU TEST 9";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    batch8_make();

    step("buffer objects: drawn the same as our arrays?");
    int bad0 = same9(0), bad8 = same9(8);
    say("16 points: %d differ; moved 8 pixels by the matrix: %d differ\n", bad0, bad8);

    step("buffer objects: how long glBufferData takes");
    long long t0 = now_us();
    for (int r = 0; r < 10; r++) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo8[0]);
        glBufferData(GL_ARRAY_BUFFER, NQ7 * 6 * 2 * 2, v7, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    double ms_v = (now_us() - t0) / 10000.0;
    t0 = now_us();
    for (int r = 0; r < 10; r++) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo8[1]);
        glBufferData(GL_ARRAY_BUFFER, NQ7 * 6 * 2 * 4, t7, GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    double ms_t = (now_us() - t0) / 10000.0;
    say("2000 quads (12000 vertices): positions (short) %.2f ms, texture coordinates (fixed) %.2f ms\n", ms_v, ms_t);
    run("buffers moved each frame", d9, NQ7, NQ7, "k quads/s", 1e3);
    Result *r = &res[nres - 1];
    double moved_cpu = r->cpu * r->ms / 100;
    say("  CPU %.2f ms a frame\n", moved_cpu);

    step("buffer objects: where their data goes");
    alarm(60);
    s1d_old = malloc(M1D_BYTES9), s1d_new = malloc(M1D_BYTES9);
    s2d_old = malloc(M2D_BYTES / 4096 * 4), s2d_new = malloc(M2D_BYTES / 4096 * 4);
    int found = 0;
    if (s1d_old && s1d_new && s2d_old && s2d_new) {
        static const short pv[6] = {11, 22, 33, 44, 55, 66};
        static const GLfixed pt[6] = {0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000};
        static const GLubyte pc[12] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc};
        GLuint b[3];
        glFinish();
        snap9(s1d_old, s2d_old);
        diff9("nothing done (what changes by itself)");
        glGenBuffers(3, b);
        glBindBuffer(GL_ARRAY_BUFFER, b[0]);
        glBufferData(GL_ARRAY_BUFFER, sizeof pv, pv, GL_STATIC_DRAW);
        glFinish();
        diff9("glBufferData: 3 positions, short (11, 22) (33, 44) (55, 66)");
        glBindBuffer(GL_ARRAY_BUFFER, b[1]);
        glBufferData(GL_ARRAY_BUFFER, sizeof pt, pt, GL_STATIC_DRAW);
        glFinish();
        diff9("glBufferData: 3 texture coordinates, fixed 0x1000 .. 0x6000");
        glBindBuffer(GL_ARRAY_BUFFER, b[2]);
        glBufferData(GL_ARRAY_BUFFER, sizeof pc, pc, GL_STATIC_DRAW);
        glFinish();
        diff9("glBufferData: 3 colors, bytes 11 22 33 .. cc");
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        diff9("glClear (the picture's own pages)");
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex4[0]);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        glBindBuffer(GL_ARRAY_BUFFER, b[0]);
        glVertexPointer(2, GL_SHORT, 0, 0);
        glBindBuffer(GL_ARRAY_BUFFER, b[1]);
        glTexCoordPointer(2, GL_FIXED, 0, 0);
        glBindBuffer(GL_ARRAY_BUFFER, b[2]);
        glColorPointer(4, GL_UNSIGNED_BYTE, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glFinish();
        diff9("drawn from them once");
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glFinish();
        diff9("drawn from them again");
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDisableClientState(GL_COLOR_ARRAY);
        glVertexPointer(2, GL_SHORT, 0, pv);
        glTexCoordPointer(2, GL_FIXED, 0, pt);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glFinish();
        diff9("the same drawn from our own arrays");
        found = 1;
    } else say("no memory for the snapshots\n");
    alarm(0);
    snprintf(checks[0], sizeof checks[0], "Buffer objects: %s", bad0 || bad8 ? "draw WRONG" : "draw right, moved too");
    snprintf(checks[1], sizeof checks[1], "Moved each frame: CPU %.1f ms for 2000 quads", moved_cpu);
    snprintf(checks[2], sizeof checks[2], "%s", found ? "Where the data goes: see the log" : "Snapshots: WRONG, no memory");
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 10: vertices written by us into a buffer object's memory ----
   Round 9: the library keeps a buffer object's data as given, in the 1D
   memory, and its draw command points the GPU at it (positions, colors,
   texture coordinates: physical address, stride, format). */
typedef struct { short x, y, u, v; GLubyte c[4]; } V10;    /* 12 bytes, interleaved */
#define NV10 (NQ7 * 6)
static V10 *vsrc10;
static GLuint vb10[2];
static uint8_t *vmem10[2];
static int mode10, frame10;
static long find10(uint32_t w0, uint32_t w1)
{
    static uint32_t chunk[1024];
    for (unsigned p = 0; p < M1D_BYTES9 / 4096; p++) {
        memcpy(chunk, (uint8_t *)m1d + p * 4096, 4096);
        for (int i = 0; i < 1023; i++)
            if (chunk[i] == w0 && chunk[i + 1] == w1) return (long)p * 4096 + i * 4;
    }
    return -1;
}
static void draw10(int b, int first, int n)
{
    glBindBuffer(GL_ARRAY_BUFFER, vb10[b]);
    glVertexPointer(2, GL_SHORT, 12, (void *)0);
    glTexCoordPointer(2, GL_SHORT, 12, (void *)4);
    glColorPointer(4, GL_UNSIGNED_BYTE, 12, (void *)8);
    glDrawArrays(GL_TRIANGLES, first, n);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static void tex_matrix10(int on)
{
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    if (on) glScalex(65536 / 32, 65536 / 32, 65536);
    glMatrixMode(GL_MODELVIEW);
}
/* modes: 0 written each frame, 1 call; 1 written, 64 a call; 2 written, 16 a call; 3 not written, 16 a call */
static void d10(int n)
{
    int b = frame10++ & 1;
    if (mode10 < 3) memcpy(vmem10[b], vsrc10, (size_t)n * 6 * sizeof(V10));
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    tex_matrix10(1);
    int per = mode10 == 0 ? n : mode10 == 1 ? 64 : 16;
    for (int i = 0, k = 0; i < n; i += per, k++) {
        glBindTexture(GL_TEXTURE_2D, tex4[k & 3]);
        draw10(b, i * 6, (n - i < per ? n - i : per) * 6);
    }
    tex_matrix10(0);
    glDisableClientState(GL_COLOR_ARRAY);
}
static const char *const name10[4] = {"ours, written, 1 call", "ours, written, 64 a call", "ours, written, 16 a call",
                                     "ours, not written, 16s"};
static int round10(void)
{
    title = "GPU TEST 10";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    batch8_make();
    vsrc10 = malloc(NV10 * sizeof(V10));
    for (int j = 0; j < NV10; j++) {
        V10 *v = &vsrc10[j];
        v->x = v7[j * 2], v->y = v7[j * 2 + 1], v->u = ts8[j * 2], v->v = ts8[j * 2 + 1];
        memcpy(v->c, c7 + j * 4, 4);
    }

    step("finding our buffer objects' memory");
    alarm(60);
    long off[2] = {-1, -1};
    static V10 mk[NV10];
    glGenBuffers(2, vb10);
    for (int b = 0; b < 2; b++) {
        memcpy(mk, vsrc10, sizeof mk);
        mk[0].x = 0x7a11, mk[0].y = (short)(0x3c5e + b), mk[0].u = 0x1357, mk[0].v = 0x2468;
        glBindBuffer(GL_ARRAY_BUFFER, vb10[b]);
        glBufferData(GL_ARRAY_BUFFER, sizeof mk, mk, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glFinish();
        off[b] = find10((uint32_t)(0x3c5e + b) << 16 | 0x7a11, 0x24681357u);
        say("buffer %d (%u KB): %s", b, (unsigned)(sizeof mk >> 10), off[b] < 0 ? "not found\n" : "");
        if (off[b] >= 0) say("at physical 0x%08lx\n", 0x06000000ul + off[b]), vmem10[b] = (uint8_t *)m1d + off[b];
    }
    alarm(0);
    int ok = 0, bad = -1;
    double cpu[4] = {0, 0, 0, 0}, write_ms = 0;
    if (off[0] >= 0 && off[1] >= 0) {
        step("ours drawn the same as the library's own copy?");
        uint32_t a[16];
        for (int pass = 0; pass < 2; pass++) {
            if (pass) mode10 = 0, d10(NQ7);
            else m8 = 0, d8(NQ7);      /* round 7's arrays: the same quads, colors and texture */
            glFinish();
            if (!pass) bad = 0;
            for (int k = 0; k < 16; k++) {
                uint32_t p = pixel(10 + k % 4 * 80, 10 + k / 4 * 60);
                if (!pass) a[k] = p; else bad += p != a[k];
            }
            eglSwapBuffers(dpy, surf);
        }
        ok = bad == 0;
        say("16 points: %d differ: %s\n", bad, ok ? "right" : "WRONG");
        step("writing 2000 quads' vertices (144 KB)");
        long long t0 = now_us();
        for (int r = 0; r < 20; r++) memcpy(vmem10[r & 1], vsrc10, NV10 * sizeof(V10));
        write_ms = (now_us() - t0) / 20000.0;
        say("%.2f ms (%.0f MB/s)\n", write_ms, NV10 * sizeof(V10) / 1000.0 / write_ms);
        for (int m = 0; m < 4; m++) {
            mode10 = m;
            run(name10[m], d10, NQ7, NQ7, "k quads/s", 1e3);
            Result *r = &res[nres - 1];
            cpu[m] = r->cpu * r->ms / 100;
            int per = m == 0 ? NQ7 : m == 1 ? 64 : 16;
            say("  CPU %.2f ms a frame (%d calls a frame)\n", cpu[m], (NQ7 + per - 1) / per);
        }
    }
    snprintf(checks[0], sizeof checks[0], "Our own vertices: %s", off[0] < 0 || off[1] < 0 ? "buffers not found (WRONG)"
             : ok ? "drawn right" : "drawn WRONG");
    snprintf(checks[1], sizeof checks[1], "2000 quads: write %.1f ms; CPU %.1f in 1 call", write_ms, cpu[0]);
    snprintf(checks[2], sizeof checks[2], "CPU %.1f ms 64 a call, %.1f 16 a call", cpu[1], cpu[2]);
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 11: what a draw call's time is: the library's own work, or waiting for the GPU ---- */
static int size11, per11, binds11;
static void make11(int sz)     /* round 10's quads at sz x sz pixels, into buffer 0 */
{
    static const int cx[6] = {0, 1, 0, 1, 1, 0}, cy[6] = {0, 0, 1, 0, 1, 1};
    for (int i = 0; i < NQ7; i++) {
        int x = (i * 37) % 300, y = (i * 53) % 220;
        for (int k = 0; k < 6; k++) vsrc10[i * 6 + k].x = (short)(x + sz * cx[k]), vsrc10[i * 6 + k].y = (short)(y + sz * cy[k]);
    }
    glFinish();
    memcpy(vmem10[0], vsrc10, NV10 * sizeof(V10));
    size11 = sz;
}
static void d11(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    tex_matrix10(1);
    glBindTexture(GL_TEXTURE_2D, tex4[0]);
    if (binds11)
        for (int i = 0, k = 0; i < n; i += per11, k++) {
            glBindTexture(GL_TEXTURE_2D, tex4[k & 3]);
            draw10(0, i * 6, (n - i < per11 ? n - i : per11) * 6);
        }
    else {
        glBindBuffer(GL_ARRAY_BUFFER, vb10[0]);
        glVertexPointer(2, GL_SHORT, 12, (void *)0);
        glTexCoordPointer(2, GL_SHORT, 12, (void *)4);
        glColorPointer(4, GL_UNSIGNED_BYTE, 12, (void *)8);
        for (int i = 0; i < n; i += per11) glDrawArrays(GL_TRIANGLES, i * 6, (n - i < per11 ? n - i : per11) * 6);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    tex_matrix10(0);
    glDisableClientState(GL_COLOR_ARRAY);
}
static double gpu11(void)   /* one call of all 2000, to glFinish: ms */
{
    per11 = NQ7, binds11 = 0;
    d11(NQ7);
    glFinish();
    long long t0 = now_us();
    for (int r = 0; r < 10; r++) d11(NQ7), glFinish();
    return (now_us() - t0) / 10000.0;
}
static int round11(void)
{
    title = "GPU TEST 11";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    batch8_make();
    vsrc10 = malloc(NV10 * sizeof(V10));
    for (int j = 0; j < NV10; j++) {
        V10 *v = &vsrc10[j];
        v->x = v7[j * 2], v->y = v7[j * 2 + 1], v->u = ts8[j * 2], v->v = ts8[j * 2 + 1];
        memcpy(v->c, c7 + j * 4, 4);
    }
    step("finding our buffer object's memory");
    alarm(60);
    static V10 mk[NV10];
    memcpy(mk, vsrc10, sizeof mk);
    mk[0].x = 0x7a11, mk[0].y = 0x3c5e, mk[0].u = 0x1357, mk[0].v = 0x2468;
    glGenBuffers(1, vb10);
    glBindBuffer(GL_ARRAY_BUFFER, vb10[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof mk, mk, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glFinish();
    long off = find10(0x3c5e7a11u, 0x24681357u);
    alarm(0);
    if (off < 0) {
        say("not found\n");
        snprintf(checks[0], sizeof checks[0], "Buffer: not found (WRONG)");
    } else {
        say("at physical 0x%08lx\n", 0x06000000ul + off);
        vmem10[0] = (uint8_t *)m1d + off;
        static const int sizes[3] = {2, 16, 32};
        double g[3];
        for (int k = 0; k < 3; k++) {
            make11(sizes[k]);
            char nm[48];
            snprintf(nm, sizeof nm, "1 call, %dx%d quads, to glFinish", sizes[k], sizes[k]);
            step(nm);
            g[k] = gpu11();
            say("%.2f ms: %.1f M pixels a second\n", g[k], NQ7 * sizes[k] * sizes[k] / 1000.0 / g[k]);
        }
        static const struct { const char *name; int size, per, binds; } m[6] = {
            {"16 a call, 16px, binds", 16, 16, 1}, {"16 a call, 16px", 16, 16, 0}, {"16 a call, 2px", 2, 16, 0},
            {"4 a call, 2px", 2, 4, 0}, {"16 a call, 32px", 32, 16, 0}, {"64 a call, 32px", 32, 64, 0}};
        double cpu[6];
        for (int k = 0; k < 6; k++) {
            if (size11 != m[k].size) make11(m[k].size);
            per11 = m[k].per, binds11 = m[k].binds;
            run(m[k].name, d11, NQ7, NQ7, "k quads/s", 1e3);
            Result *r = &res[nres - 1];
            cpu[k] = r->cpu * r->ms / 100;
            int calls = (NQ7 + m[k].per - 1) / m[k].per;
            say("  CPU %.2f ms a frame, %d calls: %.0f us a call\n", cpu[k], calls, cpu[k] * 1000 / calls);
        }
        snprintf(checks[0], sizeof checks[0], "GPU, 2000 quads: %.1f/%.1f/%.1f ms (2/16/32px)", g[0], g[1], g[2]);
        snprintf(checks[1], sizeof checks[1], "us a call, 16s: %.0f (2px) %.0f (16) %.0f (32)", cpu[2] * 8, cpu[1] * 8, cpu[4] * 8);
        snprintf(checks[2], sizeof checks[2], "us a call, 2px 4s: %.0f; binds too: %.0f", cpu[3] * 2, cpu[0] * 8);
    }
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

/* ---- version 12: which changes between draw calls cost (round 11: a texture bind ~70-90 us) ---- */
static int mode12;
static void d12(int n)
{
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    tex_matrix10(1);
    glBindTexture(GL_TEXTURE_2D, tex4[0]);
    glBindBuffer(GL_ARRAY_BUFFER, vb10[0]);
    glVertexPointer(2, GL_SHORT, 12, (void *)0);
    glTexCoordPointer(2, GL_SHORT, 12, (void *)4);
    glColorPointer(4, GL_UNSIGNED_BYTE, 12, (void *)8);
    if (mode12 == 4) glEnable(GL_BLEND);
    if (mode12 == 7) glAlphaFuncx(GL_GREATER, 0);
    int per = mode12 == 11 ? 4 : 16;
    for (int i = 0, k = 0; i < n; i += per, k++) {
        switch (mode12) {
        case 1: glBindTexture(GL_TEXTURE_2D, tex4[0]); break;
        case 2: glBindTexture(GL_TEXTURE_2D, tex4[k & 1]); break;
        case 3: case 10: glBindTexture(GL_TEXTURE_2D, tex4[k & 3]); break;
        case 4: glBlendFunc(GL_ONE, k & 1 ? GL_ONE : GL_ZERO); break;
        case 5: if (k & 1) glEnable(GL_BLEND); else glDisable(GL_BLEND); break;
        case 6: if (k & 1) glDisable(GL_TEXTURE_2D); else glEnable(GL_TEXTURE_2D); break;
        case 7: if (k & 1) glEnable(GL_ALPHA_TEST); else glDisable(GL_ALPHA_TEST); break;
        case 8: glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, k & 1 ? GL_REPLACE : GL_MODULATE); break;
        case 9: glLoadIdentity(); glTranslatex((k & 1) << 16, 0, 0); break;
        }
        glDrawArrays(GL_TRIANGLES, i * 6, (n - i < per ? n - i : per) * 6);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glBlendFunc(GL_ONE, GL_ZERO);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glLoadIdentity();
    tex_matrix10(0);
    glDisableClientState(GL_COLOR_ARRAY);
}
static const char *const name12[12] = {
    "nothing changed", "bind: the same texture", "bind: 2 textures in turn", "bind: 4 textures in turn",
    "blend func changed", "blend on/off", "texturing on/off", "alpha test on/off", "tex env changed",
    "matrix changed", "bind 4 in turn, 16px", "nothing, 4 a call"};
static int round12(void)
{
    title = "GPU TEST 12";
    if (!gl_start()) return 2;
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    static uint16_t lab[256 * 16], chk[32 * 32];
    for (int i = 0; i < 256 * 16; i++) lab[i] = BG;
    label_px = lab;
    tex_label = make_tex(256, 16, lab, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColorx(0, 0, 0, 65536);
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 32 * 32; k++) chk[k] = check_texel(k % 32 * 8 + i * 4, k / 32 * 8);
        tex4[i] = make_tex(32, 32, chk, GL_NEAREST);
    }
    batch7_make();
    batch8_make();
    vsrc10 = malloc(NV10 * sizeof(V10));
    for (int j = 0; j < NV10; j++) {
        V10 *v = &vsrc10[j];
        v->x = v7[j * 2], v->y = v7[j * 2 + 1], v->u = ts8[j * 2], v->v = ts8[j * 2 + 1];
        memcpy(v->c, c7 + j * 4, 4);
    }
    step("finding our buffer object's memory");
    alarm(60);
    static V10 mk[NV10];
    memcpy(mk, vsrc10, sizeof mk);
    mk[0].x = 0x7a11, mk[0].y = 0x3c5e, mk[0].u = 0x1357, mk[0].v = 0x2468;
    glGenBuffers(1, vb10);
    glBindBuffer(GL_ARRAY_BUFFER, vb10[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof mk, mk, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glFinish();
    long off = find10(0x3c5e7a11u, 0x24681357u);
    alarm(0);
    double us[12] = {0};
    if (off < 0) say("not found\n");
    else {
        say("at physical 0x%08lx\n", 0x06000000ul + off);
        vmem10[0] = (uint8_t *)m1d + off;
        static const int order[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 10};
        for (int j = 0; j < 12; j++) {
            int k = order[j];
            int sz = k == 10 ? 16 : 2;
            if (size11 != sz) make11(sz);
            mode12 = k;
            run(name12[k], d12, NQ7, NQ7, "k quads/s", 1e3);
            Result *r = &res[nres - 1];
            int calls = k == 11 ? 500 : 125;
            us[k] = r->cpu * r->ms / 100 * 1000 / calls;
            say("  CPU %.2f ms a frame, %d calls: %.0f us a call\n", r->cpu * r->ms / 100, calls, us[k]);
        }
    }
    snprintf(checks[0], sizeof checks[0], "us a call: none %.0f, same tex %.0f, 2 tex %.0f", us[0], us[1], us[2]);
    snprintf(checks[1], sizeof checks[1], "blend func %.0f, blend %.0f, tex on/off %.0f, alpha %.0f", us[4], us[5], us[6], us[7]);
    snprintf(checks[2], sizeof checks[2], "env %.0f, matrix %.0f; 4 tex: %.0f, at 16px %.0f", us[8], us[9], us[3], us[10]);
    step("results");
    alarm(0);
    static uint16_t big[512 * 256];
    draw_results(big, 512);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    gl_end();
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IONBF, 0);      /* the GL library's own messages, in order */
    if (argc == 3 && !strcmp(argv[1], "--selftest")) return selftest(argv[2]);
    int gl = argc == 2 && !strcmp(argv[1], "--gl"), disp = argc == 2 && !strcmp(argv[1], "--display");
    int r5 = argc == 2 && !strcmp(argv[1], "--round5"), r6 = argc == 2 && !strcmp(argv[1], "--round6");
    int r7 = argc == 2 && !strcmp(argv[1], "--round7"), r8 = argc == 2 && !strcmp(argv[1], "--round8");
    int r9 = argc == 2 && !strcmp(argv[1], "--round9"), r10 = argc == 2 && !strcmp(argv[1], "--round10");
    int r11 = argc == 2 && !strcmp(argv[1], "--round11"), r12 = !gl && !disp && !r5 && !r6 && !r7 && !r8 && !r9 && !r10 && !r11;
    say(gl ? "GPU test 3 (gputest --gl, 2026-12-14)\n" : disp ? "GPU test 4: the display (gputest --display)\n"
        : r5 ? "GPU test 5: timer 3, pacing, the LCD at 60 and 120 Hz (gputest --round5)\n"
        : r6 ? "GPU test 6: what the PS1's GL renderer needs (gputest --round6)\n"
        : r7 ? "GPU test 7: round 6's misses, batching, where GL's picture is (gputest --round7)\n"
        : r8 ? "GPU test 8: where a batch's CPU time goes (gputest --round8)\n"
        : r9 ? "GPU test 9: what a buffer object keeps, and where (gputest --round9)\n"
        : r10 ? "GPU test 10: vertices written by us into a buffer object (gputest --round10)\n"
        : r11 ? "GPU test 11: a draw call's time: the library's work, or waiting for the GPU? (gputest --round11)\n"
        : "GPU test 12: which changes between draw calls cost (gputest, 2026-12-14)\n");
    __cxa_atexit(at_exit, 0, 0);
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGALRM, SIGTERM, SIGINT};
    for (unsigned i = 0; i < sizeof sigs / sizeof sigs[0]; i++) signal(sigs[i], on_signal);
    mlc_save();
    evfd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
    if (r6 || r7 || r8 || r9 || r10 || r11 || r12) {
        int r = r12 ? round12() : r11 ? round11() : r10 ? round10() : r9 ? round9() : r8 ? round8() : r7 ? round7() : round6();
        finished = 1;
        say("done\n");
        return r;
    }
    if (!gl) {
        int r = disp ? display_round() : round5();
        if (hw_restore) hw_restore();
        alarm(0);
        if (mlc_diff("at the end")) mlc_restore(), mlc_diff("after ours");
        finished = 1;
        say("done\n");
        return r;
    }
    title = "GPU TEST 3";

    up[0] = malloc(256 * 224 * 2), up[1] = malloc(256 * 224 * 2);
    fr[0] = malloc(256 * 224 * 2), fr[1] = malloc(256 * 224 * 2);
    label_px = malloc(256 * 16 * 2);
    uint16_t *big = calloc(512 * 256, 2), *chk = malloc(256 * 256 * 2);
    tri_v = malloc(NTRI * 6 * 2), tri_t = malloc(NTRI * 6 * 2), tri_c = malloc(NTRI * 3 * 4);
    if (!up[0] || !up[1] || !fr[0] || !fr[1] || !label_px || !big || !chk || !tri_v || !tri_t || !tri_c) {
        say("out of memory\n");
        return 1;
    }
    pattern(up[0], 256, 224, 0), pattern(up[1], 256, 224, 4);
    pattern(fr[0], 256, 224, 0), pattern(fr[1], 256, 224, 4);
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) chk[y * 256 + x] = check_texel(x, y);
    make_tris();
    measure_refresh();
    anim_fb();

    if (!gl_start()) { gl_end(); finished = 1; say("GL did not start: nothing timed\n"); return 2; }
    ortho();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    step("textures");
    tex_check = make_tex(256, 256, chk, GL_NEAREST);
    tex_big = make_tex(512, 256, big, GL_NEAREST);
    for (int i = 0; i < 256 * 16; i++) label_px[i] = BG;
    tex_label = make_tex(256, 16, label_px, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    /* the title, for 2 s */
    draw_results(big, 512);
    for (int y = 14; y < 240; y++)
        for (int x = 0; x < 320; x++) big[y * 512 + x] = BG;
    text(big, 512, 8, 40, "Testing the Caanoo's 3D chip, round 3.", PHOS);
    text(big, 512, 8, 60, "About a minute. The pictures change", PHOS);
    text(big, 512, 8, 74, "and shake: that's the test.", PHOS);
    glBindTexture(GL_TEXTURE_2D, tex_big);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 256, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, big);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    gl_error("the title");
    eglSwapBuffers(dpy, surf);
    usleep(2000000);
    /* a frame in the big texture: DrawTex's check reads (4, 4) of it */
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 320; x++) big[y * 512 + x] = x < 256 && y < 224 ? up[0][y * 256 + x] : 0;
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 256, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, big);

    checks_run();
    if (find_layout()) maps_test();

    tests();
    anim_gl(1);
    anim_gl(0);
    snprintf(checks[3], sizeof checks[3], "Screen %.2f Hz; GPU swaps every %.2f ms",
             refresh_ms ? 1000 / refresh_ms : 0.0, nres ? res[nres - 1].ms : 0.0);

    step("results");
    alarm(0);
    draw_results(big, 512);
    glBindTexture(GL_TEXTURE_2D, tex_big);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 256, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, big);
    glEnable(GL_TEXTURE_2D);
    quad_part(0, 0, 320, 240, 320, 240);
    eglSwapBuffers(dpy, surf);
    button_pressed();
    for (int i = 0; i < 3000 && !button_pressed(); i++) usleep(20000);
    say("display waits failed %d times in all\n", oal_wait_fails);
    gl_end();
    finished = 1;
    say("done\n");
    return 0;
}
