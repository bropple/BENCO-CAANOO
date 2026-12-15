/* BENCterm: a terminal for the GPH Caanoo, with a touch keyboard (as on a
 * DS's PictoChat) under it. Runs the firmware's shell (BusyBox 1.12.4 ash) on
 * a pseudo-terminal (/dev/ptmx, devpts at /dev/pts: both in the firmware).
 * Built with musl (the emulators' toolchain), one static program.
 *
 * The screen: a VT102-ish terminal of 53x20 cells (6x12 Terminus) fills it;
 * the keyboard (114 px) slides up over the bottom, and the text slides up with
 * it, so the cursor's line stays just above the keys. The keyboard's corner
 * key tucks it away; a tab in the bottom right corner (or Y) brings it back.
 * Dragging the text scrolls back through what went off the top.
 *
 * Buttons: stick = arrow keys, A Enter, B Backspace, X Tab, Y keyboard on/off,
 * L/R a page back/forward through the scrollback, HELP I Ctrl-C, HELP II Esc,
 * HOME held for a second: quit (the shell is hung up).
 *
 * A USB keyboard in the USB-A port works too (US layout): its first key tucks
 * the touch keyboard away. Shift+PgUp/PgDn page through the scrollback.
 *
 * Testing (qemu): BENCTERM_FB=file BENCTERM_EV=events BENCTERM_TS=events
 * BENCTERM_CAL=pointercal BENCTERM_FRAMES=n BENCTERM_DUMP=dir
 * BENCTERM_SHOTS=f1,f2 (screens as frame_N.ppm and the text as text_N.txt),
 * BENCTERM_KBD=events (a USB keyboard's; tests never look at /dev/input),
 * BENCTERM_SHELL=program (default /bin/sh), BENCTERM_HOME=folder (default
 * /mnt/sd). Frames keep real time (the shell runs in real time): an event's
 * seconds field is the frame it happens on.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "../../matchfiled-src/src/font.h"
#include "../../common/usbin.h"

#define SCR_W 320
#define SCR_H 240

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
static int test_frames, frame = 1;

/* ------------------------------------------------------------------ screen */
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
static int fb_stride = SCR_W * 3;
static uint8_t *fb;
static uint8_t cv[SCR_H * SCR_W * 3];   /* drawn off-screen, copied whole: no flicker */

static int fb_open(void)
{
    const char *path = env_or("BENCTERM_FB", "/dev/fb0");
    int fd = open(path, O_RDWR | O_CLOEXEC | (getenv("BENCTERM_FB") ? O_CREAT : 0), 0644);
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
    close(fd);
    return 0;
}
static void present(void)
{
    for (int j = 0; j < SCR_H; j++) memcpy(fb + j * fb_stride, cv + j * SCR_W * 3, SCR_W * 3);
}

/* the house colors (the BENCO theme) */
#define C_TEXT 0xcdeab0
#define C_HEAD 0x78b946
#define C_BAR 0x3f5c28
#define C_DIM 0x55703f
#define C_SEL 0x1f3314
#define C_STAR 0xeecb2e
#define C_BG 0x0a1206
#define C_KBD 0x0f1a0b
#define C_KEY 0x1b2b13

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
/* one 6x12 glyph, clipped to rows [y0, y1) */
static void glyph(int x, int y, int ch, uint32_t rgb, int y0, int y1)
{
    if (ch < 32 || ch > 126) ch = '?';
    const unsigned char *g = font12_bits[ch - 32];
    for (int r = 0; r < FONT12_H; r++) {
        int yy = y + r;
        if (yy < y0 || yy >= y1 || yy < 0 || yy >= SCR_H) continue;
        uint8_t *p = cv + (yy * SCR_W + x) * 3;
        for (int b = 0; b < FONT12_W; b++, p += 3)
            if (g[r] >> b & 1 && x + b >= 0 && x + b < SCR_W) p[0] = rgb, p[1] = rgb >> 8, p[2] = rgb >> 16;
    }
}
static void label(int cx, int y, const char *s, uint32_t rgb)   /* centered on cx */
{
    int x = cx - (int)strlen(s) * FONT12_W / 2;
    for (; *s; s++, x += FONT12_W) glyph(x, y, (uint8_t)*s, rgb, 0, SCR_H);
}
static void triangle(int cx, int cy, int dir, uint32_t rgb)   /* 0 up, 1 down, 2 left, 3 right */
{
    for (int i = 0; i < 5; i++) {
        int len = 2 * i + 1;
        if (dir == 0) fill(cx - i, cy - 2 + i, len, 1, rgb);
        if (dir == 1) fill(cx - i, cy + 2 - i, len, 1, rgb);
        if (dir == 2) fill(cx - 2 + i, cy - i, 1, len, rgb);
        if (dir == 3) fill(cx + 2 - i, cy - i, 1, len, rgb);
    }
}

/* ------------------------------------------------------------------ buttons and stick */
enum { K_A = 1 << 0, K_B = 1 << 1, K_X = 1 << 2, K_Y = 1 << 3, K_L = 1 << 4, K_R = 1 << 5,
       K_H1 = 1 << 6, K_H2 = 1 << 7, K_HOME = 1 << 8,
       K_UP = 1 << 9, K_DOWN = 1 << 10, K_LEFT = 1 << 11, K_RIGHT = 1 << 12 };
#define K_DIRS (K_UP | K_DOWN | K_LEFT | K_RIGHT)
static uint32_t dev_keys;                          /* the Caanoo's own buttons, from event1 */
USBIN_CHECK_BITS();
static uint32_t keys, pressed, repeat, stick_dirs;
static int stick_x = 128, stick_y = 128, rep_count[4];

typedef struct { int fd, have, gone; uint8_t ev[16]; } EvSrc;   /* gone: the device was unplugged */
static EvSrc btn_src = {.fd = -1}, ts_src = {.fd = -1};

static int ev_next(EvSrc *s, uint16_t *type, uint16_t *code, int32_t *value)
{
    if (s->fd < 0) return 0;
    if (!s->have) {
        ssize_t n = read(s->fd, s->ev, 16);
        if (n < 0 && errno == ENODEV) s->gone = 1;
        if (n != 16) return 0;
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
        if (c == 1 || (c > 10 && (c - 10) % 3 == 0)) repeat |= bit;
    }
}

/* ------------------------------------------------------------------ the touchscreen
 * As BENCO MIDI: raw events on event0, /etc/pointercal's linear map. */
static long cal[7] = {21894, 60, -616380, 12, 17036, -1178156, 65536};   /* the firmware's file */
static int t_down, t_x, t_y, t_rawx, t_rawy, t_press, t_btn = -1, t_samples;
static int t_was_down, t_start_x, t_start_y, t_moved, t_last_y;
static int drag_dy, touch_began, touch_ended;

static void touch_open(void)
{
    const char *path = env_or("BENCTERM_TS", "/dev/input/event0");
    ts_src.fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (ts_src.fd < 0) logf_("no touchscreen %s: %s\n", path, strerror(errno));
    FILE *f = fopen(env_or("BENCTERM_CAL", "/etc/pointercal"), "r");
    long c[7];
    if (f && fscanf(f, "%ld %ld %ld %ld %ld %ld %ld", &c[0], &c[1], &c[2], &c[3], &c[4], &c[5], &c[6]) == 7 && c[6])
        memcpy(cal, c, sizeof cal);
    if (f) fclose(f);
}
static void touch_sample(void)
{
    int down = (t_press > 0 || t_btn == 1) && !(t_press == 0 && t_btn != 1);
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
    drag_dy = 0;
    touch_began = t_down && !t_was_down;
    touch_ended = !t_down && t_was_down;
    if (touch_began) t_start_x = t_x, t_start_y = t_y, t_moved = 0, t_last_y = t_y;
    if (t_down) {
        int dx = t_x - t_start_x, dy = t_y - t_start_y;
        if (dx * dx + dy * dy > 10 * 10) t_moved = 1;
        if (t_moved) drag_dy = t_y - t_last_y;
        t_last_y = t_y;
    }
    t_was_down = t_down;
}

/* ------------------------------------------------------------------ the shell, on a pseudo-terminal */
#define COLS 53
#define ROWS 20
static int pty = -1;
static pid_t child = -1;

static int shell_start(void)
{
    pty = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (pty < 0) { logf_("no /dev/ptmx: %s\n", strerror(errno)); return -1; }
    int unlock = 0, n = -1;
    if (ioctl(pty, TIOCSPTLCK, &unlock) != 0 || ioctl(pty, TIOCGPTN, &n) != 0) {
        logf_("pty setup: %s\n", strerror(errno));
        return -1;
    }
    char name[32];
    snprintf(name, sizeof name, "/dev/pts/%d", n);
    struct winsize ws = {ROWS, COLS, COLS * FONT12_W, ROWS * FONT12_H};
    ioctl(pty, TIOCSWINSZ, &ws);
    /* the app's own tools (extra/build_tools.sh), when they're there: its BusyBox
       is the shell (it runs its applets itself: no symlinks on FAT), bin/ comes
       first in PATH, and ncurses programs read terminfo/b/bencterm. The .gpe
       starts us in the app's folder. */
    static char app[512], bb[600], ti[600];
    if (!getcwd(app, sizeof app)) app[0] = 0;
    snprintf(bb, sizeof bb, "%s/bin/busybox", app);
    snprintf(ti, sizeof ti, "%s/terminfo/b/bencterm", app);
    int have_bb = app[0] && access(bb, X_OK) == 0, have_ti = app[0] && access(ti, R_OK) == 0;
    ti[strlen(ti) - strlen("/b/bencterm")] = 0;
    const char *sh = env_or("BENCTERM_SHELL", have_bb ? bb : "/bin/sh"), *home = env_or("BENCTERM_HOME", "/mnt/sd");
    logf_("shell %s on %s, in %s; terminfo %s\n", sh, name, home, have_ti ? ti : "none (vt102)");
    child = fork();
    if (child < 0) { logf_("fork: %s\n", strerror(errno)); return -1; }
    if (child == 0) {
        setsid();
        int s = open(name, O_RDWR);
        if (s < 0) _exit(126);
        ioctl(s, TIOCSCTTY, 0);
        struct termios t;
        if (tcgetattr(s, &t) == 0) {     /* the usual: Backspace sends DEL, Ctrl-C interrupts */
            t.c_cc[VERASE] = 0x7f;
            t.c_cc[VINTR] = 3;
            tcsetattr(s, TCSANOW, &t);
        }
        dup2(s, 0), dup2(s, 1), dup2(s, 2);
        if (s > 2) close(s);
        for (int i = 0; i < 64; i++) signal(i, SIG_DFL);
        if (chdir(home) != 0 && chdir("/") != 0) {}
        setenv("TERM", have_ti ? "bencterm" : "vt102", 1);
        if (have_ti) setenv("TERMINFO", ti, 1);
        setenv("HOME", home, 1);
        setenv("COLUMNS", "53", 1);
        setenv("LINES", "20", 1);
        setenv("PS1", "\\w \\$ ", 1);
        if (!getenv("PATH")) setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", 1);
        if (have_bb) {
            static char path[1200];
            snprintf(path, sizeof path, "%s/bin:%s", app, getenv("PATH"));
            setenv("PATH", path, 1);
        }
        /* BusyBox picks the applet by its name: argv[0] "sh" */
        execl(sh, sh == bb ? "sh" : sh, (char *)NULL);
        _exit(127);
    }
    fcntl(pty, F_SETFL, fcntl(pty, F_GETFL) | O_NONBLOCK);
    return 0;
}
static void pty_send(const char *s, size_t n)
{
    while (n > 0 && pty >= 0) {
        ssize_t w = write(pty, s, n);
        if (w > 0) s += w, n -= (size_t)w;
        else if (w < 0 && errno == EAGAIN) { struct timespec ts = {0, 2000000}; nanosleep(&ts, NULL); }
        else break;
    }
}
static void pty_send_s(const char *s) { pty_send(s, strlen(s)); }

/* ------------------------------------------------------------------ the terminal
 * A VT102 subset, enough for ash's line editing, BusyBox vi, less and top:
 * cursor moves, erasing, insert/delete lines and characters, scroll regions,
 * colors (SGR), autowrap with the VT100's pending wrap, cursor-key mode,
 * reports (cursor position, device attributes). UTF-8 shows as one '?'. */
typedef struct { uint8_t ch, fg, bg, at; } Cell;    /* fg/bg: 0-7 ANSI, 8 default; at: 1 bold, 2 reverse, 4 underline */
#define SB_LINES 500
static Cell scr[ROWS][COLS], sb[SB_LINES][COLS];
static int sb_head, sb_count;                        /* the scrollback: a ring, newest at sb_head - 1 */
static int cx, cy, wrapnext, top_m, bot_m = ROWS - 1, autowrap = 1, cursor_on = 1, app_keys;
static uint8_t cur_fg = 8, cur_bg = 8, cur_at;
static int sv_cx, sv_cy;
static uint8_t sv_fg = 8, sv_bg = 8, sv_at;
static int bell_until;                               /* frames: the bell flashes the screen */
static int term_dirty = 1;
static uint8_t tabs[COLS];

static Cell blank(void) { return (Cell){' ', 8, cur_bg, 0}; }
static void clear_cells(Cell *c, int n) { Cell b = blank(); for (int i = 0; i < n; i++) c[i] = b; }

static void scroll_up(int top, int bot, int n)
{
    for (; n > 0; n--) {
        if (top == 0 && bot == ROWS - 1) {           /* off the top: into the scrollback */
            memcpy(sb[sb_head], scr[0], sizeof scr[0]);
            sb_head = (sb_head + 1) % SB_LINES;
            if (sb_count < SB_LINES) sb_count++;
        }
        memmove(scr[top], scr[top + 1], sizeof scr[0] * (size_t)(bot - top));
        clear_cells(scr[bot], COLS);
    }
}
static void scroll_down(int top, int bot, int n)
{
    for (; n > 0; n--) {
        memmove(scr[top + 1], scr[top], sizeof scr[0] * (size_t)(bot - top));
        clear_cells(scr[top], COLS);
    }
}
static void newline(void)
{
    if (cy == bot_m) scroll_up(top_m, bot_m, 1);
    else if (cy < ROWS - 1) cy++;
}
static void put_char(int ch)
{
    if (wrapnext && autowrap) cx = 0, newline();
    wrapnext = 0;
    scr[cy][cx] = (Cell){(uint8_t)ch, cur_fg, cur_bg, cur_at};
    if (cx == COLS - 1) wrapnext = 1;
    else cx++;
}
static void term_reset(void)
{
    cur_fg = cur_bg = 8, cur_at = 0;
    for (int r = 0; r < ROWS; r++) clear_cells(scr[r], COLS);
    cx = cy = wrapnext = 0, top_m = 0, bot_m = ROWS - 1, autowrap = 1, cursor_on = 1, app_keys = 0;
    for (int i = 0; i < COLS; i++) tabs[i] = i % 8 == 0;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

enum { ST_GROUND, ST_ESC, ST_CSI, ST_OSC, ST_OSC_ESC, ST_CHARSET };
static int st, utf8_left, npar, priv;
static int par[16];

static void sgr(void)
{
    if (npar == 0) npar = 1, par[0] = 0;
    for (int i = 0; i < npar; i++) {
        int p = par[i];
        if (p == 0) cur_fg = cur_bg = 8, cur_at = 0;
        else if (p == 1) cur_at |= 1;
        else if (p == 4) cur_at |= 4;
        else if (p == 7) cur_at |= 2;
        else if (p == 22) cur_at &= ~1;
        else if (p == 24) cur_at &= ~4;
        else if (p == 27) cur_at &= ~2;
        else if (p >= 30 && p <= 37) cur_fg = (uint8_t)(p - 30);
        else if (p == 39) cur_fg = 8;
        else if (p >= 40 && p <= 47) cur_bg = (uint8_t)(p - 40);
        else if (p == 49) cur_bg = 8;
        else if (p >= 90 && p <= 97) cur_fg = (uint8_t)(p - 90), cur_at |= 1;
    }
}
static void csi(int c)
{
    int p0 = npar > 0 ? par[0] : 0, n = p0 ? p0 : 1;
    if (priv) {                                       /* ESC [ ? ... h/l */
        for (int i = 0; i < npar; i++) {
            int on = c == 'h';
            if (par[i] == 1) app_keys = on;
            else if (par[i] == 7) autowrap = on;
            else if (par[i] == 25) cursor_on = on;
        }
        return;
    }
    switch (c) {
    case 'A': cy = clampi(cy - n, cy >= top_m ? top_m : 0, ROWS - 1); wrapnext = 0; break;
    case 'B': case 'e': cy = clampi(cy + n, 0, cy <= bot_m ? bot_m : ROWS - 1); wrapnext = 0; break;
    case 'C': case 'a': cx = clampi(cx + n, 0, COLS - 1); wrapnext = 0; break;
    case 'D': cx = clampi(cx - n, 0, COLS - 1); wrapnext = 0; break;
    case 'E': cx = 0, cy = clampi(cy + n, 0, ROWS - 1); wrapnext = 0; break;
    case 'F': cx = 0, cy = clampi(cy - n, 0, ROWS - 1); wrapnext = 0; break;
    case 'G': case '`': cx = clampi(n - 1, 0, COLS - 1); wrapnext = 0; break;
    case 'd': cy = clampi(n - 1, 0, ROWS - 1); wrapnext = 0; break;
    case 'H': case 'f':
        cy = clampi((npar > 0 && par[0] ? par[0] : 1) - 1, 0, ROWS - 1);
        cx = clampi((npar > 1 && par[1] ? par[1] : 1) - 1, 0, COLS - 1);
        wrapnext = 0;
        break;
    case 'J':
        if (p0 == 0) { clear_cells(&scr[cy][cx], COLS - cx); for (int r = cy + 1; r < ROWS; r++) clear_cells(scr[r], COLS); }
        else if (p0 == 1) { for (int r = 0; r < cy; r++) clear_cells(scr[r], COLS); clear_cells(scr[cy], cx + 1); }
        else for (int r = 0; r < ROWS; r++) clear_cells(scr[r], COLS);
        break;
    case 'K':
        if (p0 == 0) clear_cells(&scr[cy][cx], COLS - cx);
        else if (p0 == 1) clear_cells(scr[cy], cx + 1);
        else clear_cells(scr[cy], COLS);
        break;
    case 'L': if (cy >= top_m && cy <= bot_m) scroll_down(cy, bot_m, clampi(n, 1, bot_m - cy + 1)); break;
    case 'M': if (cy >= top_m && cy <= bot_m) scroll_up(cy, bot_m, clampi(n, 1, bot_m - cy + 1)); break;
    case 'P': {
        n = clampi(n, 1, COLS - cx);
        memmove(&scr[cy][cx], &scr[cy][cx + n], sizeof(Cell) * (size_t)(COLS - cx - n));
        clear_cells(&scr[cy][COLS - n], n);
        break;
    }
    case '@': {
        n = clampi(n, 1, COLS - cx);
        memmove(&scr[cy][cx + n], &scr[cy][cx], sizeof(Cell) * (size_t)(COLS - cx - n));
        clear_cells(&scr[cy][cx], n);
        break;
    }
    case 'X': clear_cells(&scr[cy][cx], clampi(n, 1, COLS - cx)); break;
    case 'S': scroll_up(top_m, bot_m, n); break;
    case 'T': scroll_down(top_m, bot_m, n); break;
    case 'm': sgr(); break;
    case 'r': {
        int t = (npar > 0 && par[0] ? par[0] : 1) - 1, b = (npar > 1 && par[1] ? par[1] : ROWS) - 1;
        if (t < b && b < ROWS) top_m = t, bot_m = b, cx = cy = 0, wrapnext = 0;
        break;
    }
    case 's': sv_cx = cx, sv_cy = cy; break;
    case 'u': cx = sv_cx, cy = sv_cy, wrapnext = 0; break;
    case 'g': if (p0 == 3) memset(tabs, 0, sizeof tabs); else tabs[cx] = 0; break;
    case 'n':
        if (p0 == 6) { char r[32]; snprintf(r, sizeof r, "\033[%d;%dR", cy + 1, cx + 1); pty_send_s(r); }
        else if (p0 == 5) pty_send_s("\033[0n");
        break;
    case 'c': if (p0 == 0) pty_send_s("\033[?6c"); break;   /* a VT102 */
    }
}
static void term_byte(uint8_t b)
{
    if (st == ST_GROUND && b >= 0x80) {               /* UTF-8: a character shows as one '?' */
        if (utf8_left > 0 && (b & 0xC0) == 0x80) { utf8_left--; return; }
        utf8_left = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        put_char('?');
        return;
    }
    utf8_left = 0;
    if (b < 32 || b == 127) {                         /* control characters, in any state */
        switch (b) {
        case 7: if (st == ST_OSC) st = ST_GROUND; else bell_until = frame + 4; return;
        case 8: if (cx > 0) cx--; wrapnext = 0; return;
        case 9: {
            int x = cx + 1;
            while (x < COLS - 1 && !tabs[x]) x++;
            cx = clampi(x, 0, COLS - 1);
            return;
        }
        case 10: case 11: case 12: newline(); return;
        case 13: cx = 0, wrapnext = 0; return;
        case 24: case 26: st = ST_GROUND; return;
        case 27: st = st == ST_OSC ? ST_OSC_ESC : ST_ESC; return;
        default: return;
        }
    }
    switch (st) {
    case ST_GROUND: put_char(b); return;
    case ST_ESC:
        st = ST_GROUND;
        switch (b) {
        case '[': st = ST_CSI, npar = 0, priv = 0, par[0] = 0; return;
        case ']': st = ST_OSC; return;
        case '(': case ')': case '*': case '+': st = ST_CHARSET; return;
        case '7': sv_cx = cx, sv_cy = cy, sv_fg = cur_fg, sv_bg = cur_bg, sv_at = cur_at; return;
        case '8': cx = sv_cx, cy = sv_cy, cur_fg = sv_fg, cur_bg = sv_bg, cur_at = sv_at, wrapnext = 0; return;
        case 'D': newline(); return;
        case 'E': cx = 0; newline(); return;
        case 'M': if (cy == top_m) scroll_down(top_m, bot_m, 1); else if (cy > 0) cy--; return;
        case 'H': tabs[cx] = 1; return;
        case 'c': term_reset(); return;
        default: return;                              /* '=', '>' and the rest: nothing to do */
        }
    case ST_CSI:
        if (b >= '0' && b <= '9') {
            if (npar == 0) npar = 1;
            par[npar - 1] = par[npar - 1] * 10 + (b - '0');
            if (par[npar - 1] > 9999) par[npar - 1] = 9999;
        } else if (b == ';') {
            if (npar == 0) npar = 1;
            if (npar < 16) par[npar++] = 0;
        } else if (b == '?' || b == '>') priv = 1;
        else if (b >= 0x40 && b <= 0x7e) { st = ST_GROUND; csi(b); }
        return;
    case ST_OSC: return;                              /* titles: ignored, until BEL or ESC \ */
    case ST_OSC_ESC: st = b == '\\' ? ST_GROUND : ST_OSC; return;
    case ST_CHARSET: st = ST_GROUND; return;
    }
}

/* ------------------------------------------------------------------ the keyboard
 * Five rows, fifteen key widths each (in quarters: 60), PictoChat-like: what a
 * key types is on it (letters capital, symbols shifted, while Shift is on). */
enum { KS_CHAR, KS_BKSP, KS_TAB, KS_CTRL, KS_ENTER, KS_SHIFT, KS_ESC, KS_INTR, KS_SPACE,
       KS_LEFT, KS_UP, KS_DOWN, KS_RIGHT, KS_HIDE };
typedef struct { const char *ch; int q, kind; } Key;   /* ch: "aA" (normal, shifted); q: width in quarters */
static const Key kb_rows[5][16] = {
    {{"`~", 4, 0}, {"1!", 4, 0}, {"2@", 4, 0}, {"3#", 4, 0}, {"4$", 4, 0}, {"5%", 4, 0}, {"6^", 4, 0},
     {"7&", 4, 0}, {"8*", 4, 0}, {"9(", 4, 0}, {"0)", 4, 0}, {"-_", 4, 0}, {"=+", 4, 0}, {"Bksp", 8, KS_BKSP}},
    {{"Tab", 6, KS_TAB}, {"qQ", 4, 0}, {"wW", 4, 0}, {"eE", 4, 0}, {"rR", 4, 0}, {"tT", 4, 0}, {"yY", 4, 0},
     {"uU", 4, 0}, {"iI", 4, 0}, {"oO", 4, 0}, {"pP", 4, 0}, {"[{", 4, 0}, {"]}", 4, 0}, {"\\|", 6, 0}},
    {{"Ctrl", 7, KS_CTRL}, {"aA", 4, 0}, {"sS", 4, 0}, {"dD", 4, 0}, {"fF", 4, 0}, {"gG", 4, 0}, {"hH", 4, 0},
     {"jJ", 4, 0}, {"kK", 4, 0}, {"lL", 4, 0}, {";:", 4, 0}, {"'\"", 4, 0}, {"Enter", 9, KS_ENTER}},
    {{"Shift", 9, KS_SHIFT}, {"zZ", 4, 0}, {"xX", 4, 0}, {"cC", 4, 0}, {"vV", 4, 0}, {"bB", 4, 0}, {"nN", 4, 0},
     {"mM", 4, 0}, {",<", 4, 0}, {".>", 4, 0}, {"/?", 4, 0}, {"Shift", 11, KS_SHIFT}},
    {{"Esc", 6, KS_ESC}, {"^C", 6, KS_INTR}, {"", 24, KS_SPACE}, {"", 4, KS_LEFT}, {"", 4, KS_UP},
     {"", 4, KS_DOWN}, {"", 4, KS_RIGHT}, {"", 8, KS_HIDE}},
};
#define KB_H 114                 /* 4 + 5 rows of 22 */
#define KEY_H 21
static int kb_pos = KB_H;        /* how much of the keyboard shows: 0 (tucked away) to KB_H */
static int kb_want = 1;          /* shown or tucked away (it slides) */
static int shift, ctrl;          /* shift: 1 for one key, 2 locked (caps); ctrl: for one key */
static int held_r = -1, held_k = -1, held_frames;

static void key_box(int r, int k, int top, int *x, int *y, int *w)
{
    int q = 0;
    for (int i = 0; i < k; i++) q += kb_rows[r][i].q;
    *x = 2 + q * 316 / 60;
    *w = 2 + (q + kb_rows[r][k].q) * 316 / 60 - *x - 1;
    *y = top + 4 + r * 22;
}
static int key_at(int px, int py, int top, int *rr, int *kk)
{
    for (int r = 0; r < 5; r++)
        for (int k = 0; kb_rows[r][k].q; k++) {
            int x, y, w;
            key_box(r, k, top, &x, &y, &w);
            if (px >= x && px < x + w + 1 && py >= y - 1 && py < y + KEY_H + 1) { *rr = r, *kk = k; return 1; }
        }
    return 0;
}
static int view_back;            /* lines scrolled back into the scrollback (0: the live screen) */

static void type_key(const Key *k)
{
    static const char *const arrows[2][4] = {{"\033[D", "\033[A", "\033[B", "\033[C"},
                                             {"\033OD", "\033OA", "\033OB", "\033OC"}};
    switch (k->kind) {
    case KS_SHIFT: shift = shift == 0 ? 1 : shift == 1 ? 2 : 0; return;
    case KS_CTRL: ctrl = !ctrl; return;
    case KS_HIDE: kb_want = 0; return;
    case KS_BKSP: pty_send_s("\177"); break;
    case KS_TAB: pty_send_s("\t"); break;
    case KS_ENTER: pty_send_s("\r"); break;
    case KS_ESC: pty_send_s("\033"); break;
    case KS_INTR: pty_send_s("\003"); break;
    case KS_SPACE: pty_send(ctrl ? "\0" : " ", 1); break;
    case KS_LEFT: case KS_UP: case KS_DOWN: case KS_RIGHT:
        pty_send_s(arrows[app_keys][k->kind - KS_LEFT]);
        break;
    default: {
        char c = k->ch[shift ? 1 : 0];
        if (ctrl) {
            if (c >= 'a' && c <= 'z') c -= 'a' - 1;
            else if (c >= '@' && c <= '_') c -= '@';
            else if (c == '?') c = 0x7f;
        }
        pty_send(&c, 1);
        if (shift == 1) shift = 0;
    }
    }
    ctrl = 0;
    view_back = 0;
}

static void draw_keyboard(int top)
{
    fill(0, top, SCR_W, KB_H, C_KBD);
    fill(0, top, SCR_W, 1, C_BAR);
    for (int r = 0; r < 5; r++)
        for (int k = 0; kb_rows[r][k].q; k++) {
            const Key *key = &kb_rows[r][k];
            int x, y, w;
            key_box(r, k, top, &x, &y, &w);
            int held = r == held_r && k == held_k;
            int lit = (key->kind == KS_SHIFT && shift) || (key->kind == KS_CTRL && ctrl);
            fill(x, y, w, KEY_H, held ? C_HEAD : lit ? C_BAR : C_KEY);
            frame_rect(x, y, w, KEY_H, held || lit ? C_HEAD : C_BAR);
            uint32_t c = held ? C_BG : lit ? C_STAR : C_TEXT;
            int cx_ = x + w / 2, cy_ = y + KEY_H / 2;
            if (key->kind == KS_CHAR) {
                char s[2] = {key->ch[shift ? 1 : 0], 0};
                label(cx_, y + 5, s, c);
            } else if (key->kind >= KS_LEFT && key->kind <= KS_RIGHT) {
                static const int dir[4] = {2, 0, 1, 3};
                triangle(cx_, cy_, dir[key->kind - KS_LEFT], c);
            } else if (key->kind == KS_HIDE) {
                triangle(cx_, cy_, 1, held ? C_BG : C_HEAD);
            } else if (key->kind == KS_SPACE) {
                fill(cx_ - 20, y + KEY_H - 6, 40, 1, held ? C_BG : C_DIM);
            } else {
                label(cx_, y + 5, key->ch, key->kind == KS_SHIFT && shift == 2 ? C_STAR : c);
            }
        }
}

/* ------------------------------------------------------------------ a USB keyboard
 * The USB-A port is a USB host and the kernel has usbhid: a keyboard is one more
 * /dev/input/eventN (a Logitech receiver: one node with the keys, another for its
 * mouse; 2026-12-13). Once a second the nodes are tried; one with letter keys is
 * taken and grabbed (its keys then reach only BENCterm, not the kernel's console:
 * no Ctrl-Alt-Del there). The kernel repeats held keys (value 2). US layout. */
#define EVIOCGNAME(len) _IOC(_IOC_READ, 'E', 0x06, len)
#define EVIOCGBIT_KEY(len) _IOC(_IOC_READ, 'E', 0x21, len)
#define EVIOCGRAB _IOW('E', 0x90, int)
#define MAX_KBD 4
static EvSrc kbd[MAX_KBD];
static int kbd_node[MAX_KBD], n_kbd;     /* node: N of /dev/input/eventN (-1: BENCTERM_KBD) */
static int kmods, caps, kbd_fresh;       /* kmods: 1/2 Shift, 4/8 Ctrl, 16/32 Alt; fresh: none typed yet */
static const char *const kmap[59] = {
    [2] = "1!", "2@", "3#", "4$", "5%", "6^", "7&", "8*", "9(", "0)", "-_", "=+",
    [16] = "qQ", "wW", "eE", "rR", "tT", "yY", "uU", "iI", "oO", "pP", "[{", "]}",
    [30] = "aA", "sS", "dD", "fF", "gG", "hH", "jJ", "kK", "lL", ";:", "'\"", "`~",
    [43] = "\\|", "zZ", "xX", "cC", "vV", "bB", "nN", "mM", ",<", ".>", "/?",
    [55] = "**", [57] = "  ",
};

static void kbd_leds(void)               /* the Caps Lock light, where it has one */
{
    for (int i = 0; i < n_kbd; i++) {
        uint8_t e[32] = {0};
        e[8] = 0x11, e[10] = 1, e[12] = (uint8_t)caps;            /* EV_LED, LED_CAPSL */
        if (write(kbd[i].fd, e, 32) < 0) {}                       /* then EV_SYN (zeros) */
    }
}
static void kbd_add(int fd, int node, const char *what)
{
    memset(&kbd[n_kbd], 0, sizeof kbd[0]);
    kbd[n_kbd].fd = fd, kbd_node[n_kbd] = node, n_kbd++;
    kbd_fresh = 1;
    logf_("keyboard: %s\n", what);
    kbd_leds();
}
static void kbd_scan(void)
{
    static int tried_test;
    const char *test = getenv("BENCTERM_KBD");
    if (test_frames || test) {           /* tests: the given file only, never the PC's keyboards */
        int fd;
        if (test && !tried_test++ && (fd = open(test, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0) kbd_add(fd, -1, test);
        return;
    }
    for (int n = 2; n < 16 && n_kbd < MAX_KBD; n++) {   /* 0, 1: the touchscreen and buttons */
        int open_already = 0;
        for (int i = 0; i < n_kbd; i++) open_already |= kbd_node[i] == n;
        if (open_already) continue;
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", n);
        int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;            /* most: nothing plugged in there (ENODEV) */
        uint8_t bits[96] = {0};
#define HAS(k) (bits[(k) / 8] >> ((k) % 8) & 1)
        if (ioctl(fd, EVIOCGBIT_KEY(sizeof bits), bits) < 0 || !(HAS(30) && HAS(44) && HAS(28) && HAS(57))) {
            close(fd);                   /* no A, Z, Enter, Space: the buttons, a mouse, a pad */
            continue;
        }
        char name[80] = "?", what[160];
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        int one = 1, grabbed = ioctl(fd, EVIOCGRAB, &one) == 0;
        snprintf(what, sizeof what, "%s, \"%s\"%s", path, name, grabbed ? "" : " (not grabbed)");
        kbd_add(fd, n, what);
    }
}
static void kbd_type(int code)           /* a key pressed, or repeated */
{
    static const char *const arrows[2][4] = {{"\033[A", "\033[B", "\033[D", "\033[C"},
                                             {"\033OA", "\033OB", "\033OD", "\033OC"}};
    static const char *const fkeys[12] = {"\033OP", "\033OQ", "\033OR", "\033OS", "\033[15~", "\033[17~",
                                          "\033[18~", "\033[19~", "\033[20~", "\033[21~", "\033[23~", "\033[24~"};
    static const char keypad[] = "789-456+1230.";                 /* 71..83, Num Lock on */
    int sh = kmods & 3, ct = kmods & 12, alt = kmods & 48;
    const char *seq = NULL;
    char c = 0;
    switch (code) {
    case 1: seq = "\033"; break;
    case 14: seq = "\177"; break;
    case 15: seq = "\t"; break;
    case 28: case 96: seq = "\r"; break;
    case 103: seq = arrows[app_keys][0]; break;
    case 108: seq = arrows[app_keys][1]; break;
    case 105: seq = arrows[app_keys][2]; break;
    case 106: seq = arrows[app_keys][3]; break;
    case 102: seq = "\033[1~"; break;    /* Home, End, Insert, Delete: as the Linux console */
    case 107: seq = "\033[4~"; break;
    case 110: seq = "\033[2~"; break;
    case 111: seq = "\033[3~"; break;
    case 104: case 109:
        if (sh) { view_back += code == 104 ? 9 : -9; return; }    /* Shift+PgUp/PgDn: the scrollback */
        seq = code == 104 ? "\033[5~" : "\033[6~";
        break;
    case 87: case 88: seq = fkeys[code - 77]; break;
    case 98: c = '/'; break;
    default:
        if (code >= 59 && code <= 68) seq = fkeys[code - 59];
        else if (code >= 71 && code <= 83) c = keypad[code - 71];
        else if (code < 59 && kmap[code]) {
            c = kmap[code][sh ? 1 : 0];
            if (caps && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) c ^= 0x20;
        }
    }
    if (!seq && !c) return;              /* a key with nothing to send (Print Screen, media keys) */
    if (c && ct) {
        if (c >= 'a' && c <= 'z') c -= 'a' - 1;
        else if (c >= 'A' && c <= 'Z') c -= 'A' - 1;
        else if (c >= '@' && c <= '_') c -= '@';
        else if (c == ' ' || c == '2') c = 0;
        else if (c == '?' || c == '/') c = c == '?' ? 0x7f : 0x1f;
    }
    if (alt) pty_send_s("\033");         /* Alt: Meta sends Esc first */
    if (seq) pty_send_s(seq);
    else pty_send(&c, 1);
    view_back = 0;
    if (kbd_fresh) kbd_fresh = 0, kb_want = 0;                   /* the first key: the touch keys go */
}
static int kbd_poll(void)                /* 1 when something changed on the screen */
{
    static int scan_in;
    int changed = 0;
    if (--scan_in <= 0) kbd_scan(), scan_in = 30;
    for (int i = 0; i < n_kbd; i++) {
        uint16_t type, code;
        int32_t value;
        while (ev_next(&kbd[i], &type, &code, &value)) {
            if (type != 1) continue;
            int bit = code == 42 ? 1 : code == 54 ? 2 : code == 29 ? 4 : code == 97 ? 8 : code == 56 ? 16 : code == 100 ? 32 : 0;
            if (bit) { kmods = value ? kmods | bit : kmods & ~bit; continue; }
            if (code == 58) { if (value == 1) caps = !caps, kbd_leds(); continue; }
            if (value) kbd_type(code), changed = 1;
        }
        if (kbd[i].gone) {               /* unplugged */
            logf_("keyboard gone (event%d)\n", kbd_node[i]);
            close(kbd[i].fd);
            n_kbd--;
            memmove(&kbd[i], &kbd[i + 1], sizeof kbd[0] * (size_t)(n_kbd - i));
            memmove(&kbd_node[i], &kbd_node[i + 1], sizeof kbd_node[0] * (size_t)(n_kbd - i));
            i--, kmods = 0, changed = 1;
            if (!n_kbd) kb_want = 1;     /* the last one: the touch keys come back */
        }
    }
    return changed;
}

/* ------------------------------------------------------------------ drawing the terminal */
static const uint32_t ansi[2][8] = {
    {0x1a2414, 0xd84a3a, 0x78b946, 0xeecb2e, 0x5a8ad8, 0xc06ad0, 0x5ac8c0, 0xcdeab0},
    {0x55703f, 0xff7a64, 0xa8e070, 0xfff07a, 0x8ab4ff, 0xe8a0f0, 0x90f0e8, 0xffffff},
};
static const Cell *line_at(int r)                     /* r: screen rows 0..19, then the scrollback below 0 */
{
    if (r >= 0) return scr[r];
    if (-r > sb_count) return NULL;
    return sb[(sb_head + r + SB_LINES) % SB_LINES];
}
static int used_rows(void)                            /* rows down to the cursor or the last text */
{
    int last = cy;
    for (int r = ROWS - 1; r > last; r--) {
        for (int c = 0; c < COLS; c++)
            if (scr[r][c].ch != ' ' || scr[r][c].bg != 8) { last = r; break; }
    }
    return last + 1;
}
static int blink_on(void) { return test_frames ? 1 : (int)(now_s() * 2) % 2 == 0; }

static void draw_terminal(int area_h)
{
    fill(0, 0, SCR_W, area_h, C_BG);
    /* the text's lowest line in use sits just above the keyboard, when it would be
       under it; but the cursor's line always shows (vi uses every row: there the
       line being edited, not the status line, stays in sight) */
    int shift_px = used_rows() * FONT12_H - area_h;
    if (shift_px > cy * FONT12_H) shift_px = cy * FONT12_H;
    if (shift_px < (cy + 1) * FONT12_H - area_h) shift_px = (cy + 1) * FONT12_H - area_h;
    if (shift_px < 0) shift_px = 0;
    int y0 = -shift_px + view_back * FONT12_H;
    for (int r = -sb_count; r < ROWS; r++) {
        int y = y0 + r * FONT12_H;
        if (y + FONT12_H <= 0 || y >= area_h) continue;
        const Cell *l = line_at(r);
        if (!l) continue;
        for (int c = 0; c < COLS; c++) {
            Cell cell = l[c];
            int fg = cell.fg, bg = cell.bg, rev = cell.at & 2;
            uint32_t f = fg == 8 ? (cell.at & 1 ? 0xffffff : C_TEXT) : ansi[cell.at & 1][fg];
            uint32_t b = bg == 8 ? C_BG : ansi[0][bg];
            int cur = r == cy && c == cx && cursor_on && view_back == 0 && blink_on();
            if (rev ^ (cur ? 2 : 0)) { uint32_t t = f; f = b; b = t; }
            int x = 1 + c * FONT12_W, h = y + FONT12_H > area_h ? area_h - y : FONT12_H;
            if (b != C_BG) fill(x, y, FONT12_W, h, b);
            if (cell.ch != ' ') glyph(x, y, cell.ch, f, 0, area_h);
            if (cell.at & 4) fill(x, y + FONT12_H - 1, FONT12_W, y + FONT12_H <= area_h, f);
        }
    }
    if (view_back > 0) {                              /* where the view is in the scrollback */
        char s[32];
        snprintf(s, sizeof s, " %d lines back ", view_back);
        int w = (int)strlen(s) * FONT12_W;
        fill(SCR_W - w - 2, 1, w, FONT12_H, C_BAR);
        for (int i = 0; s[i]; i++) glyph(SCR_W - w - 2 + i * FONT12_W, 1, (uint8_t)s[i], C_STAR, 0, SCR_H);
    }
}

/* ------------------------------------------------------------------ tests: the text on the screen */
static void dump_shot(void)
{
    const char *dir = getenv("BENCTERM_DUMP"), *shots = getenv("BENCTERM_SHOTS");
    if (!dir || !shots) return;
    char key[16], list[512], path[512];
    snprintf(key, sizeof key, ",%d,", frame);
    snprintf(list, sizeof list, ",%s,", shots);
    if (!strstr(list, key)) return;
    snprintf(path, sizeof path, "%s/frame_%05d.ppm", dir, frame);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
        for (int y = 0; y < SCR_H; y++)
            for (int x = 0; x < SCR_W; x++) {
                const uint8_t *p = cv + (y * SCR_W + x) * 3;
                fputc(p[2], f), fputc(p[1], f), fputc(p[0], f);
            }
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/text_%05d.txt", dir, frame);
    if ((f = fopen(path, "w"))) {
        fprintf(f, "cursor %d,%d scrollback %d keyboard %d\n", cy, cx, sb_count, kb_pos);
        for (int r = 0; r < ROWS; r++) {
            char s[COLS + 1];
            for (int c = 0; c < COLS; c++) s[c] = (char)scr[r][c].ch;
            int n = COLS;
            while (n > 0 && s[n - 1] == ' ') n--;
            s[n] = 0;
            fprintf(f, "%s\n", s);
        }
        fclose(f);
    }
}

/* ------------------------------------------------------------------ main */
static void crash(int sig)
{
    char m[48];
    int n = snprintf(m, sizeof m, "crash: signal %d\n", sig);
    if (write(2, m, (size_t)n) < 0) {}
    if (child > 0) kill(-child, SIGHUP);
    _exit(128 + sig);
}

int main(void)
{
    t_start = now_s();
    signal(SIGSEGV, crash), signal(SIGBUS, crash), signal(SIGILL, crash), signal(SIGFPE, crash);
    signal(SIGPIPE, SIG_IGN);
    test_frames = atoi(env_or("BENCTERM_FRAMES", "0"));
    logf_("BENCterm starting\n");
    if (fb_open() < 0) return 1;
    btn_src.fd = open(env_or("BENCTERM_EV", "/dev/input/event1"), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    usbin_init(test_frames, 0);                       /* pads; keyboards: kbd_scan, for typing */
    if (btn_src.fd < 0) logf_("no buttons: %s\n", strerror(errno));
    touch_open();
    term_reset();
    if (shell_start() < 0) {
        const char *m = "BENCterm: no pseudo-terminal (see log.txt)";
        for (int i = 0; m[i]; i++) put_char(m[i]);
    }

    int quit = 0, home_held = 0, dirty = 1, last_blink = -1, drag_acc = 0;
    double next = now_s();
    while (!quit) {
        if (test_frames && frame > test_frames) break;
        buttons_poll();
        touch_poll();
        if (kbd_poll()) dirty = 1;

        /* the shell's output */
        uint8_t buf[4096];
        for (int i = 0; i < 16 && pty >= 0; i++) {
            ssize_t n = read(pty, buf, sizeof buf);
            if (n > 0) {
                for (ssize_t j = 0; j < n; j++) term_byte(buf[j]);
                term_dirty = 1, view_back = 0;
                continue;
            }
            if (n < 0 && errno == EAGAIN) break;
            logf_("the shell ended\n");       /* EIO: nothing has the terminal open now */
            close(pty), pty = -1, quit = 1;
        }
        if (child > 0) {
            int status;
            if (waitpid(child, &status, WNOHANG) == child) {
                logf_("the shell exited (%d)\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
                child = -1;
            }
        }

        /* the buttons */
        static const char *const arrows[2][4] = {{"\033[A", "\033[B", "\033[D", "\033[C"},
                                                 {"\033OA", "\033OB", "\033OD", "\033OC"}};
        for (int i = 0; i < 4; i++)
            if (repeat & (K_UP << i)) pty_send_s(arrows[app_keys][i]), view_back = 0;
        if (pressed & K_A) pty_send_s("\r"), view_back = 0;
        if (pressed & K_B) pty_send_s("\177"), view_back = 0;
        if (pressed & K_X) pty_send_s("\t"), view_back = 0;
        if (pressed & K_H1) pty_send_s("\003"), view_back = 0;
        if (pressed & K_H2) pty_send_s("\033"), view_back = 0;
        if (pressed & K_Y) kb_want = !kb_want;
        if (pressed & K_L) view_back += 9, dirty = 1;
        if (pressed & K_R) view_back -= 9, dirty = 1;
        home_held = keys & K_HOME ? home_held + 1 : 0;
        if (home_held) dirty = 1;
        if (home_held >= 30) { logf_("quit (HOME held)\n"); break; }

        /* the touchscreen: keys press when touched; the text scrolls when dragged */
        int kb_top = SCR_H - kb_pos;
        if (touch_began) {
            int r, k;
            if (kb_pos == KB_H && key_at(t_x, t_y, kb_top, &r, &k)) {
                held_r = r, held_k = k, held_frames = 0;
                type_key(&kb_rows[r][k]);
            } else if (kb_pos == 0 && !kb_want && t_x >= SCR_W - 34 && t_y >= SCR_H - 20) {
                kb_want = 1;                  /* the tab in the corner */
            }
            drag_acc = 0, dirty = 1;
        } else if (t_down && held_r >= 0) {   /* a held key repeats (not Shift, Ctrl, the hide key) */
            const Key *k = &kb_rows[held_r][held_k];
            if (++held_frames > 12 && held_frames % 2 == 0 && k->kind != KS_SHIFT && k->kind != KS_CTRL &&
                k->kind != KS_HIDE)
                type_key(k), dirty = 1;
        } else if (t_down && t_moved && t_start_y < kb_top) {
            drag_acc += drag_dy;
            while (drag_acc >= FONT12_H) view_back++, drag_acc -= FONT12_H, dirty = 1;
            while (drag_acc <= -FONT12_H) view_back--, drag_acc += FONT12_H, dirty = 1;
        }
        if (touch_ended && held_r >= 0) held_r = held_k = -1, dirty = 1;
        if (view_back > sb_count) view_back = sb_count;
        if (view_back < 0) view_back = 0;

        /* the keyboard slides */
        int target = kb_want ? KB_H : 0;
        if (kb_pos != target) {
            kb_pos += kb_pos < target ? 19 : -19;
            if ((kb_want && kb_pos > target) || (!kb_want && kb_pos < target)) kb_pos = target;
            dirty = 1;
        }

        int bl = blink_on();
        if (bl != last_blink) last_blink = bl, dirty = 1;
        if (bell_until >= frame) dirty = 1;
        if (term_dirty || dirty) {
            kb_top = SCR_H - kb_pos;
            draw_terminal(kb_top);
            if (kb_pos > 0) draw_keyboard(kb_top);
            else {                                    /* the tab that brings it back */
                fill(SCR_W - 30, SCR_H - 16, 30, 16, C_KEY);
                frame_rect(SCR_W - 30, SCR_H - 16, 30, 17, C_BAR);
                triangle(SCR_W - 15, SCR_H - 8, 0, C_HEAD);
            }
            if (bell_until >= frame) frame_rect(0, 0, SCR_W, kb_top, C_STAR);
            if (home_held) {                          /* hold HOME: a bar fills, then quit */
                fill(0, 0, SCR_W, 14, C_SEL);
                fill(0, 0, SCR_W * home_held / 30, 2, C_STAR);
                label(SCR_W / 2, 2, "Hold HOME to quit", C_TEXT);
            }
            present();
            term_dirty = dirty = 0;
        }
        dump_shot();
        frame++;
        next += 1.0 / 30;                             /* 30 frames a second, in tests too */
        double t = now_s();
        if (next < t - 0.1) next = t;
        if (next > t) {
            struct timespec ts = {0, (long)((next - t) * 1e9)};
            nanosleep(&ts, NULL);
        }
    }
    if (child > 0) {                                  /* hang up on the shell and what it runs */
        kill(-child, SIGHUP), kill(child, SIGHUP);
        for (int i = 0; i < 20 && waitpid(child, NULL, WNOHANG) == 0; i++) {
            struct timespec ts = {0, 25000000};
            nanosleep(&ts, NULL);
        }
        kill(-child, SIGKILL), kill(child, SIGKILL);
        waitpid(child, NULL, WNOHANG);
    }
    memset(fb, 0, (size_t)SCR_H * fb_stride);
    logf_("quitting\n");
    return 0;
}
