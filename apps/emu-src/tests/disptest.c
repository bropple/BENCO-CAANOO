/* Caanoo display test: can the display controller's video layer stretch a GBA
 * picture for us, and how does it look next to the emulators' software scaler?
 *
 * The POLLUX databook (chapter 20, MLC) says only the video layer scales, only
 * from YUV 4:2:0 in "2D block" memory, and only bilinear when growing. This
 * program:
 *   1. logs the primary MLC's registers (and the secondary's, TV-out), the MLC
 *      clock and the memory controller's BLOCKDISP bit: read only;
 *   2. checks that the video layer is off and that the memory it will use
 *      (physical 0x05800000-0x058A0000, past Linux's mem=86M and past the
 *      framebuffer at 0x05600000) is no layer's picture; if anything is off it
 *      stops here;
 *   3. times what a frame costs each way: the YUV conversion (plain, and with
 *      tables), copying it into the video layer's memory, and the emulators'
 *      own software scaler (Fit, sharp and smoothed);
 *   4. shows one 240x160 test picture six ways, each for 8 s or until a button:
 *      1 software Fit + smoothing (the emulators' way), 2 hardware Fit,
 *      3 hardware Full, 4 hardware 1:1 (no scaling: YUV 4:2:0 alone),
 *      5 software 1:1, 6 hardware Full under the framebuffer, black made
 *      see-through, with an FPS counter and a message drawn on top (how an
 *      emulator would show its overlays);
 *   5. puts back every register it changed (video layer, priority, layer 1's
 *      transparency) as they were (also on a crash, and after 120 s whatever
 *      happens).
 * Only the primary MLC (the LCD) is changed. Log on stdout.
 * Built for the PC with -DFAKE (tests/test_disptest.sh): no hardware, memory
 * stands in for the registers and buffers, and each step's screen is written to
 * step<n>.ppm, the YUV picture turned back into RGB to yuv.ppm. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../../matchfiled-src/src/font.h"

#define FBIOGET_FSCREENINFO 0x4602
struct fb_fix_screeninfo {
    char id[16];
    unsigned long smem_start;
    uint32_t smem_len, type, type_aux, visual;
    uint16_t xpanstep, ypanstep, ywrapstep;
    uint32_t line_length;
    unsigned long mmio_start;
    uint32_t mmio_len, accel;
    uint16_t reserved[3];
};

#define W 240
#define H 160
#define SW 320
#define SH 240

/* where the YUV picture goes: segment 5, y 0x800.. (physical 0x05800000), in the
   display array window (0x2...) that the video layer reads through */
#define SEG 5
#define YROW 0x800
#define BUF_PHYS 0x05800000u
#define BUF_LEN 0xA0000u                    /* 160 rows of 4096 */
#define WIN_PHYS (0x20000000u | BUF_PHYS)
#define ADDR(x, y) (0x20000000u | (SEG << 24) | ((uint32_t)(y) << 12) | (uint32_t)(x))
#define CB_X 1024
#define CR_X 2048

static volatile uint32_t *mlc;              /* 0xC0004000: primary at 0, secondary at 0x400/4 */
static uint32_t saved[0xC0 / 4];
static int changed;
static uint8_t *fb;
static int fb_line = SW * 3;

static void put_back(void)
{
    if (!changed) return;
    for (int o = 0x74; o <= 0xB8; o += 4) {
        if (o == 0x7C || o == 0x88) continue;
        mlc[o / 4] = saved[o / 4];
    }
    mlc[0x64 / 4] = saved[0x64 / 4];
    mlc[0x58 / 4] = saved[0x58 / 4] | 1 << 4;       /* layer 1 (the framebuffer) as it was */
    mlc[0x7C / 4] = saved[0x7C / 4] | 1 << 4;       /* the video layer as it was, applied */
    mlc[0x00 / 4] = (saved[0] & ~(1u << 3)) | 1 << 3; /* priority as it was, applied */
    changed = 0;
}
static void on_signal(int sig)
{
    put_back();
    static const char m[] = "signal: registers put back\n";
    (void)!write(1, m, sizeof m - 1);
    _exit(128 + sig);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* ---- the test picture, RGB565 */
static uint16_t pic[H][W];
static uint16_t rgb(int r, int g, int b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }
static void pic_text(int x, int y, const char *s, uint16_t c)
{
    for (; *s; s++, x += FONT12_W)
        for (int r = 0; r < FONT12_H; r++)
            for (int b = 0; b < FONT12_W; b++)
                if (font12_bits[*s - 32][r] >> b & 1 && x + b < W && y + r < H) pic[y + r][x + b] = c;
}
static void make_picture(void)
{
    static const int bars[8][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
                                   {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0}};
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint16_t c;
            if (y < 32) c = rgb(bars[x / 30][0], bars[x / 30][1], bars[x / 30][2]);
            else if (y < 64) c = x < 120 ? (x & 1 ? 0 : 0xffff) : ((x ^ y) & 1 ? 0 : 0xffff);   /* lines, checks */
            else if (y < 96) c = x < 120 ? ((x / 3) & 1 ? rgb(0, 200, 0) : rgb(255, 0, 0))        /* red/green, 3 wide */
                                         : (x & 1 ? rgb(0, 0, 255) : rgb(255, 255, 0));          /* blue/yellow */
            else if (y < 112) c = rgb(x * 255 / (W - 1), x * 255 / (W - 1), x * 255 / (W - 1));
            else if (y < 136) c = rgb(0, 0, 96);
            else c = ((x + y) % 8 == 0 || (x - y + 400) % 12 == 0) ? 0xffff : rgb(40, 40, 40);
            pic[y][x] = c;
        }
    pic_text(4, 118, "Aa Bb 0123 GBA", 0xffff);
    pic_text(132, 118, "HUD 99", rgb(255, 255, 0));
    for (int x = 0; x < W; x++) pic[0][x] = pic[H - 1][x] = 0xffff;
    for (int y = 0; y < H; y++) pic[y][0] = pic[y][W - 1] = 0xffff;
}

/* ---- RGB565 -> YUV 4:2:0 (the databook's formulas inverted: full range, BT.601) */
static uint8_t ybuf[H][W], cbbuf[H / 2][W / 2], crbuf[H / 2][W / 2];
static void to_yuv(void)
{
    for (int y = 0; y < H; y += 2)
        for (int x = 0; x < W; x += 2) {
            int cb = 0, cr = 0;
            for (int k = 0; k < 4; k++) {
                uint16_t p = pic[y + (k >> 1)][x + (k & 1)];
                int r = (p >> 11) << 3, g = ((p >> 5) & 63) << 2, b = (p & 31) << 3;
                ybuf[y + (k >> 1)][x + (k & 1)] = (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
                cb += (-43 * r - 85 * g + 128 * b) >> 8;
                cr += (128 * r - 107 * g - 21 * b) >> 8;
            }
            cbbuf[y / 2][x / 2] = (uint8_t)(cb / 4 + 128);
            crbuf[y / 2][x / 2] = (uint8_t)(cr / 4 + 128);
        }
}

/* The same with tables, no multiplies: an RGB565 pixel's high byte and low
   byte each add their share. ty_*: Y * 256 (+ rounding); tc_*: Cb and Cr * 16,
   biased to stay positive, packed in 16-bit fields, so the four pixels of a 2x2
   block add up in one word. */
static uint16_t ty_hi[256], ty_lo[256];
static uint32_t tc_hi[256], tc_lo[256];
static void yuv_tables(void)
{
    double cbmin_lo = 0, crmin_lo = 0;
    for (int v = 0; v < 256; v++) {          /* the low byte's lowest shares, to bias them */
        int g = (v >> 5) << 2, b = (v & 31) << 3;
        double cb = (-85.0 * g + 128.0 * b) / 16, cr = (-107.0 * g - 21.0 * b) / 16;
        if (cb < cbmin_lo) cbmin_lo = cb;
        if (cr < crmin_lo) crmin_lo = cr;
    }
    int cbb_lo = (int)(-cbmin_lo) + 1, crb_lo = (int)(-crmin_lo) + 1;
    for (int v = 0; v < 256; v++) {
        int r = (v >> 3) << 3, gh = (v & 7) << 5;           /* as the high byte */
        int gl = (v >> 5) << 2, b = (v & 31) << 3;          /* as the low byte */
        ty_hi[v] = (uint16_t)(77 * r + 150 * gh + 128);
        ty_lo[v] = (uint16_t)(150 * gl + 29 * b);
        int cbh = (int)((-43.0 * r - 85.0 * gh) / 16 + 2048 - cbb_lo + 0.5);
        int crh = (int)((128.0 * r - 107.0 * gh) / 16 + 2048 - crb_lo + 0.5);
        int cbl = (int)((-85.0 * gl + 128.0 * b) / 16 + cbb_lo + 0.5);
        int crl = (int)((-107.0 * gl - 21.0 * b) / 16 + crb_lo + 0.5);
        if (cbh < 0 || crh < 0 || cbl < 0 || crl < 0) printf("BUG: a negative table entry\n");
        tc_hi[v] = (uint32_t)cbh | (uint32_t)crh << 16;
        tc_lo[v] = (uint32_t)cbl | (uint32_t)crl << 16;
    }
}
static void to_yuv_fast(void)
{
    for (int y = 0; y < H; y += 2) {
        const uint16_t *s0 = pic[y], *s1 = pic[y + 1];
        uint8_t *y0 = ybuf[y], *y1 = ybuf[y + 1], *cb = cbbuf[y / 2], *cr = crbuf[y / 2];
        for (int x = 0; x < W; x += 2) {
            uint32_t p, c;
            p = s0[x];     y0[x] = (uint8_t)((ty_hi[p >> 8] + ty_lo[p & 255]) >> 8);     c = tc_hi[p >> 8] + tc_lo[p & 255];
            p = s0[x + 1]; y0[x + 1] = (uint8_t)((ty_hi[p >> 8] + ty_lo[p & 255]) >> 8); c += tc_hi[p >> 8] + tc_lo[p & 255];
            p = s1[x];     y1[x] = (uint8_t)((ty_hi[p >> 8] + ty_lo[p & 255]) >> 8);     c += tc_hi[p >> 8] + tc_lo[p & 255];
            p = s1[x + 1]; y1[x + 1] = (uint8_t)((ty_hi[p >> 8] + ty_lo[p & 255]) >> 8); c += tc_hi[p >> 8] + tc_lo[p & 255];
            uint32_t vb = (c & 0xffff) >> 6, vr = (c >> 22);           /* / 4 pixels / 16 */
            cb[x / 2] = (uint8_t)(vb > 255 ? 255 : vb);
            cr[x / 2] = (uint8_t)(vr > 255 ? 255 : vr);
        }
    }
}

/* ---- the framebuffer (RGB layer 1, 24 bits B,G,R) */
#define B_(p) (((p) & 0x1f) << 3)
#define G_(p) (((p) >> 3) & 0xfc)
#define R_(p) (((p) >> 8) & 0xf8)
static uint32_t unp(uint32_t p) { return B_(p) | G_(p) << 8 | R_(p) << 16; }
#define AVG8(a, b) (((((a) ^ (b)) & 0xfefefefeu) >> 1) + ((a) & (b)))
static void put(int x, int y, uint32_t c)
{
    uint8_t *o = fb + y * fb_line + x * 3;
    o[0] = c, o[1] = c >> 8, o[2] = c >> 16;
}
static void clear(void) { memset(fb, 0, (size_t)SH * fb_line); }
static void caption(const char *s)
{
    for (int y = 0; y < 13; y++)
        for (int x = 0; x < SW; x++) put(x, y, 0);
    for (int x = 2; *s; s++, x += FONT12_W)
        for (int r = 0; r < FONT12_H; r++)
            for (int b = 0; b < FONT12_W; b++)
                if (font12_bits[*s - 32][r] >> b & 1) put(x + b, r, 0x78b946);   /* the frontend's green */
}
static void soft_one(void)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) put(40 + x, 40 + y, unp(pic[y][x]));
}

/* The emulators' scaler as it is in frontend/retro.c (2026-12-13): each source
   row made into screen bytes once into a cached row, the repeated rows copied or
   averaged, every row memcpy'd to the framebuffer. For timing. */
static void pack4(uint32_t *o, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    o[0] = a | b << 24;
    o[1] = b >> 8 | c << 16;
    o[2] = c >> 16 | d << 8;
}
static void row_4_3(const uint16_t *s, uint32_t *o, int smooth)
{
    if (smooth)
        for (int x = 0; x < 240; x += 3, s += 3, o += 3) {
            uint32_t a = unp(s[0]), b = unp(s[1]);
            pack4(o, a, AVG8(a, b), b, unp(s[2]));
        }
    else
        for (int x = 0; x < 240; x += 3, s += 3, o += 3) {
            uint32_t a = unp(s[0]);
            pack4(o, a, a, unp(s[1]), unp(s[2]));
        }
}
static void emu_fit(int smooth)
{
    static uint32_t ra[SW * 3 / 4], rb[SW * 3 / 4], mixw[SW * 3 / 4];
    uint32_t *cur = ra, *nxt = rb;
    int prev = -1, nxt_sy = -1, oh = H * 4 / 3, y0 = (SH - oh) / 2;
    for (int y = 0; y < oh; y++) {
        int sy = y * H / oh;
        const uint32_t *out = cur;
        if (sy != prev) {
            if (sy == nxt_sy) { uint32_t *t = cur; cur = nxt, nxt = t, nxt_sy = -1; }
            else row_4_3(pic[sy], cur, smooth);
            out = cur;
        } else if (smooth && sy + 1 < H) {
            if (nxt_sy != sy + 1) { row_4_3(pic[sy + 1], nxt, smooth); nxt_sy = sy + 1; }
            for (int i = 0; i < SW * 3 / 4; i++) mixw[i] = AVG8(cur[i], nxt[i]);
            out = mixw;
        }
        memcpy(fb + (y0 + y) * fb_line, out, SW * 3);
        prev = sy;
    }
}

/* ---- the video layer */
static void video(int left, int top, int ow, int oh, int filter, int under)
{
    uint32_t hs, vs;
    if (filter && ow > W) hs = (uint32_t)((W - 1) << 11) / (uint32_t)(ow - 1);
    else hs = (uint32_t)(W << 11) / (uint32_t)ow;
    if (filter && oh > H) vs = (uint32_t)((H - 1) << 11) / (uint32_t)(oh - 1);
    else vs = (uint32_t)(H << 11) / (uint32_t)oh;
    changed = 1;
    mlc[0x74 / 4] = (uint32_t)(left & 0xfff) << 16 | ((left + ow - 1) & 0xfff);
    mlc[0x78 / 4] = (uint32_t)(top & 0xfff) << 16 | ((top + oh - 1) & 0xfff);
    mlc[0x80 / 4] = 4096;
    mlc[0x84 / 4] = 0;                                  /* no alpha */
    mlc[0x8C / 4] = ADDR(0, YROW);
    mlc[0x90 / 4] = ADDR(CB_X, YROW);
    mlc[0x94 / 4] = ADDR(CR_X, YROW);
    mlc[0x98 / 4] = 4096;
    mlc[0x9C / 4] = 4096;
    mlc[0xA0 / 4] = (filter ? 1u << 28 : 0) | hs;
    mlc[0xA4 / 4] = (filter ? 1u << 28 : 0) | vs;
    mlc[0xA8 / 4] = 0;                                  /* brightness, contrast as is */
    for (int o = 0xAC; o <= 0xB8; o += 4) mlc[o / 4] = 0x40000040;   /* hue, saturation as is */
    mlc[0x7C / 4] = 1u << 15 | 1u << 14 | 1u << 5 | 1u << 4;        /* line buffer on, layer on, apply */
    if (under) {                                        /* under layer 1: its black is see-through */
        mlc[0x64 / 4] = (saved[0x64 / 4] & 0xff000000u) | 0x000000;
        mlc[0x58 / 4] = saved[0x58 / 4] | 1u << 0 | 1u << 4;
    } else {
        mlc[0x64 / 4] = saved[0x64 / 4];
        mlc[0x58 / 4] = saved[0x58 / 4] | 1u << 4;
    }
    mlc[0x00 / 4] = (mlc[0x00 / 4] & ~(3u << 8)) | (under ? 2u : 0u) << 8 | 1u << 3;   /* priority, apply */
    printf("video layer: (%d,%d) %dx%d, HSCALE %08x VSCALE %08x%s\n", left, top, ow, oh,
           (unsigned)mlc[0xA0 / 4], (unsigned)mlc[0xA4 / 4], under ? ", under layer 1 (black see-through)" : "");
}
#ifdef FAKE
static void dump_ppm(const char *name)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SW, SH);
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++) {
            const uint8_t *p = fb + y * fb_line + x * 3;
            uint8_t c[3] = {p[2], p[1], p[0]};
            fwrite(c, 1, 3, f);
        }
    fclose(f);
}
static void dump_yuv(void)   /* what the video layer should show at 1:1 */
{
    FILE *f = fopen("yuv.ppm", "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int Y = ybuf[y][x], cb = cbbuf[y / 2][x / 2] - 128, cr = crbuf[y / 2][x / 2] - 128;
            int v[3] = {Y + (359 * cr >> 8), Y - ((88 * cb + 183 * cr) >> 8), Y + (454 * cb >> 8)};
            uint8_t c[3];
            for (int k = 0; k < 3; k++) c[k] = (uint8_t)(v[k] < 0 ? 0 : v[k] > 255 ? 255 : v[k]);
            fwrite(c, 1, 3, f);
        }
    fclose(f);
}
#endif
/* what an emulator draws over its picture: the FPS counter (a box in a
   near-black, which is not the see-through black) and a message */
static void overlays(void)
{
    static const char *const t[2] = {"60 fps", "State 1 saved"};
    for (int k = 0; k < 2; k++) {
        int y0 = k ? SH - 12 : 14, w = (int)strlen(t[k]) * FONT12_W + 4;
        for (int y = y0; y < y0 + 12; y++)
            for (int x = 0; x < w; x++) put(x, y, 0x010101);
        for (const char *s = t[k]; *s; s++)
            for (int r = 0; r < FONT12_H; r++)
                for (int b = 0; b < FONT12_W; b++)
                    if (font12_bits[*s - 32][r] >> b & 1) put(2 + (int)(s - t[k]) * FONT12_W + b, y0 + r,
                                                              k ? 0xf8fcf8 : 0x78b946);
    }
}
static void video_off(void)
{
    mlc[0x7C / 4] = (mlc[0x7C / 4] & ~(1u << 5)) | 1u << 4;
}

/* ---- buttons: any press ends a step */
static int evfd = -1;
static __attribute__((unused)) int wait_step(double secs)
{
    double end = now() + secs;
    struct { uint32_t sec, usec; uint16_t type, code; int32_t value; } ev;
    while (read(evfd, &ev, sizeof ev) == (ssize_t)sizeof ev) {}   /* old presses */
    while (now() < end) {
        if (evfd >= 0)
            while (read(evfd, &ev, sizeof ev) == (ssize_t)sizeof ev)
                if (ev.type == 1 && ev.value == 1) return 1;
        usleep(20000);
    }
    return 0;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
#ifdef FAKE
    static uint32_t fake_io[0x400], fake_mc[0x400];
    fake_io[0] = 0x00000c02;                            /* enabled, video layer below both */
    fake_io[0x6C / 4] = 0x05600000;                     /* layer 1: the framebuffer */
    void *io = fake_io, *mc = fake_mc;
#else
    int mem = open("/dev/mem", O_RDWR | O_SYNC);
    if (mem < 0) { perror("/dev/mem"); return 1; }
    void *io = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0xC0004000);
    void *mc = mmap(NULL, 0x1000, PROT_READ, MAP_SHARED, mem, 0xC0014000);
#endif
    if (io == MAP_FAILED || mc == MAP_FAILED) { perror("mmap registers"); return 1; }
    mlc = io;

    /* 1. read only */
    printf("== MLC registers (offset: primary secondary)\n");
    for (int o = 0; o < 0xC0; o += 4) {
        saved[o / 4] = mlc[o / 4];
        printf("%03x: %08x %08x\n", o, (unsigned)mlc[o / 4], (unsigned)mlc[(0x400 + o) / 4]);
    }
    printf("MLCCLKENB %08x %08x\n", (unsigned)mlc[0x3C0 / 4], (unsigned)mlc[0x7C0 / 4]);
    uint16_t memcontrol = *(volatile uint16_t *)((uint8_t *)mc + 0x80A);
    printf("MEMCONTROL %04x (BLOCKDISP %d)\n", memcontrol, memcontrol & 1);

#ifdef FAKE
    struct fb_fix_screeninfo fix = {.smem_start = 0x05600000, .smem_len = 230400, .line_length = SW * 3};
#else
    int fbfd = open("/dev/fb0", O_RDWR);
    struct fb_fix_screeninfo fix;
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &fix) < 0) { perror("/dev/fb0"); return 1; }
#endif
    fb_line = (int)fix.line_length;
    printf("fb0: smem_start %08lx, length %u, line %d\n", fix.smem_start, fix.smem_len, fb_line);

    /* 2. checks */
    int ok = 1;
    if (!(saved[0] & 2)) printf("STOP: the MLC is not enabled\n"), ok = 0;
    if (saved[0x7C / 4] & 1 << 5) printf("STOP: the video layer is already on\n"), ok = 0;
    if (saved[0x6C / 4] != fix.smem_start) printf("note: layer 1's address is not fb0's\n");
    for (int m = 0; m < 2; m++)
        for (int k = 0; k < 2; k++) {                    /* RGB layers 0 and 1 of both MLCs */
            uint32_t a = mlc[(m * 0x400 + (k ? 0x6C : 0x38)) / 4] & 0x0fffffff;
            if (a && a < BUF_PHYS + BUF_LEN && a + 320 * 240 * 4 > BUF_PHYS)
                printf("STOP: MLC %d layer %d's picture (%08x) is in our memory\n", m, k, (unsigned)a), ok = 0;
        }
    if (fix.smem_start < BUF_PHYS + BUF_LEN && fix.smem_start + fix.smem_len > BUF_PHYS)
        printf("STOP: the framebuffer is in our memory\n"), ok = 0;
    if (!ok) return 2;

#ifdef FAKE
    uint8_t *win = calloc(1, BUF_LEN), *lin = win;
    fb = calloc(1, (size_t)SH * fb_line);
#else
    uint8_t *win = mmap(NULL, BUF_LEN, PROT_READ | PROT_WRITE, MAP_SHARED, mem, WIN_PHYS);
    uint8_t *lin = mmap(NULL, BUF_LEN, PROT_READ, MAP_SHARED, mem, BUF_PHYS);
    fb = mmap(NULL, (size_t)SH * fb_line, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
#endif
    if (win == MAP_FAILED || lin == MAP_FAILED || fb == MAP_FAILED) { perror("mmap buffers"); return 1; }

    /* where does a write through the display array window land? */
    for (int i = 0; i < 4096 * 64; i += 4) ((volatile uint32_t *)win)[i / 4] = 0;
    ((volatile uint32_t *)win)[(4096 * 1 + 64) / 4] = 0x11223344;   /* x 64, y 1 */
    int found = -1;
    for (int i = 0; i < 4096 * 64; i += 4)
        if (((volatile uint32_t *)lin)[i / 4] == 0x11223344) { found = i; break; }
    printf("window write at x 64, y 1 (offset %d) reads back linear at offset %d (%s)\n", 4096 + 64, found,
           found == 4096 + 64 ? "linear" : found == 2048 + 64 ? "2D block: 64x32 blocks" : "?");

    signal(SIGSEGV, on_signal), signal(SIGBUS, on_signal), signal(SIGILL, on_signal);
    signal(SIGTERM, on_signal), signal(SIGINT, on_signal), signal(SIGABRT, on_signal);
    signal(SIGALRM, on_signal);
    alarm(120);
#ifndef FAKE
    evfd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
#endif

    make_picture();
    yuv_tables();
    static uint8_t yref[H][W], cbref[H / 2][W / 2], crref[H / 2][W / 2];
    to_yuv();
    memcpy(yref, ybuf, sizeof ybuf), memcpy(cbref, cbbuf, sizeof cbbuf), memcpy(crref, crbuf, sizeof crbuf);
    to_yuv_fast();
    int dmax = 0;
    const uint8_t *a1 = &ybuf[0][0], *b1 = &yref[0][0], *a2 = &cbbuf[0][0], *b2 = &cbref[0][0];
    const uint8_t *a3 = &crbuf[0][0], *b3 = &crref[0][0];
    for (int i = 0; i < H * W; i++) { int d = abs(a1[i] - b1[i]); if (d > dmax) dmax = d; }
    for (int i = 0; i < H * W / 4; i++) {
        int d = abs(a2[i] - b2[i]); if (d > dmax) dmax = d;
        d = abs(a3[i] - b3[i]); if (d > dmax) dmax = d;
    }
    printf("YUV with tables against plain: largest difference %d (of 255)\n", dmax);
    double t0 = now();
    for (int i = 0; i < 100; i++) to_yuv();
    double tp = now();
    for (int i = 0; i < 100; i++) to_yuv_fast();
    double t1 = now();
    for (int i = 0; i < 100; i++) {
        for (int y = 0; y < H; y++) memcpy(win + y * 4096, ybuf[y], W);
        for (int y = 0; y < H / 2; y++) {
            memcpy(win + y * 4096 + CB_X, cbbuf[y], W / 2);
            memcpy(win + y * 4096 + CR_X, crbuf[y], W / 2);
        }
    }
    double t2 = now();
    for (int i = 0; i < 100; i++) emu_fit(0);
    double t3 = now();
    for (int i = 0; i < 100; i++) emu_fit(1);
    double t4 = now();
    printf("a frame, hardware way: RGB565 to YUV 4:2:0 %.2f ms plain, %.2f ms with tables; copy into the "
           "window %.2f ms\n", (tp - t0) * 10, (t1 - tp) * 10, (t2 - t1) * 10);
    printf("a frame, software way (the emulators' scaler): Fit %.2f ms sharp, %.2f ms smoothed\n",
           (t3 - t2) * 10, (t4 - t3) * 10);
    int bad = 0;
    for (int y = 0; y < H; y++) bad += memcmp(win + y * 4096, ybuf[y], W) != 0;
    printf("Y rows read back from the window: %d of %d differ\n", bad, H);

    /* 3. the five pictures */
    static const char *const names[6] = {
        "1 SOFTWARE FIT + SMOOTHING (the emulators)", "2 HARDWARE FIT (bilinear)",
        "3 HARDWARE FULL (bilinear)", "4 HARDWARE 1:1 (YUV 4:2:0, no scaling)", "5 SOFTWARE 1:1",
        "6 HARDWARE FULL UNDER: text must show"};
    for (int step = 0; step < 6; step++) {
        clear();
        caption(names[step]);
        if (step == 0) emu_fit(1);
        else if (step == 1) video(0, 13, SW, 213, 1, 0);
        else if (step == 2) video(0, 0, SW, SH, 1, 0);
        else if (step == 3) video(40, 40, W, H, 0, 0);
        else if (step == 4) video_off(), soft_one();
        else {
            overlays();
            video(0, 0, SW, SH, 1, 1);
        }
#ifdef FAKE
        char name[16];
        snprintf(name, sizeof name, "step%d.ppm", step + 1);
        dump_ppm(name);
        printf("step %s\n", names[step]);
#else
        printf("step %s%s\n", names[step], wait_step(8) ? " (button)" : "");
#endif
    }

    /* 4. as it was */
    put_back();
    alarm(0);
    clear();
    caption("DONE: the display is as it was");
#ifdef FAKE
    dump_yuv();
    return 0;
#endif
    printf("registers put back: CONTROLT %08x, CONTROL2 %08x\n", (unsigned)mlc[0], (unsigned)mlc[0x7C / 4]);
    sleep(2);
    clear();
    return 0;
}
