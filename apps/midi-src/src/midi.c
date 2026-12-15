/* BENCO MIDI: a MIDI file player for the GPH Caanoo. Built with musl (the
 * emulators' toolchain), one static program.
 *
 * Files: MIDI files in midi/ at the SD card's root (MIDI_ROOT, default
 * /mnt/sd), in folders if you like; extra soundfonts (.sf2) in
 * midi/soundfonts/. The built-in soundfont, TimGM6mb.sf2, and settings.cfg in
 * the program's folder (MIDI_APP, default: the working directory).
 *
 * Sound: synth.c (TinySoundFont with integer math: no FPU), 16-bit stereo at
 * 22050 Hz, the only rate /dev/dsp plays cleanly (DESIGN_RULES.md). A thread
 * renders and writes it; the device blocks it when its buffer is full, so the
 * buffer stays full and never runs dry. The thread measures its own load and
 * lowers the number of voices if it falls behind.
 *
 * Controls: buttons and stick (/dev/input/event1), and the touchscreen
 * (/dev/input/event0, calibrated by /etc/pointercal, as the firmware's tslib).
 *
 * Testing (qemu, no devices): MIDI_FB=file MIDI_EV=events MIDI_TS=events
 * MIDI_DSP=file MIDI_FRAMES=n MIDI_DUMP=dir MIDI_SHOTS=f1,f2: n frames of
 * 1/60 s, no pacing, sound rendered in step; an event's seconds field is the
 * frame it happens on.
 * The device's way, in real time: MIDI_THREAD=1 (the sound thread, writing to
 * the MIDI_DSP file at the device's pace), MIDI_PLAY=song.mid (play it at
 * start), MIDI_SECONDS=n (quit after n seconds), MIDI_LOAD_SCALE=k (count
 * the rendering time k times: a slower CPU, for the voice limit).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "synth.h"
#include "../../matchfiled-src/src/font.h"
#include "art.h"
#include "../../common/usbin.h"

#define SCR_W 320
#define SCR_H 240
#define RATE 22050
#define MAX_VOICES 64

/* ------------------------------------------------------------------ basics */
static double t_start;
static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%7.2f ", t_start ? now_s() - t_start : 0.0);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}
static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && *v ? v : def;
}
static int test_frames;         /* MIDI_FRAMES: a test run of that many frames */
static int frame = 1;
static char app_dir[256] = ".", root_dir[256], midi_dir[300], fonts_dir[320], cfg_path[300], fav_path[300];

/* ------------------------------------------------------------------ screen */
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
static int fb_stride = SCR_W * 3;
static uint8_t *fb;

static int fb_open(void)
{
    const char *path = env_or("MIDI_FB", "/dev/fb0");
    int fd = open(path, O_RDWR | O_CLOEXEC | (getenv("MIDI_FB") ? O_CREAT : 0), 0644);
    if (fd < 0) { logf_("no framebuffer %s: %s\n", path, strerror(errno)); return -1; }
    uint32_t var[40] = {0}, fix[20] = {0};
    if (ioctl(fd, FBIOGET_VSCREENINFO, var) == 0 && ioctl(fd, FBIOGET_FSCREENINFO, fix) == 0) {
        uint32_t xres = var[0], yres = var[1], yoff = var[5], bpp = var[6], line = fix[11];
        logf_("fb %ux%u, %u bpp, line %u\n", xres, yres, bpp, line);
        if (xres != SCR_W || yres != SCR_H || bpp != 24) { logf_("the screen is not 320x240 at 24 bits\n"); return -1; }
        if (line) fb_stride = line;
        uint8_t *m = mmap(NULL, (size_t)fb_stride * (yoff + SCR_H), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (m == MAP_FAILED) { logf_("fb mmap: %s\n", strerror(errno)); return -1; }
        fb = m + (size_t)yoff * fb_stride;
    } else {
        fb = calloc(SCR_H, fb_stride);
    }
    return 0;
}

static void fb_dump(void)
{
    const char *dir = getenv("MIDI_DUMP"), *shots = getenv("MIDI_SHOTS");
    if (!dir || !shots) return;
    char key[16], list[512], path[512];
    snprintf(key, sizeof key, ",%d,", frame);
    snprintf(list, sizeof list, ",%s,", shots);
    if (!strstr(list, key)) return;
    snprintf(path, sizeof path, "%s/frame_%05d.ppm", dir, frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++) {
            const uint8_t *p = fb + y * fb_stride + x * 3;
            fputc(p[2], f), fputc(p[1], f), fputc(p[0], f);
        }
    fclose(f);
}

/* ------------------------------------------------------------------ drawing
 * Everything is drawn off-screen (cv) and copied whole: drawing on the
 * visible screen flickers. */
static uint8_t cv[SCR_H * SCR_W * 3], bg[SCR_H * SCR_W * 3];

/* the house colors (the BENCO theme) */
#define C_TEXT 0xcdeab0
#define C_HEAD 0x78b946
#define C_BAR 0x3f5c28
#define C_DIM 0x55703f
#define C_WARN 0xd84a3a
#define C_SEL 0x1f3314
#define C_STAR 0xeecb2e         /* S. Tarr's yellow */

static void fill(int x, int y, int w, int h, uint32_t rgb)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (int j = y; j < y + h; j++) {
        uint8_t *p = cv + (j * SCR_W + x) * 3;
        for (int i = 0; i < w; i++, p += 3) p[0] = rgb, p[1] = rgb >> 8, p[2] = rgb >> 16;
    }
}
static void frame_rect(int x, int y, int w, int h, uint32_t rgb)
{
    fill(x, y, w, 1, rgb), fill(x, y + h - 1, w, 1, rgb);
    fill(x, y, 1, h, rgb), fill(x + w - 1, y, 1, h, rgb);
}

/* text in a font, clipped to columns [x0, x1) */
static void text_f(int big, int x, int y, const char *s, uint32_t rgb, int x0, int x1)
{
    int fw = big ? FONT16_W : FONT12_W, fh = big ? FONT16_H : FONT12_H;
    for (; *s && x < x1; s++, x += fw) {
        if (x + fw <= x0) continue;
        int ch = (uint8_t)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const unsigned char *g = big ? font16_bits[ch - 32] : font12_bits[ch - 32];
        for (int r = 0; r < fh; r++) {
            if (y + r < 0 || y + r >= SCR_H) continue;
            for (int b = 0; b < fw; b++)
                if ((g[r] >> b & 1) && x + b >= x0 && x + b < x1) {
                    uint8_t *p = cv + ((y + r) * SCR_W + x + b) * 3;
                    p[0] = rgb, p[1] = rgb >> 8, p[2] = rgb >> 16;
                }
        }
    }
}
static void text(int x, int y, const char *s, uint32_t rgb) { text_f(1, x, y, s, rgb, 0, SCR_W); }
static void small(int x, int y, const char *s, uint32_t rgb) { text_f(0, x, y, s, rgb, 0, SCR_W); }
static void small_right(int rx, int y, const char *s, uint32_t rgb) { small(rx - (int)strlen(s) * FONT12_W, y, s, rgb); }
#define C_UNSTAR 0x9fb88a                  /* a star taken out, or not yet: its outline */
static void star(int x, int y, uint32_t rgb)   /* a favorite's mark, 9x9; C_UNSTAR: hollow */
{
    static const char *const g[9] = {"....#....", "...###...", "...###...", "#########", ".#######.",
                                     "..#####..", "..#####..", ".###.###.", ".##...##."};
#define STAR_AT(r, c) ((r) >= 0 && (r) < 9 && (c) >= 0 && (c) < 9 && g[r][c] == '#')
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            if (g[r][c] == '#' && (rgb != C_UNSTAR || !STAR_AT(r - 1, c) || !STAR_AT(r + 1, c) ||
                                   !STAR_AT(r, c - 1) || !STAR_AT(r, c + 1)))
                fill(x + c, y + r, 1, 1, rgb);
#undef STAR_AT
}
static void text_center(int cx, int y, const char *s, uint32_t rgb, int big)
{
    int w = (int)strlen(s) * (big ? FONT16_W : FONT12_W);
    text_f(big, cx - w / 2, y, s, rgb, 0, SCR_W);
}

/* an RGBA picture, blended */
static void blit(const unsigned char *src, int w, int h, int x, int y)
{
    for (int j = 0; j < h; j++) {
        if (y + j < 0 || y + j >= SCR_H) continue;
        for (int i = 0; i < w; i++) {
            if (x + i < 0 || x + i >= SCR_W) continue;
            const unsigned char *s = src + (j * w + i) * 4;
            int a = s[3];
            if (!a) continue;
            uint8_t *p = cv + ((y + j) * SCR_W + x + i) * 3;
            p[0] = (uint8_t)((s[2] * a + p[0] * (255 - a)) / 255);
            p[1] = (uint8_t)((s[1] * a + p[1] * (255 - a)) / 255);
            p[2] = (uint8_t)((s[0] * a + p[2] * (255 - a)) / 255);
        }
    }
}

static void present(void)
{
    for (int j = 0; j < SCR_H; j++) memcpy(fb + j * fb_stride, cv + j * SCR_W * 3, SCR_W * 3);
}

/* the background (the BENCO banner's gradient) and the header with the logo */
static void make_bg(void)
{
    for (int y = 0; y < SCR_H; y++) {
        int r = 0x0c + (0x06 - 0x0c) * y / SCR_H, g = 0x14 + (0x0a - 0x14) * y / SCR_H, b = 0x08 + (0x05 - 0x08) * y / SCR_H;
        for (int x = 0; x < SCR_W; x++) {
            uint8_t *p = bg + (y * SCR_W + x) * 3;
            p[0] = (uint8_t)b, p[1] = (uint8_t)g, p[2] = (uint8_t)r;
        }
    }
    memcpy(cv, bg, sizeof cv);
    blit(art_logo, ART_LOGO_W, ART_LOGO_H, 8, 2);
    fill(8, 30, SCR_W - 16, 1, C_BAR);
    fill(8, 214, SCR_W - 16, 1, C_BAR);
    memcpy(bg, cv, sizeof bg);
}

/* ------------------------------------------------------------------ buttons and stick */
enum { K_A = 1 << 0, K_B = 1 << 1, K_X = 1 << 2, K_Y = 1 << 3, K_L = 1 << 4, K_R = 1 << 5,
       K_H1 = 1 << 6, K_H2 = 1 << 7, K_HOME = 1 << 8,
       K_UP = 1 << 9, K_DOWN = 1 << 10, K_LEFT = 1 << 11, K_RIGHT = 1 << 12 };
#define K_DIRS (K_UP | K_DOWN | K_LEFT | K_RIGHT)
static uint32_t dev_keys;                          /* the Caanoo's own buttons, from event1 */
USBIN_CHECK_BITS();
static uint32_t keys, pressed, repeat;
static uint32_t stick_dirs;
static int stick_x = 128, stick_y = 128, rep_count[4];

/* An event is 16 bytes: seconds, microseconds, type, code, value. In tests the
   seconds field is the frame it happens on. */
typedef struct { int fd, have; uint8_t ev[16]; } EvSrc;

static int ev_next(EvSrc *s, uint16_t *type, uint16_t *code, int32_t *value)
{
    if (s->fd < 0) return 0;
    if (!s->have) {
        if (read(s->fd, s->ev, 16) != 16) return 0;
        s->have = 1;
    }
    if (test_frames) {
        int32_t when;
        memcpy(&when, s->ev, 4);
        if (when > frame) return 0;
    }
    *type = s->ev[8] | s->ev[9] << 8, *code = s->ev[10] | s->ev[11] << 8;
    memcpy(value, s->ev + 12, 4);
    s->have = 0;
    return 1;
}

static EvSrc btn_src = {-1, 0, {0}}, ts_src = {-1, 0, {0}};

static uint32_t stick_axis(int v, uint32_t old, uint32_t lo, uint32_t hi)
{
    if (v < 80) return lo;
    if (v > 176) return hi;
    if (v >= 100 && v <= 156) return 0;
    return old & (lo | hi);
}

static void buttons_poll(void)
{
    uint32_t before = keys;
    uint16_t type, code;
    int32_t value;
    while (ev_next(&btn_src, &type, &code, &value)) {
        if (type == 1) {
            uint32_t b = 0;
            switch (code) {
            case 288: b = K_A; break;
            case 289: b = K_Y; break;
            case 290: b = K_B; break;
            case 291: b = K_X; break;
            case 292: b = K_L; break;
            case 293: b = K_R; break;
            case 294: b = K_HOME; break;
            case 296: b = K_H1; break;
            case 297: b = K_H2; break;
            }
            if (value) dev_keys |= b;
            else dev_keys &= ~b;
        } else if (type == 3) {
            if (code == 0) stick_x = value;
            else if (code == 1) stick_y = value;
        }
    }
    stick_dirs = stick_axis(stick_x, stick_dirs, K_LEFT, K_RIGHT) | stick_axis(stick_y, stick_dirs, K_UP, K_DOWN);
    keys = (dev_keys & ~K_DIRS) | stick_dirs | usbin_poll(frame);   /* + USB keyboards and pads */
    pressed = keys & ~before;
    repeat = 0;
    for (int i = 0; i < 4; i++) {            /* directions repeat while held (frames of 1/30 s) */
        uint32_t bit = K_UP << i;
        if (!(keys & bit)) { rep_count[i] = 0; continue; }
        int c = ++rep_count[i];
        if (c == 1 || (c > 8 && (c - 8) % 2 == 0)) repeat |= bit;
    }
}

/* ------------------------------------------------------------------ the touchscreen
 * Resistive, like the DS's. The firmware reads it through tslib: raw events on
 * event0, then /etc/pointercal's linear map (tslib's "linear" module):
 *   x = (c + a*X + b*Y) / s,  y = (f + d*X + e*Y) / s   (file: a b c d e f s)
 * A press: ABS_PRESSURE above 0 or BTN_TOUCH 1; samples end with EV_SYN. The
 * first events and every tap go to the log: nothing here had been tried on the
 * device before. */
static long cal[7] = {21894, 60, -616380, 12, 17036, -1178156, 65536};   /* the firmware's file */
static int t_down, t_x, t_y, t_rawx, t_rawy, t_press, t_btn = -1, t_samples, t_logged;
static int t_was_down, t_start_x, t_start_y, t_moved, t_last_y;
static int tap, tap_x, tap_y;           /* a tap this frame: down and up without moving */
static int drag_dy;                     /* pixels dragged this frame (down positive) */
static int touch_began, touch_ended;

static void touch_open(void)
{
    const char *path = env_or("MIDI_TS", "/dev/input/event0");
    ts_src.fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (ts_src.fd < 0) logf_("no touchscreen %s: %s\n", path, strerror(errno));
    FILE *f = fopen(env_or("MIDI_CAL", "/etc/pointercal"), "r");
    long c[7];
    if (f && fscanf(f, "%ld %ld %ld %ld %ld %ld %ld", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5], &c[6]) == 7 && c[6]) {
        memcpy(cal, c, sizeof cal);
        logf_("touch: calibration from pointercal: %ld %ld %ld %ld %ld %ld %ld\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6]);
    } else
        logf_("touch: no pointercal, the firmware's calibration\n");
    if (f) fclose(f);
}

static void touch_sample(void)
{
    int down = t_press > 0 || t_btn == 1;
    if (t_press == 0 && t_btn != 1) down = 0;
    if (!down) { t_down = 0; return; }
    long x = (cal[2] + cal[0] * (long)t_rawx + cal[1] * (long)t_rawy) / cal[6];
    long y = (cal[5] + cal[3] * (long)t_rawx + cal[4] * (long)t_rawy) / cal[6];
    x = x < 0 ? 0 : x >= SCR_W ? SCR_W - 1 : x;
    y = y < 0 ? 0 : y >= SCR_H ? SCR_H - 1 : y;
    if (!t_down) t_samples = 0;
    t_down = 1;
    if (t_samples == 0) t_x = (int)x, t_y = (int)y;          /* smoothed: resistive jitters */
    else t_x = (t_x + (int)x) / 2, t_y = (t_y + (int)y) / 2;
    t_samples++;
}

static void touch_poll(void)
{
    uint16_t type, code;
    int32_t value;
    while (ev_next(&ts_src, &type, &code, &value)) {
        if (t_logged < 40) {
            t_logged++;
            logf_("touch event: type %u code %u value %d\n", type, code, value);
        }
        if (type == 3) {
            if (code == 0) t_rawx = value;
            else if (code == 1) t_rawy = value;
            else if (code == 24) t_press = value;
        } else if (type == 1 && code == 330) {
            t_btn = value;
            if (!value) t_press = 0;
        } else if (type == 0) {
            touch_sample();
        }
    }
    tap = 0, drag_dy = 0;
    touch_began = t_down && !t_was_down;
    touch_ended = !t_down && t_was_down;
    if (touch_began) t_start_x = t_x, t_start_y = t_y, t_moved = 0, t_last_y = t_y;
    if (t_down) {
        int dx = t_x - t_start_x, dy = t_y - t_start_y;
        if (dx * dx + dy * dy > 12 * 12) t_moved = 1;
        if (t_moved) drag_dy = t_y - t_last_y;
        t_last_y = t_y;
    }
    if (touch_ended) {
        if (!t_moved) tap = 1, tap_x = t_x, tap_y = t_y;
        logf_("touch: %s at %d,%d (raw %d,%d)\n", t_moved ? "drag ended" : "tap", t_x, t_y, t_rawx, t_rawy);
    }
    t_was_down = t_down;
}

/* touch targets: drawn each frame, hit by the next frame's taps */
typedef struct { int x, y, w, h, id; } Target;
static Target tg[40], tg_last[40];
static int ntg, ntg_last;
static void target(int x, int y, int w, int h, int id)
{
    if (ntg < 40) tg[ntg++] = (Target){x, y, w, h, id};
}
static int tapped(void)                 /* the id of the target tapped, or 0 */
{
    if (!tap) return 0;
    for (int i = 0; i < ntg_last; i++) {
        Target *t = &tg_last[i];
        if (tap_x >= t->x - 2 && tap_x < t->x + t->w + 2 && tap_y >= t->y - 2 && tap_y < t->y + t->h + 2) return t->id;
    }
    return 0;
}
/* a touch button: a frame, its label centered, lit while pressed */
static void button(int x, int y, int w, int h, const char *label, int id, int on)
{
    int held = t_down && t_x >= x && t_x < x + w && t_y >= y && t_y < y + h;
    fill(x, y, w, h, held ? C_BAR : on ? C_SEL : 0x0a1206);
    frame_rect(x, y, w, h, on || held ? C_HEAD : C_BAR);
    text_center(x + w / 2, y + (h - 12) / 2, label, held ? C_TEXT : on ? C_TEXT : C_HEAD, 0);
    target(x, y, w, h, id);
}

/* ------------------------------------------------------------------ sound */
#define SNDCTL_DSP_RESET 0x5000
#define SNDCTL_DSP_SPEED 0xc0045002
#define SNDCTL_DSP_SETFMT 0xc0045005
#define SNDCTL_DSP_CHANNELS 0xc0045006
#define SNDCTL_DSP_SETFRAGMENT 0xc004500a
#define SNDCTL_DSP_GETOSPACE 0x8010500c
#define AFMT_S16_LE 0x10
static int dsp_fd = -1, dsp_is_file;
static long long dsp_written;
static const int16_t silence[8192];

static void dsp_write(const void *p, size_t n)
{
    while (n) {
        ssize_t w = write(dsp_fd, p, n);
        if (w < 0) {
            if (errno != EINTR) { logf_("sound write: %s\n", strerror(errno)); return; }
            continue;
        }
        dsp_written += w, n -= (size_t)w, p = (const char *)p + w;
    }
}

static void dsp_open(void)
{
    const char *path = env_or("MIDI_DSP", "/dev/dsp");
    int file = getenv("MIDI_DSP") != NULL;
    dsp_fd = open(path, O_WRONLY | O_CLOEXEC | (file ? O_CREAT | O_TRUNC : 0), 0644);
    if (dsp_fd < 0) { logf_("no sound %s: %s\n", path, strerror(errno)); return; }
    int frag = (16 << 16) | 11;             /* 16 fragments of 2 KB: ~370 ms */
    ioctl(dsp_fd, SNDCTL_DSP_SETFRAGMENT, &frag);
    int fmt = AFMT_S16_LE, ch = 2, rate = RATE;
    if (ioctl(dsp_fd, SNDCTL_DSP_SETFMT, &fmt) < 0) {
        dsp_is_file = 1;
        logf_("sound goes to a file (test)\n");
        return;
    }
    ioctl(dsp_fd, SNDCTL_DSP_CHANNELS, &ch);
    ioctl(dsp_fd, SNDCTL_DSP_SPEED, &rate);
    int info[4] = {0};
    ioctl(dsp_fd, SNDCTL_DSP_GETOSPACE, info);
    logf_("sound: fmt %#x, %d ch, %d Hz; %d fragments of %d bytes\n", fmt, ch, rate, info[1], info[2]);
    if (fmt != AFMT_S16_LE || ch != 2 || rate != RATE) {
        logf_("sound device refused 16-bit stereo %d Hz: silent\n", RATE);
        close(dsp_fd);
        dsp_fd = -1;
    }
}

/* Closing the device mid-buffer plays noise (the emulators, 2026-12-12): a full
   buffer of silence ending on a 32 KB boundary, then RESET, then close. */
static void dsp_close(void)
{
    if (dsp_fd < 0) return;
    if (!dsp_is_file) {
        long long end = (dsp_written + 65536 + 32767) / 32768 * 32768;
        while (dsp_written < end) {
            size_t k = (size_t)(end - dsp_written);
            dsp_write(silence, k < sizeof silence ? k : sizeof silence);
        }
        ioctl(dsp_fd, SNDCTL_DSP_RESET, 0);
    }
    close(dsp_fd);
    dsp_fd = -1;
}

/* ------------------------------------------------------------------ the player and its thread */
static tsf *font;
static Player *pl;
static pthread_mutex_t pl_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t audio_thread;
static volatile int audio_run;
static int volume = 160;                /* 0-256 */
static int voice_limit = MAX_VOICES;
static double load_now;                 /* rendering time / playing time, the last half second */
static double load_peak;                /* the highest this song */
static double song_busy, song_played;   /* this song's rendering time and playing time */

#define LOCK() pthread_mutex_lock(&pl_lock)
#define UNLOCK() pthread_mutex_unlock(&pl_lock)

/* the load decides the voices: behind (over 85%), fewer; well ahead, more again */
static void load_account(double busy, double played)
{
    static double b, p;
    b += busy, p += played;
    song_busy += busy, song_played += played;
    if (p < 0.5) return;
    load_now = b / p;
    if (load_now > load_peak) load_peak = load_now;
    int old = voice_limit;
    if (load_now > 0.85 && voice_limit > 12) voice_limit = voice_limit - 6 < 12 ? 12 : voice_limit - 6;
    else if (load_now < 0.55 && voice_limit < MAX_VOICES) voice_limit += 2;
    if (voice_limit > MAX_VOICES) voice_limit = MAX_VOICES;
    if (voice_limit != old) {
        player_set_limit(pl, voice_limit);
        logf_("synth: load %.0f%%, voices now at most %d\n", load_now * 100, voice_limit);
    }
    b = p = 0;
}

static int dsp_paced;                   /* tests: a file, written at the device's pace */
static double load_scale = 1;           /* tests: MIDI_LOAD_SCALE */
static void *audio_main(void *arg)
{
    (void)arg;
    static int16_t buf[512 * 2];
    double t_next = now_s();
    while (audio_run) {
        if (dsp_paced) {                    /* a file takes sound at once: wait as a device would */
            t_next += 512.0 / RATE;
            double t = now_s();
            if (t_next > t + 0.2) {
                struct timespec ts = {0, (long)((t_next - t - 0.2) * 1e9)};
                nanosleep(&ts, NULL);
            }
        }
        LOCK();
        double t0 = now_s();
        player_render(pl, buf, 512, volume);
        double busy = (now_s() - t0) * load_scale;
        load_account(busy, 512.0 / RATE);
        UNLOCK();
        dsp_write(buf, sizeof buf);         /* blocks while the device's buffer is full */
    }
    return NULL;
}

static void audio_start(void)
{
    dsp_paced = dsp_is_file && getenv("MIDI_THREAD");
    if (dsp_fd < 0 || (dsp_is_file && !dsp_paced)) return;
    audio_run = 1;
    if (pthread_create(&audio_thread, NULL, audio_main, NULL) != 0) {
        audio_run = 0;
        logf_("no sound thread\n");
    }
}
static void audio_stop(void)
{
    if (!audio_run) return;
    audio_run = 0;
    pthread_join(audio_thread, NULL);
}

/* tests: a frame's sound, rendered in step */
static void audio_test_frame(void)
{
    static int acc;
    static int16_t buf[1024 * 2];
    if (dsp_fd < 0 || !dsp_is_file || dsp_paced) return;
    acc += RATE;
    int n = acc / 60;
    acc %= 60;
    player_render(pl, buf, n, volume);
    dsp_write(buf, (size_t)n * 4);
}

/* ------------------------------------------------------------------ settings */
typedef enum { THEN_NEXT, THEN_ALL, THEN_ONE, THEN_SHUFFLE, THEN_STOP } Then;
static const char *then_names[] = {"NEXT", "REPEAT ALL", "REPEAT ONE", "SHUFFLE", "STOP"};
static Then then_mode = THEN_NEXT;
static char font_path[512];             /* "": the built-in one */

static void settings_load(void)
{
    FILE *f = fopen(cfg_path, "r");
    if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = 0;
        if (!strcmp(line, "volume")) volume = atoi(eq) < 0 ? 0 : atoi(eq) > 256 ? 256 : atoi(eq);
        else if (!strcmp(line, "then")) { int t = atoi(eq); if (t >= 0 && t <= THEN_STOP) then_mode = (Then)t; }
        else if (!strcmp(line, "font")) snprintf(font_path, sizeof font_path, "%s", eq);
    }
    fclose(f);
}

static void settings_save(void)
{
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", cfg_path);
    FILE *f = fopen(tmp, "w");
    if (!f) { logf_("can't write %s: %s\n", tmp, strerror(errno)); return; }
    fprintf(f, "volume=%d\nthen=%d\nfont=%s\n", volume, (int)then_mode, font_path);
    if (fclose(f) == 0) rename(tmp, cfg_path);
}

/* ------------------------------------------------------------------ files */
typedef struct { char *name; int dir; } Entry;   /* dir: 0 a song, 1 a folder, 2 Favorites */
static int has_ext(const char *name, const char *exts)    /* exts: "mid|midi" */
{
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    size_t n = strlen(dot + 1);
    for (const char *e = exts; *e;) {
        size_t k = strcspn(e, "|");
        if (k == n && !strncasecmp(e, dot + 1, n)) return 1;
        e += k + (e[k] == '|');
    }
    return 0;
}
static int cmp_entry(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcasecmp(x->name, y->name);
}
static void free_entries(Entry *e, int n)
{
    for (int i = 0; i < n; i++) free(e[i].name);
    free(e);
}
/* the folder's subfolders and files with those extensions, folders first */
static Entry *scan(const char *dir, const char *exts, int folders, int *count)
{
    *count = 0;
    DIR *d = opendir(dir);
    if (!d) return NULL;
    Entry *e = NULL;
    int n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char path[800];
        snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        int isdir = S_ISDIR(st.st_mode);
        if (isdir ? !folders : !has_ext(de->d_name, exts)) continue;
        if (isdir && !strcmp(dir, midi_dir) && !strcasecmp(de->d_name, "soundfonts")) continue;
        if (n == cap) {
            Entry *ne = realloc(e, sizeof *e * (cap = cap ? cap * 2 : 64));
            if (!ne) break;
            e = ne;
        }
        e[n].name = strdup(de->d_name);
        e[n].dir = isdir;
        if (e[n].name) n++;
    }
    closedir(d);
    if (n) qsort(e, n, sizeof *e, cmp_entry);
    *count = n;
    return e;
}

static void base_name(const char *path, char *out, size_t n)  /* no folder, no extension */
{
    const char *s = strrchr(path, '/');
    snprintf(out, n, "%s", s ? s + 1 : path);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

static long long file_size(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_size : -1;
}

/* memory a new soundfont may use: free plus page cache, less a margin */
static long long mem_avail(void)
{
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[128];
    long kb;
    long long total = 0;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "MemFree: %ld", &kb) == 1 || sscanf(line, "Cached: %ld", &kb) == 1 ||
            sscanf(line, "Buffers: %ld", &kb) == 1)
            total += kb;
    fclose(f);
    return total * 1024;
}
#define MEM_MARGIN (6LL << 20)

/* ------------------------------------------------------------------ the app's state */
enum { S_LIST, S_PLAY, S_FONTS, S_ABOUT };
static int screen = S_LIST, quit;
static char cur_dir[700];               /* the list's folder (under midi_dir) */
static Entry *ents;
static int nents, sel, top;
static char **playlist;                 /* the folder the song came from */
static int nplay, play_idx = -1;
static char song_name[256], song_err[128];
static char status_msg[96];
static double status_until;
static char font_name[128];
static long long font_bytes;

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(status_msg, sizeof status_msg, fmt, ap);
    va_end(ap);
    status_until = (test_frames ? frame / 60.0 : now_s()) + 3;
    logf_("%s\n", status_msg);
}
static double clock_s(void) { return test_frames ? frame / 60.0 : now_s(); }

/* ------------------------------------------------------------------ favorites
 * favorites.cfg in the app folder: one song a line, its path under midi/. The
 * top of midi/ shows them as a folder, Favorites (in_favs), first in the list;
 * there cur_dir stays midi/ and each entry's name is the song's path under it. */
static char **favs;
static int nfavs, in_favs;

static void favs_load(void)
{
    FILE *f = fopen(fav_path, "r");
    if (!f) return;
    char line[700];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        char **nf = realloc(favs, sizeof *favs * (nfavs + 1));
        if (!nf || !(nf[nfavs] = strdup(line))) { favs = nf ? nf : favs; break; }
        favs = nf, nfavs++;
    }
    fclose(f);
}

static void favs_save(void)
{
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", fav_path);
    FILE *f = fopen(tmp, "w");
    if (!f) { logf_("can't write %s: %s\n", tmp, strerror(errno)); return; }
    for (int i = 0; i < nfavs; i++) fprintf(f, "%s\n", favs[i]);
    if (fclose(f) == 0) rename(tmp, fav_path);
}

static const char *fav_rel(const char *path)   /* the path under midi/, or NULL */
{
    size_t n = strlen(midi_dir);
    return !strncmp(path, midi_dir, n) && path[n] == '/' ? path + n + 1 : NULL;
}

static int fav_find(const char *path)
{
    const char *rel = fav_rel(path);
    for (int i = 0; rel && i < nfavs; i++) if (!strcmp(favs[i], rel)) return i;
    return -1;
}

static int cmp_song_name(const void *a, const void *b)   /* by the song's name, not its folder */
{
    const char *x = ((const Entry *)a)->name, *y = ((const Entry *)b)->name;
    const char *sx = strrchr(x, '/'), *sy = strrchr(y, '/');
    int c = strcasecmp(sx ? sx + 1 : x, sy ? sy + 1 : y);
    return c ? c : strcasecmp(x, y);
}

static Entry *fav_entries(int *count)   /* the favorites still on the card */
{
    Entry *e = malloc(sizeof *e * (nfavs ? nfavs : 1));
    int n = 0;
    for (int i = 0; e && i < nfavs; i++) {
        char path[1000];
        snprintf(path, sizeof path, "%s/%s", midi_dir, favs[i]);
        if (file_size(path) < 0) continue;
        if ((e[n].name = strdup(favs[i]))) e[n++].dir = 0;
    }
    if (n) qsort(e, n, sizeof *e, cmp_song_name);
    *count = n;
    return e;
}

static void list_load(void)
{
    free_entries(ents, nents);
    if (in_favs) ents = fav_entries(&nents);
    else {
        ents = scan(cur_dir, "mid|midi|kar|smf", 1, &nents);
        int shown = 0;
        if (!strcmp(cur_dir, midi_dir) && nfavs) {   /* any favorites still on the card? */
            Entry *fe = fav_entries(&shown);
            free_entries(fe, shown);
        }
        if (shown) {                                  /* Favorites, first in the list */
            Entry *ne = realloc(ents, sizeof *ents * (nents + 1));
            char *name = strdup("Favorites");
            if (ne) ents = ne;
            if (ne && name) {
                memmove(ents + 1, ents, sizeof *ents * nents);
                ents[0] = (Entry){name, 2};
                nents++;
            } else free(name);
        }
    }
    if (sel >= nents) sel = nents ? nents - 1 : 0;
    if (sel < 0) sel = 0;
    top = 0;
}

static void keep_visible(void);
/* a song in or out of the favorites; the top of midi/ gains or loses Favorites */
static void fav_toggle(const char *path)
{
    const char *rel = fav_rel(path);
    if (!rel) return;
    int i = fav_find(path);
    if (i >= 0) {
        free(favs[i]);
        memmove(favs + i, favs + i + 1, sizeof *favs * (size_t)(nfavs - i - 1));
        nfavs--;
    } else {
        char **nf = realloc(favs, sizeof *favs * (nfavs + 1));
        if (!nf || !(nf[nfavs] = strdup(rel))) { favs = nf ? nf : favs; return; }
        favs = nf, nfavs++;
    }
    favs_save();
    char name[256];
    base_name(path, name, sizeof name);
    say(i >= 0 ? "Not a favorite: %s" : "Favorite: %s", name);
    if (!in_favs && !strcmp(cur_dir, midi_dir)) {   /* keep the same entry chosen */
        char *was = nents ? strdup(ents[sel].name) : NULL;
        int was_dir = nents ? ents[sel].dir : 0;
        list_load();
        for (int k = 0; was && k < nents; k++)
            if (ents[k].dir == was_dir && !strcmp(ents[k].name, was)) sel = k;
        free(was);
        keep_visible();
    }
}

static int play_index(int i)
{
    if (i < 0 || i >= nplay) return 0;
    char err[128];
    LOCK();
    if (song_played > 1)
        logf_("synth: %.0f s played, the load averaged %.0f%% and peaked at %.0f%%, %d voices allowed\n",
              song_played, 100 * song_busy / song_played, 100 * load_peak, voice_limit);
    int ok = player_open(pl, playlist[i], err, sizeof err);
    load_peak = 0, song_busy = song_played = 0;
    UNLOCK();
    play_idx = i;
    base_name(playlist[i], song_name, sizeof song_name);
    if (!ok) {
        snprintf(song_err, sizeof song_err, "%s", err);
        logf_("can't play %s: %s\n", playlist[i], err);
        return 0;
    }
    song_err[0] = 0;
    logf_("playing %s (%u:%02u)\n", playlist[i], player_len_ms(pl) / 60000, player_len_ms(pl) / 1000 % 60);
    return 1;
}

/* play the list's file sel: the folder's files become the playlist */
static void play_from_list(int which)
{
    for (int i = 0; i < nplay; i++) free(playlist[i]);
    free(playlist);
    playlist = malloc(sizeof *playlist * (nents ? nents : 1));
    nplay = 0;
    int start = 0;
    for (int i = 0; i < nents && playlist; i++) {
        if (ents[i].dir) continue;
        char path[1000];
        snprintf(path, sizeof path, "%s/%s", cur_dir, ents[i].name);
        if (i == which) start = nplay;
        playlist[nplay++] = strdup(path);
    }
    if (nplay) play_index(start), screen = S_PLAY;
}

static void song_step(int dir, int by_user)  /* the next (1) or previous (-1) song */
{
    if (!nplay) return;
    int i = play_idx;
    if (then_mode == THEN_SHUFFLE && nplay > 1) {
        int j;
        do j = rand() % nplay; while (j == i);
        i = j;
    } else if (then_mode == THEN_ONE && !by_user) {
    } else {
        i += dir;
        if (i >= nplay) {
            if (then_mode != THEN_ALL && !by_user) {
                LOCK(); player_close(pl); UNLOCK();
                play_idx = -1;
                return;
            }
            i = 0;
        }
        if (i < 0) i = nplay - 1;
    }
    play_index(i);
}

/* ------------------------------------------------------------------ soundfonts */
static void loading_draw(const char *what, long done, long total)
{
    memcpy(cv, bg, sizeof cv);
    blit(art_keys120, ART_KEYS120_W, ART_KEYS120_H, (SCR_W - ART_KEYS120_W) / 2, 38);
    text_center(SCR_W / 2, 166, "Loading the soundfont", C_HEAD, 1);
    text_f(0, 20, 184, what, C_TEXT, 20, 300);
    frame_rect(20, 198, 280, 10, C_BAR);
    if (total > 0) fill(22, 200, (int)(276.0 * (done > total ? total : done) / total), 6, C_HEAD);
    present();
}
static char loading_what[128];
static double loading_last;
static void loading_progress(long done, long total)
{
    double t = now_s();
    if (t - loading_last < 0.05 && done < total) return;
    loading_last = t;
    loading_draw(loading_what, done, total);
}

static void builtin_path(char *out, size_t n) { snprintf(out, n, "%s/TimGM6mb.sf2", app_dir); }

/* load a soundfont in place of the one playing ("" the built-in one); on
   failure the one before comes back */
static int font_use(const char *path_in, char *err, size_t errn)
{
    char want[512], before[512], path[512];
    snprintf(path, sizeof path, "%s", path_in);   /* path_in may be font_path itself */
    if (*path) snprintf(want, sizeof want, "%s", path);
    else builtin_path(want, sizeof want);
    snprintf(before, sizeof before, "%s", font_path);
    long long size = file_size(want), avail = mem_avail();
    logf_("soundfont %s: %lld bytes; memory free and cache %lld, this font %lld\n", want, size, avail, font_bytes);
    if (size < 0) { snprintf(err, errn, "Can't open it"); return 0; }
    if (avail > 0 && size > avail + font_bytes - MEM_MARGIN) {
        snprintf(err, errn, "Too big: %lld MB, room for %lld MB", size >> 20, (avail + font_bytes - MEM_MARGIN) >> 20);
        return 0;
    }
    LOCK();
    player_set_font(pl, NULL);           /* silence while it loads */
    UNLOCK();
    if (font) synth_free(font), font = NULL, font_bytes = 0;
    base_name(want, loading_what, sizeof loading_what);
    loading_last = 0;
    double t0 = now_s();
    tsf *f = synth_load(want, test_frames ? NULL : loading_progress, err, errn);
    if (!f) {
        logf_("soundfont %s: %s\n", want, err);
        if (strcmp(path, before) || *path) {   /* the one before, or the built-in one */
            char e2[128];
            if (!font_use(strcmp(path, before) ? before : "", e2, sizeof e2) && *before) font_use("", e2, sizeof e2);
        }
        return 0;
    }
    font = f, font_bytes = size;
    snprintf(font_path, sizeof font_path, "%s", path);
    base_name(want, font_name, sizeof font_name);
    logf_("soundfont %s: %d presets, loaded in %.1f s\n", font_name, synth_preset_count(f), now_s() - t0);
    LOCK();
    player_set_font(pl, f);
    UNLOCK();
    return 1;
}

static Entry *fonts;
static int nfonts, font_sel;
static void fonts_load(void)
{
    free_entries(fonts, nfonts);
    fonts = scan(fonts_dir, "sf2|sf3", 0, &nfonts);
    font_sel = 0;
    for (int i = 0; i < nfonts; i++) {
        char p[900];
        snprintf(p, sizeof p, "%s/%s", fonts_dir, fonts[i].name);
        if (!strcmp(p, font_path)) font_sel = i + 1;
    }
}

/* ------------------------------------------------------------------ drawing the screens */
static void fmt_time(char *out, size_t n, unsigned ms) { snprintf(out, n, "%u:%02u", ms / 60000, ms / 1000 % 60); }

static void header(const char *title)
{
    memcpy(cv, bg, sizeof cv);
    small_right(SCR_W - 8, 10, title, C_HEAD);
}

static void footer(const char *keys_line)
{
    char line[300];
    if (status_msg[0] && clock_s() < status_until) {
        small(8, 217, status_msg, C_STAR);
    } else if (play_idx >= 0) {
        char a[16], b[16];
        unsigned pos, len;
        LOCK();
        pos = player_pos_ms(pl), len = player_len_ms(pl);
        UNLOCK();
        fmt_time(a, sizeof a, pos), fmt_time(b, sizeof b, len);
        snprintf(line, sizeof line, "> %s", song_name);
        text_f(0, 8, 217, line, C_TEXT, 8, 230);
        snprintf(line, sizeof line, "%s/%s", a, b);
        small_right(SCR_W - 8, 217, line, C_TEXT);
    } else {
        snprintf(line, sizeof line, "Soundfont: %s", font ? font_name : "none");
        small(8, 217, line, C_DIM);
    }
    small(8, 228, keys_line, C_DIM);
}

static void touch_dot(void)               /* where the screen feels the touch */
{
    if (!t_down) return;
    fill(t_x - 4, t_y, 9, 1, C_STAR);
    fill(t_x, t_y - 4, 1, 9, C_STAR);
}

enum { ID_ROW = 1000, ID_STAR = 2000, ID_PLAYING = 1, ID_FONTS, ID_ABOUT, ID_QUIT, ID_BACK, ID_UP,
       ID_PREV, ID_REW, ID_PAUSE, ID_FWD, ID_NEXT, ID_VOLDN, ID_VOLUP, ID_THEN, ID_LIST, ID_SEEK, ID_LOAD, ID_FAV };

#define LIST_Y 34
#define LIST_ROWS 9
#define ROW_H 16

static void draw_list(void)
{
    header("MIDI PLAYER");
    char line[300];
    const char *rel = cur_dir + strlen(midi_dir);
    if (in_favs) snprintf(line, sizeof line, "midi/Favorites");
    else snprintf(line, sizeof line, "midi%s/", rel);
    text_f(0, 154, 10, line, C_DIM, 154, 312 - 6 * 12);
    if (!nents && in_favs) {
        text(16, 60, "No favorites now.", C_TEXT);
        small(16, 84, "HELP II on a song makes it one.", C_DIM);
        small(16, 120, "B: back", C_DIM);
    } else if (!nents) {
        text(16, 60, "No MIDI files here.", C_TEXT);
        small(16, 84, "Put .mid files in the midi folder", C_DIM);
        small(16, 98, "at the SD card's root (folders too).", C_DIM);
        if (strcmp(cur_dir, midi_dir)) small(16, 120, "B: back up a folder", C_DIM);
    }
    for (int r = 0; r < LIST_ROWS && top + r < nents; r++) {
        int i = top + r, y = LIST_Y + r * ROW_H;
        if (i == sel) fill(6, y - 1, SCR_W - 20, ROW_H, C_SEL), fill(6, y - 1, 2, ROW_H, C_HEAD);
        char name[300];
        if (ents[i].dir) snprintf(name, sizeof name, "%s/", ents[i].name);
        else base_name(ents[i].name, name, sizeof name);
        int playing = 0, x = 12, x1 = SCR_W - 16;
        if (!ents[i].dir) {
            char p[1000];
            snprintf(p, sizeof p, "%s/%s", cur_dir, ents[i].name);
            playing = play_idx >= 0 && !strcmp(p, playlist[play_idx]);
            int fav = fav_find(p) >= 0;
            if (fav || in_favs) star(SCR_W - 24, y + 3, fav ? C_STAR : C_UNSTAR);   /* in Favorites: hollow once taken out */
            target(SCR_W - 32, y - 1, 18, ROW_H, ID_STAR + i);   /* tap the star place: in or out */
            x1 = SCR_W - 28;
        }
        if (ents[i].dir == 2) star(12, y + 3, C_STAR), x = 26;
        text_f(1, x, y, name, ents[i].dir ? C_HEAD : playing ? C_STAR : i == sel ? C_TEXT : 0xa9c98e, x, x1);
        target(6, y - 1, SCR_W - 20, ROW_H, ID_ROW + i);
    }
    if (nents > LIST_ROWS) {                /* where the list is */
        int h = 9 * ROW_H, bh = h * LIST_ROWS / nents, by = h * top / nents;
        fill(SCR_W - 10, LIST_Y - 1, 2, h, C_SEL);
        fill(SCR_W - 10, LIST_Y - 1 + by, 2, bh < 6 ? 6 : bh, C_HEAD);
    }
    int bw = 74, y = 184;
    button(8, y, bw, 26, play_idx >= 0 ? "PLAYING" : "UP", play_idx >= 0 ? ID_PLAYING : ID_UP, 0);
    button(8 + (bw + 4), y, bw, 26, "SOUNDFONT", ID_FONTS, 0);
    button(8 + 2 * (bw + 4), y, bw, 26, "ABOUT", ID_ABOUT, 0);
    button(8 + 3 * (bw + 4), y, bw, 26, "QUIT", ID_QUIT, 0);
    footer("A play  B up  Y playing  X fonts  I about  II fav");
}

static uint8_t meter[16];
static void draw_play(void)
{
    header("NOW PLAYING");
    unsigned pos, len, used;
    int voices, paused;
    uint8_t lev[16];
    char inst[16][24];
    LOCK();
    pos = player_pos_ms(pl), len = player_len_ms(pl), voices = player_voices(pl), paused = player_is_paused(pl);
    used = player_channels_used(pl);
    player_levels(pl, lev);
    for (int c = 0; c < 16; c++) snprintf(inst[c], sizeof inst[c], "%s", player_instrument(pl, c));
    UNLOCK();
    paused = paused && play_idx >= 0;
    int total = 0;
    for (int c = 0; c < 16; c++) {
        meter[c] = lev[c] > meter[c] ? lev[c] : meter[c] > 12 ? meter[c] - 12 : 0;
        total += meter[c];
    }
    /* S. Tarr keeps time */
    int bob = total > 900 ? 4 : total / 225;
    blit(art_star44, ART_STAR44_W, ART_STAR44_H, SCR_W - 8 - ART_STAR44_W, 36 - bob);

    char line[300], a[16], b[16];
    if (play_idx < 0) text(8, 36, "Nothing playing", C_DIM);
    else {
        /* a name too long for its line scrolls, as in the emulators' game list:
           wait 1 s, scroll, wait 1 s, back (30 frames a second: 2 px a frame) */
        static int tick, tick_song = -2;
        static char tick_name[sizeof song_name];
        int over = (int)strlen(song_name) * FONT16_W - (262 - 8), scroll = 0;
        if (play_idx != tick_song || strcmp(song_name, tick_name)) {
            tick = 0, tick_song = play_idx;
            snprintf(tick_name, sizeof tick_name, "%s", song_name);
        }
        if (over > 0) {
            int steps = (over + 1) / 2, t = tick++ % (steps + 60);
            scroll = t < 30 ? 0 : t < 30 + steps ? (t - 30) * 2 : over;
            if (scroll > over) scroll = over;
        }
        text_f(1, 8 - scroll, 36, song_name, C_TEXT, 8, 262);
    }
    if (song_err[0]) small(8, 54, song_err, C_WARN);
    else if (play_idx >= 0) {
        snprintf(line, sizeof line, "%d of %d   %s", play_idx + 1, nplay, font_name);
        text_f(0, 8, 54, line, C_DIM, 8, 262);
    }
    /* the bar: tap or drag to go there */
    int bx = 8, by = 70, bw = 254;
    frame_rect(bx, by, bw, 9, C_BAR);
    if (len) fill(bx + 2, by + 2, (int)((bw - 4) * (double)(pos > len ? len : pos) / len), 5, C_HEAD);
    target(bx, by - 8, bw, 25, ID_SEEK);
    fmt_time(a, sizeof a, pos), fmt_time(b, sizeof b, len);
    small(bx, 82, a, C_TEXT);
    small_right(bx + bw, 82, b, C_TEXT);
    if (play_idx >= 0) {                    /* the song's favorite mark: tap it, or HELP II */
        int fav = fav_find(playlist[play_idx]) >= 0;
        star(bx + bw / 2 - 30, 83, fav ? C_STAR : C_UNSTAR);
        small(bx + bw / 2 - 18, 82, "FAVORITE", fav ? C_STAR : C_DIM);
        target(bx + bw / 2 - 34, 80, 70, 14, ID_FAV);
    }

    /* the channels: their instruments and how loud */
    for (int c = 0; c < 16; c++) {
        int col = c / 8, row = c % 8, x = 8 + col * 156, y = 98 + row * 11;
        int on = used >> c & 1;
        snprintf(line, sizeof line, "%2d", c + 1);
        small(x, y, line, on ? C_HEAD : C_SEL);
        text_f(0, x + 16, y, on ? inst[c] : "-", on ? C_TEXT : C_SEL, x + 16, x + 100);
        if (on) fill(x + 102, y + 3, 48, 6, C_SEL);
        int w = meter[c] * 48 / 255;
        if (w) fill(x + 102, y + 3, w, 6, w > 40 ? C_STAR : C_HEAD);
    }

    int w = 36, x = 6, y = 186;
    const char *lbl[8] = {"|<", "<<", paused || play_idx < 0 ? ">" : "||", ">>", ">|", "VOL-", "VOL+", "LIST"};
    int ids[8] = {ID_PREV, ID_REW, ID_PAUSE, ID_FWD, ID_NEXT, ID_VOLDN, ID_VOLUP, ID_LIST};
    for (int i = 0; i < 8; i++) button(x + i * (w + 3), y, w, 24, lbl[i], ids[i], ids[i] == ID_PAUSE && paused);
    snprintf(line, sizeof line, "VOL %d%%", volume * 100 / 256);
    small(8, 217, line, C_TEXT);
    snprintf(line, sizeof line, "THEN %s", then_names[then_mode]);
    small(74, 217, line, C_TEXT);
    target(70, 214, 110, 14, ID_THEN);
    snprintf(line, sizeof line, "%d/%d v  CPU %d%%", voices, voice_limit, (int)(load_now * 100 + 0.5));
    small_right(SCR_W - 8, 217, line, load_now > 0.85 ? C_WARN : C_DIM);
    if (status_msg[0] && clock_s() < status_until) fill(0, 216, SCR_W, 12, 0x060a05), small(8, 217, status_msg, C_STAR);
    small(8, 228, "A pause L/R song <> seek ^v vol Y then II fav B list", C_DIM);
}

static void draw_fonts(void)
{
    header("SOUNDFONTS");
    long long avail = mem_avail();
    int n = nfonts + 1;
    for (int r = 0; r < LIST_ROWS && r < n; r++) {
        int i = r, y = LIST_Y + r * ROW_H;   /* (a long list: the first 9; folders are rare here) */
        if (font_sel > LIST_ROWS - 1) i = font_sel - (LIST_ROWS - 1) + r;
        if (i >= n) break;
        char name[200], path[900], info[40];
        long long size;
        int sf3 = 0;
        if (i == 0) {
            snprintf(name, sizeof name, "TimGM6mb (built in)");
            builtin_path(path, sizeof path);
        } else {
            base_name(fonts[i - 1].name, name, sizeof name);
            snprintf(path, sizeof path, "%s/%s", fonts_dir, fonts[i - 1].name);
            sf3 = has_ext(fonts[i - 1].name, "sf3");
        }
        size = file_size(path);
        int in_use = font && (i == 0 ? font_path[0] == 0 : !strcmp(path, font_path));
        int fits = avail <= 0 || size <= avail + font_bytes - MEM_MARGIN;
        snprintf(info, sizeof info, "%s%.1f MB", sf3 ? "SF3 " : "", size / 1048576.0);
        if (i == font_sel) fill(6, y - 1, SCR_W - 12, ROW_H, C_SEL), fill(6, y - 1, 2, ROW_H, C_HEAD);
        text_f(1, 12, y, name, in_use ? C_STAR : sf3 || !fits ? C_DIM : C_TEXT, 12, 222);
        small_right(SCR_W - 10, y + 2, info, sf3 || !fits ? C_WARN : C_DIM);
        target(6, y - 1, SCR_W - 12, ROW_H, ID_ROW + i);
    }
    char line[120];
    if (avail > 0) {
        snprintf(line, sizeof line, "Room for a soundfont of up to %lld MB.", (avail + font_bytes - MEM_MARGIN) >> 20);
        small(8, 170, line, C_DIM);
    }
    if (nfonts == 0) small(8, 156, "More: .sf2 files in midi/soundfonts/ on the SD.", C_DIM);
    button(8, 184, 148, 26, "LOAD", ID_LOAD, 0);
    button(164, 184, 148, 26, "BACK", ID_BACK, 0);
    footer("A load  B back  (SF3 is compressed: use an SF2)");
}

static const char *about_lines[] = {
    "BENCO MIDI",
    "Plays the MIDI files in the",
    "midi folder on the SD card",
    "through a soundfont.",
    "",
    "FAVORITES",
    "HELP II, or a tap at a",
    "song's right end, makes it",
    "a favorite (a star) or not.",
    "They're all in Favorites,",
    "first in the midi folder.",
    "",
    "THE SYNTH",
    "TinySoundFont and",
    "TinyMidiLoader",
    "(c) 2017-2023 Bernhard",
    "Schelling. MIT and zlib",
    "licenses. Based on SFZero",
    "(c) 2012 Steve Folta.",
    "Changed for the Caanoo:",
    "integer math, no FPU.",
    "",
    "THE SOUNDFONT",
    "TimGM6mb (c) Tim Brechbill.",
    "GNU General Public License,",
    "version 2.",
    "",
    "THE LETTERS",
    "Terminus (c) Dimitar Zhekov.",
    "SIL Open Font License 1.1.",
    "",
    "THE C LIBRARY",
    "musl (c) Rich Felker et al.",
    "MIT license.",
    "",
    "The full texts: licenses/",
    "in the app's folder.",
    "",
    "WE MAKE WHAT WE NEED.",
};
#define ABOUT_N (int)(sizeof about_lines / sizeof about_lines[0])
#define ABOUT_ROWS 12
static int about_top;

static void draw_about(void)
{
    header("ABOUT");
    blit(art_keys100, ART_KEYS100_W, ART_KEYS100_H, 4, 70);
    for (int r = 0; r < ABOUT_ROWS && about_top + r < ABOUT_N; r++) {
        const char *s = about_lines[about_top + r];
        int head = s[0] != 0;                 /* a heading: no small letters */
        for (const char *c = s; *c; c++) if (*c >= 'a' && *c <= 'z') head = 0;
        small(140, 36 + r * 12, s, head ? C_HEAD : C_TEXT);
    }
    if (ABOUT_N > ABOUT_ROWS) {
        int h = ABOUT_ROWS * 12, bh = h * ABOUT_ROWS / ABOUT_N, by = h * about_top / ABOUT_N;
        fill(SCR_W - 8, 36, 2, h, C_SEL);
        fill(SCR_W - 8, 36 + by, 2, bh, C_HEAD);
    }
    target(136, 34, 184, ABOUT_ROWS * 12, ID_ROW);
    button(164, 184, 148, 26, "BACK", ID_BACK, 0);
    footer("^v scroll  B back");
}

/* ------------------------------------------------------------------ handling input */
static void seek_by(int ms)
{
    LOCK();
    int p = (int)player_pos_ms(pl) + ms;
    unsigned len = player_len_ms(pl);
    if (p < 0) p = 0;
    if (len && (unsigned)p >= len) p = (int)len - 1;
    if (play_idx >= 0) player_seek(pl, (unsigned)p);
    UNLOCK();
}

static void toggle_pause(void)
{
    if (play_idx < 0) {
        if (nplay) play_index(0);
        return;
    }
    LOCK();
    player_pause(pl, !player_is_paused(pl));
    UNLOCK();
}

static void vol_by(int d)
{
    volume += d;
    if (volume < 0) volume = 0;
    if (volume > 256) volume = 256;
}

static void open_entry(int i)
{
    if (i < 0 || i >= nents) return;
    if (ents[i].dir == 2) {
        in_favs = 1, sel = 0;
        list_load();
    } else if (ents[i].dir) {
        size_t n = strlen(cur_dir);
        snprintf(cur_dir + n, sizeof cur_dir - n, "/%s", ents[i].name);
        sel = 0;
        list_load();
    } else
        play_from_list(i);
}

static void folder_up(void)
{
    if (in_favs) {                          /* back to the top: Favorites is first, if it's still there */
        in_favs = 0, sel = 0;
        list_load();
        return;
    }
    if (!strcmp(cur_dir, midi_dir)) return;
    char *s = strrchr(cur_dir, '/'), name[256];
    snprintf(name, sizeof name, "%s", s + 1);
    *s = 0;
    list_load();
    for (int i = 0; i < nents; i++)
        if (ents[i].dir && !strcmp(ents[i].name, name)) sel = i;
}

static void keep_visible(void)
{
    if (sel < top) top = sel;
    if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
    if (top > nents - LIST_ROWS) top = nents > LIST_ROWS ? nents - LIST_ROWS : 0;
    if (top < 0) top = 0;
}

static void load_selected_font(void)
{
    char path[900], err[128];
    if (font_sel == 0) path[0] = 0;
    else snprintf(path, sizeof path, "%s/%s", fonts_dir, fonts[font_sel - 1].name);
    if (font_sel > 0 && has_ext(fonts[font_sel - 1].name, "sf3")) { say("SF3 is compressed: convert it to an SF2"); return; }
    if (font_use(path, err, sizeof err)) say("Soundfont: %s", font_name);
    else say("Can't load it: %s", err);
}

static double list_drag;
static void handle(void)
{
    int id = tapped();
    if (pressed & K_HOME) { quit = 1; return; }
    switch (screen) {
    case S_LIST:
        if (repeat & K_UP) sel--;
        if (repeat & K_DOWN) sel++;
        if (repeat & K_LEFT) sel -= LIST_ROWS;
        if (repeat & K_RIGHT) sel += LIST_ROWS;
        if (sel < 0) sel = 0;
        if (sel >= nents) sel = nents ? nents - 1 : 0;
        if (pressed & K_A) open_entry(sel);
        if (pressed & K_B) folder_up();
        if (pressed & K_Y && play_idx >= 0) screen = S_PLAY;
        if (pressed & K_X) fonts_load(), screen = S_FONTS;
        if (pressed & K_H1) about_top = 0, screen = S_ABOUT;
        if (id >= ID_STAR && id < ID_STAR + nents) sel = id - ID_STAR;   /* the star place: choose it and */
        if ((pressed & K_H2 || (id >= ID_STAR && id < ID_STAR + nents)) && nents && !ents[sel].dir) {
            char p[1000];
            snprintf(p, sizeof p, "%s/%s", cur_dir, ents[sel].name);
            fav_toggle(p);
        }
        if (t_down && t_moved && t_start_y >= LIST_Y && t_start_y < LIST_Y + LIST_ROWS * ROW_H) {
            list_drag -= drag_dy;                 /* drag the list */
            while (list_drag >= ROW_H) top++, list_drag -= ROW_H;
            while (list_drag <= -ROW_H) top--, list_drag += ROW_H;
            if (top > nents - LIST_ROWS) top = nents > LIST_ROWS ? nents - LIST_ROWS : 0;
            if (top < 0) top = 0;
            if (sel < top) sel = top;
            if (sel >= top + LIST_ROWS) sel = top + LIST_ROWS - 1;
        } else list_drag = 0;
        if (id >= ID_ROW && id < ID_STAR) {   /* a tap selects; on the selected one, opens */
            if (id - ID_ROW == sel) open_entry(sel);
            else sel = id - ID_ROW;
        }
        if (id == ID_PLAYING) screen = S_PLAY;
        if (id == ID_UP) folder_up();
        if (id == ID_FONTS) fonts_load(), screen = S_FONTS;
        if (id == ID_ABOUT) about_top = 0, screen = S_ABOUT;
        if (id == ID_QUIT) quit = 1;
        if (screen == S_LIST) keep_visible();
        break;
    case S_PLAY:
        if (pressed & K_A || id == ID_PAUSE) toggle_pause();
        if (pressed & K_L || id == ID_PREV) {
            unsigned pos;
            LOCK(); pos = player_pos_ms(pl); UNLOCK();
            if (pos > 3000 && play_idx >= 0) seek_by(-(int)pos);
            else song_step(-1, 1);
        }
        if (pressed & K_R || id == ID_NEXT) song_step(1, 1);
        if (repeat & K_LEFT || id == ID_REW) seek_by(-10000);
        if (repeat & K_RIGHT || id == ID_FWD) seek_by(10000);
        if (repeat & K_UP || id == ID_VOLUP) vol_by(16);
        if (repeat & K_DOWN || id == ID_VOLDN) vol_by(-16);
        if ((pressed & K_H2 || id == ID_FAV) && play_idx >= 0) fav_toggle(playlist[play_idx]);
        if (pressed & K_Y || id == ID_THEN) then_mode = (Then)((then_mode + 1) % (THEN_STOP + 1));
        if (pressed & K_B || id == ID_LIST) screen = S_LIST;
        if (pressed & K_X) fonts_load(), screen = S_FONTS;
        if (pressed & K_H1) about_top = 0, screen = S_ABOUT;
        if (id == ID_SEEK && play_idx >= 0) {
            unsigned len;
            LOCK(); len = player_len_ms(pl); UNLOCK();
            int x = tap_x < 10 ? 10 : tap_x > 260 ? 260 : tap_x;
            LOCK(); player_seek(pl, (unsigned)((double)len * (x - 10) / 250)); UNLOCK();
        }
        break;
    case S_FONTS:
        if (repeat & K_UP && font_sel > 0) font_sel--;
        if (repeat & K_DOWN && font_sel < nfonts) font_sel++;
        if (id >= ID_ROW) {
            if (id - ID_ROW == font_sel) load_selected_font();
            else font_sel = id - ID_ROW;
        }
        if (pressed & K_A || id == ID_LOAD) load_selected_font();
        if (pressed & K_B || id == ID_BACK) screen = play_idx >= 0 ? S_PLAY : S_LIST;
        break;
    case S_ABOUT:
        if (repeat & K_UP && about_top > 0) about_top--;
        if (repeat & K_DOWN && about_top < ABOUT_N - ABOUT_ROWS) about_top++;
        if (t_down && t_moved) {
            static int acc;
            acc -= drag_dy;
            while (acc >= 12) { if (about_top < ABOUT_N - ABOUT_ROWS) about_top++; acc -= 12; }
            while (acc <= -12) { if (about_top > 0) about_top--; acc += 12; }
        }
        if (pressed & (K_B | K_H1) || id == ID_BACK) screen = play_idx >= 0 ? S_PLAY : S_LIST;
        break;
    }
}

/* ------------------------------------------------------------------ main */
static void crash(int sig)
{
    char m[48];
    int n = snprintf(m, sizeof m, "crash: signal %d\n", sig);
    if (write(2, m, (size_t)n) < 0) {}
    _exit(128 + sig);
}

int main(int argc, char **argv)
{
    (void)argc;
    t_start = now_s();
    signal(SIGSEGV, crash), signal(SIGBUS, crash), signal(SIGILL, crash), signal(SIGFPE, crash);
    signal(SIGPIPE, SIG_IGN);
    test_frames = atoi(env_or("MIDI_FRAMES", "0"));
    const char *app = getenv("MIDI_APP");
    if (app) snprintf(app_dir, sizeof app_dir, "%s", app);
    else if (!getcwd(app_dir, sizeof app_dir)) strcpy(app_dir, ".");
    snprintf(root_dir, sizeof root_dir, "%s", env_or("MIDI_ROOT", "/mnt/sd"));
    snprintf(midi_dir, sizeof midi_dir, "%s/midi", root_dir);
    snprintf(fonts_dir, sizeof fonts_dir, "%s/soundfonts", midi_dir);
    snprintf(cfg_path, sizeof cfg_path, "%s/settings.cfg", app_dir);
    snprintf(fav_path, sizeof fav_path, "%s/favorites.cfg", app_dir);
    snprintf(cur_dir, sizeof cur_dir, "%s", midi_dir);
    srand((unsigned)time(NULL));
    logf_("BENCO MIDI (%s): app %s, files %s\n", argv[0], app_dir, midi_dir);
    if (mkdir(midi_dir, 0755) == 0) logf_("made %s\n", midi_dir);
    if (mkdir(fonts_dir, 0755) == 0) logf_("made %s\n", fonts_dir);

    if (fb_open() < 0) return 1;
    btn_src.fd = open(env_or("MIDI_EV", "/dev/input/event1"), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    usbin_init(test_frames, 1);
    usbin_enter_back(UB_A, UB_B);                      /* here A plays and opens, B goes back */
    if (btn_src.fd < 0) logf_("no buttons: %s\n", strerror(errno));
    touch_open();
    make_bg();
    settings_load();
    favs_load();
    dsp_open();
    pl = player_new(NULL, RATE, MAX_VOICES);
    if (!pl) return 1;
    audio_start();                       /* silence until there is a soundfont */

    char err[128];
    if (!font_use(font_path, err, sizeof err) && font_path[0]) font_use("", err, sizeof err);
    if (!font) say("No soundfont: %s", err);
    list_load();
    const char *autoplay = getenv("MIDI_PLAY");
    if (autoplay && (playlist = malloc(sizeof *playlist)) && (playlist[0] = strdup(autoplay))) {
        nplay = 1;
        play_index(0);
        screen = S_PLAY;
    }
    double quit_at = atof(env_or("MIDI_SECONDS", "0"));
    load_scale = atof(env_or("MIDI_LOAD_SCALE", "1"));
    if (load_scale <= 0) load_scale = 1;

    double next = now_s();
    while (!quit) {
        if (quit_at > 0 && now_s() - t_start > quit_at) break;
        if (test_frames && frame > test_frames) break;
        buttons_poll();
        touch_poll();
        memcpy(tg_last, tg, sizeof tg);
        ntg_last = ntg, ntg = 0;
        handle();
        if (quit) break;
        /* the song ended: what comes next */
        int done;
        LOCK(); done = play_idx >= 0 && player_loaded(pl) && player_done(pl); UNLOCK();
        if (done) {
            logf_("song ended\n");
            if (then_mode == THEN_STOP) { LOCK(); player_close(pl); UNLOCK(); play_idx = -1; }
            else song_step(1, 0);
        }
        switch (screen) {
        case S_LIST: draw_list(); break;
        case S_PLAY: draw_play(); break;
        case S_FONTS: draw_fonts(); break;
        case S_ABOUT: draw_about(); break;
        }
        touch_dot();
        present();
        if (test_frames && !dsp_paced) {
            audio_test_frame();
            fb_dump();
            frame++;
            continue;
        }
        frame++;
        next += 1.0 / 30;                     /* 30 frames a second */
        double t = now_s();
        if (next < t - 0.1) next = t;
        if (next > t) {
            struct timespec ts = {0, (long)((next - t) * 1e9)};
            nanosleep(&ts, NULL);
        }
    }
    if (song_played > 1)
        logf_("synth: %.0f s played, the load averaged %.0f%% and peaked at %.0f%%, %d voices allowed\n",
              song_played, 100 * song_busy / song_played, 100 * load_peak, voice_limit);
    logf_("quitting\n");
    settings_save();
    LOCK(); player_close(pl); UNLOCK();
    audio_stop();
    dsp_close();
    memset(fb, 0, (size_t)SCR_H * fb_stride);
    return 0;
}
