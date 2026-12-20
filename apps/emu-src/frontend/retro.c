/* caanoo-retro: a small libretro frontend for the GPH Caanoo, linked statically
 * with one core: gpSP (GBA, core_gba.h); built with -DCORE_SNES, Snes9x 2002
 * (SNES, core_snes.h); -DCORE_PS1, PCSX ReARMed (PS1, core_ps1.h); -DCORE_NES,
 * QuickNES (NES, core_nes.h); -DCORE_NES_FCEUMM, FCEUmm (the NES games QuickNES
 * can't play, core_fceumm.h); -DCORE_GB, Gambatte (Game Boy and Color, core_gb.h);
 * -DCORE_MD and -DCORE_SMS, PicoDrive (Genesis; Master System and Game Gear;
 * core_sega.h); -DCORE_DOOM, PrBoom (Doom and its WADs, core_doom.h); -DCORE_CAVE,
 * NXEngine (Cave Story and its data mods, core_cave.h).
 * Built with musl (toolchain/mcc).
 *
 *   gba.bin [ROM]           no ROM: the game list from roms/gba/ on the SD card
 *   gba.bin --systems FILE  the system list (BENCO Emulators' first screen)
 *
 * Files: the player's under the SD card's root (RETRO_ROOT, default /mnt/sd):
 * roms/<system>/, saves/<system>/, bios/ (gba_bios.bin, snesadvance.dat),
 * photo/ (screenshots); settings_<system>.cfg in the program's folder.
 *
 * Screen: /dev/fb0, 320x240 at 24 bits (B, G, R): the game 1:1, fit to the
 * width (correct shape) or stretched, optionally smoothed. Menus are drawn
 * off-screen and copied when they change (drawing on the visible screen
 * flickers). Sound: /dev/dsp, 16-bit stereo at 22050 Hz (the only setup the
 * driver plays cleanly, DESIGN_RULES.md), resampled from the core's rate;
 * it is never left to run dry (see dsp_keep_fed): menus feed it silence, a
 * thread does while saving. Timing: the clock, spinning the last milliseconds
 * (sleeps are 10 ms coarse), steered by up to 1.5% to hold ~90 ms of sound
 * queued; the core skips drawing a frame when the queue runs low.
 *
 * HOME: a tap opens the menu (states, settings, game list); held 1 s it saves
 * and quits. Saves: saves/<system>/<game>.srm (on quit), .st1-.st4 (states).
 *
 * Benchmark (on the device): RETRO_BENCH=slot RETRO_FRAMES=n RETRO_EV=/dev/null
 * RETRO_DSP=/dev/null: load that save state, run n frames as fast as they go with
 * frameskip off, log the time, save nothing.
 *
 * Testing (qemu, no devices): RETRO_FB=file RETRO_EV=events RETRO_DSP=file
 * RETRO_FRAMES=n RETRO_DUMP=dir RETRO_SHOTS=f1,f2 run n frames with no pacing;
 * an event's seconds field is the frame it happens on, and a held HOME
 * counts 60 frames as a second.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "libretro.h"

#ifdef PGO_GEN
/* The profile-collecting build (the speed test app, 2026-12-13): GCC's
   -fprofile-generate counts every branch while the player plays, and libgcov
   writes the counts (.gcda files: numbers, nothing of the game) when the program
   ends, under $GCOV_PREFIX. The toolchain's libgcov was built for newlib and
   finds stderr through newlib's _impure_ptr (struct _reent: errno, stdin,
   stdout, stderr): given one here. An exec ends the program without its exit
   handlers, so the counts are written first (PGO_DUMP). */
static void *pgo_reent[32];
void *_impure_ptr = pgo_reent;
__attribute__((constructor)) static void pgo_init(void)
{
    pgo_reent[1] = stdin, pgo_reent[2] = stdout, pgo_reent[3] = stderr;
}
extern void __gcov_dump(void);
#define PGO_DUMP() __gcov_dump()
#else
#define PGO_DUMP() ((void)0)
#endif
#include "../../matchfiled-src/src/font.h"
#include "../../common/usbin.h"

#define SCR_W 320
#define SCR_H 240

/* ------------------------------------------------------------------ basics */
static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return v && *v ? v : def;
}

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static double mono_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* The Caanoo's clock moves in 10 ms steps (clock_getres says so; gputest 4,
   2026-12-14): a 60 fps wait on it ends 20, 20, 10 ms apart. With screen sync
   the time comes from timer 3 (sync_init), a 900 kHz counter, its 32 bits
   (wrapping every 79 minutes) placed by the coarse clock: no state written,
   so any thread may call it. */
static volatile uint32_t *t3_regs;
static double t3_rate, t3_base;
static double now_s(void)
{
    volatile uint32_t *t = t3_regs;
    if (!t) return mono_s();
    t[0x988 / 4] = 0x48;                    /* running, latch the count */
    double fine = t[0x980 / 4] / t3_rate, wrap = 4294967296.0 / t3_rate;
    double n = (mono_s() - t3_base - fine) / wrap + 0.5;
    return t3_base + (n < 0 ? 0 : (double)(long long)n) * wrap + fine;
}

static int test_frames;         /* RETRO_FRAMES: a test run, no pacing */

/* A CPU speed probe: a two-instruction loop, timed. Reads nothing, changes
   nothing; only comparisons between runs mean anything: a different number
   means a different CPU clock. */
static double cpu_loop_rate(void)
{
#ifdef __arm__
    uint32_t n = 20000000;
    double t0 = now_s();
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(n) : : "cc");
    return 20.0 / (now_s() - t0);
#else
    return 0;
#endif
}

static uint32_t fnv(uint32_t h, const void *data, size_t n)   /* FNV-1a: a fingerprint */
{
    const uint8_t *b = data;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
static uint32_t state_hash;      /* the last state loaded; the benchmark logs it */
static volatile uint32_t pic_hash;   /* the last picture drawn, in a benchmark */
static int pic_hash_on;

static int frame = 1;           /* frames shown so far (menus' and the game's) */
/* the program and its settings and logs in the app folder; the player's files
   at the SD card's root: roms/<system>/, saves/<system>/, bios/, photo/ */
/* the app folder (game/emu/, the working folder): its programs in bin/, the
   settings, favorites and system list in config/ (since 2026-12-13: they were
   in the app folder itself; config_move_old moves them) */
static char app_dir[256] = ".", conf_dir[272], save_dir[300], cfg_path[320];
static char game_base[600];                 /* saves/<system>/<game> without an extension */
static char root_dir[256], roms_dir[300], bios_dir[300], photo_dir[300];

/* ------------------------------------------------------------------ screen */
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
static int fb_fd = -1, fb_stride = SCR_W * 3;
static uint8_t *fb;             /* the visible screen (mmap), or a buffer in tests */
/* Bytes a pixel on the screen. The Caanoo boots its screen at 24 bits; the
   emulators switch it to 16 (RGB565, what every core draws) by the display
   controller's own registers, as notaz's Caanoo emulators do, so a picture is
   copied as it is instead of converted pixel by pixel (2026-12-13). Through the
   driver (FBIOPUT_VSCREENINFO) it went wrong once: see fb16_on. */
static int fb_bpp = 3;
static size_t fb_len;           /* the mapped screen's bytes from fb (24-bit size) */

/* The display controller (MLC, POLLUX databook chapter 20) at 0xC0004000: the
   framebuffer is RGB layer 1, CONTROL1 0x58 (format in bits 16-31: 0x4653 BGR
   888, 0x4432 RGB565; bit 4 "dirty": apply at the next vsync), HSTRIDE 0x5C
   (bytes a pixel), VSTRIDE 0x60 (bytes a row), ADDRESS 0x6C. Read on the device
   (disptest, 2026-12-13): 0x4653d020, 3, 960, 0x05600000. */
#define MLC_TOP (0x00 / 4)               /* MLCCONTROLT: bit 3 applies the whole MLC's changes */
#define MLC_CTRL1 (0x58 / 4)
#define MLC_HSTRIDE1 (0x5C / 4)
#define MLC_VSTRIDE1 (0x60 / 4)
#define MLC_ADDR1 (0x6C / 4)
#define MLC_FMT_888 0x4653u
#define MLC_FMT_565 0x4432u
static volatile uint32_t *mlc_regs;
static uint32_t mlc_ctrl1_orig;
static volatile int fb16_active;

/* write layer 1's format and strides, apply them at the next vsync (the layer's
   dirty bit, and the MLC's own, as notaz's pollux_changemode does), and wait
   until the controller has taken them (the dirty bit clears; at most ~60 ms).
   Returns 1 if it did. Safe in a signal handler. */
static int mlc_set_layer1(volatile uint32_t *r, uint32_t ctrl, uint32_t hs, uint32_t vs)
{
    r[MLC_HSTRIDE1] = hs;
    r[MLC_VSTRIDE1] = vs;
    r[MLC_CTRL1] = (ctrl & ~(1u << 4)) | 1u << 4;
    r[MLC_TOP] |= 1u << 3;
    for (int i = 0; i < 60 && (r[MLC_CTRL1] & 1u << 4); i++) {
        struct timespec ts = {0, 1000000};
        nanosleep(&ts, NULL);
    }
    return !(r[MLC_CTRL1] & 1u << 4);
}

/* Back to 24 bits as the Caanoo had it: the screen cleared first (16-bit bytes
   would show as noise), then the layer's format and strides. A 24-bit run once
   drew garbage right after a 16-bit one ended (the speed test's third run,
   device, 2026-12-13): now it waits for the controller to take the change and
   (at the program's end, not in a signal) logs what it reads. Does nothing
   unless fb16_on switched. */
static void sync_off(void);
static int fb16_off_now(void)
{
    sync_off();
    if (!fb16_active) return -1;
    fb16_active = 0;
    if (fb) memset(fb, 0, fb_len);
    return mlc_set_layer1(mlc_regs, mlc_ctrl1_orig, 3, SCR_W * 3);
}
static void fb16_off(void) { fb16_off_now(); }
static void fb16_off_logged(void)          /* atexit */
{
    int took = fb16_off_now();
    if (took < 0) return;
    logf_("screen: back to 24-bit: layer 1 control %08x, strides %u %u%s\n", (unsigned)mlc_regs[MLC_CTRL1],
          (unsigned)mlc_regs[MLC_HSTRIDE1], (unsigned)mlc_regs[MLC_VSTRIDE1],
          took ? "" : " (the controller hadn't applied it after 60 ms)");
}

/* Switch the screen to 16 bits, only if the display controller reads exactly as
   the Caanoo leaves it (and the layer shows the memory we mapped). Not in tests,
   the screen test, or with config/screen24 (a file: anything in it) on the card. */
static void sync_init(void);
static uint32_t fb_phys0;                   /* layer 1's address as found (fb16_on) */
static void fb16_on(uint32_t smem_start, uint32_t yoff)
{
    char p[300];
    snprintf(p, sizeof p, "%s/screen24", conf_dir);
    const char *why = getenv("RETRO_SCREENTEST") ? "screen test" : getenv("RETRO_SCREEN24") ? "RETRO_SCREEN24"
                      : access(p, F_OK) == 0 ? "config/screen24" : NULL;
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) { logf_("screen: 24-bit (no /dev/mem: %s)\n", strerror(errno)); return; }
    void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0004000);
    close(fd);
    if (m == MAP_FAILED) { logf_("screen: 24-bit (mmap: %s)\n", strerror(errno)); return; }
    mlc_regs = m;
    uint32_t c = mlc_regs[MLC_CTRL1], hs = mlc_regs[MLC_HSTRIDE1], vs = mlc_regs[MLC_VSTRIDE1],
             a = mlc_regs[MLC_ADDR1];
    logf_("screen: layer 1 control %08x, strides %u %u, address %08x (the driver: %08x + %u rows)\n",
          c, hs, vs, a, smem_start, yoff);
    if (c >> 16 == MLC_FMT_565 && hs == 2 && vs == SCR_W * 2) {
        /* an earlier run of ours ended without putting it back (killed), or the
           controller hadn't taken it yet */
        logf_("screen: left at 16 bits by an earlier run\n");
        c = (c & 0xffffu) | MLC_FMT_888 << 16, hs = 3, vs = SCR_W * 3;
        if (why) {                          /* staying 24: put it back before drawing */
            int took = mlc_set_layer1(mlc_regs, c, hs, vs);
            logf_("screen: put back to 24-bit%s\n", took ? "" : " (not applied after 60 ms)");
        }
    }
    if (why) { logf_("screen: 24-bit (%s)\n", why); return; }
    if (c >> 16 != MLC_FMT_888 || hs != 3 || vs != SCR_W * 3 || (uint32_t)fb_stride != vs ||
        a != smem_start + yoff * vs || !(c & 1u << 5)) {
        logf_("screen: 24-bit (the display isn't set up as expected)\n");
        return;
    }
    mlc_ctrl1_orig = c & ~(1u << 4);
    memset(fb, 0, fb_len);
    fb16_active = 1;
    if (!mlc_set_layer1(mlc_regs, (mlc_ctrl1_orig & 0xffffu) | MLC_FMT_565 << 16, 2, SCR_W * 2))
        logf_("screen: the controller hadn't applied 16-bit after 60 ms\n");
    /* read back (the dirty bit clears itself at the vsync: not compared) */
    uint32_t c2 = mlc_regs[MLC_CTRL1] & ~(1u << 4), hs2 = mlc_regs[MLC_HSTRIDE1], vs2 = mlc_regs[MLC_VSTRIDE1];
    if (c2 != ((mlc_ctrl1_orig & 0xffffu) | MLC_FMT_565 << 16) || hs2 != 2 || vs2 != SCR_W * 2) {
        logf_("screen: the registers read back %08x %u %u; back to 24-bit\n", c2, hs2, vs2);
        fb16_off();
        return;
    }
    fb_bpp = 2, fb_stride = SCR_W * 2;
    atexit(fb16_off_logged);
    logf_("screen: 16-bit\n");
    fb_phys0 = a;
    sync_init();
}

static void sync_leftovers(volatile uint32_t *r);
/* emu.gpe, after the last program: a screen some run left at 16 bits (killed
   before it could put it back) back to 24 for the Caanoo's menu; and screen
   sync's changes (sync_leftovers) */
static int fb16_reset(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) return 1;
    void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0004000);
    close(fd);
    if (m == MAP_FAILED) return 1;
    volatile uint32_t *r = m;
    sync_leftovers(r);
    uint32_t c = r[MLC_CTRL1];
    if (c >> 16 == MLC_FMT_565 && r[MLC_HSTRIDE1] == 2 && r[MLC_VSTRIDE1] == SCR_W * 2) {
        int ffd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (ffd >= 0) {
            void *f = mmap(NULL, SCR_W * 3 * SCR_H, PROT_READ | PROT_WRITE, MAP_SHARED, ffd, 0);
            if (f != MAP_FAILED) memset(f, 0, SCR_W * 3 * SCR_H), munmap(f, SCR_W * 3 * SCR_H);
            close(ffd);
        }
        int took = mlc_set_layer1(r, (c & 0xffffu) | MLC_FMT_888 << 16, 3, SCR_W * 3);
        printf("screen put back to 24 bits%s\n", took ? "" : " (not applied after 60 ms)");
    }
    return 0;
}

/* ------------------------------------------------------------------ screen sync
 * The screen refreshes at 105.75 Hz (its timing registers: PLL1 261 MHz / 23,
 * 408 x 263 a frame), and the pictures were copied into it while it was being
 * shown: torn (gputest 4, device, 2026-12-14). With Screen sync (16-bit only):
 *   - each picture is drawn into one of three (the framebuffer and two after
 *     it, inside the 600 KB notaz's emulators use) and swapped in at a vsync:
 *     layer 1's ADDRESS, then its apply bit;
 *   - the time comes from timer 3 (now_s), as notaz's soc_pollux.c does;
 *   - each swap is aimed at its refresh: made halfway through the refresh
 *     before (gputest 5's "C": the ideal 1-and-2 pattern exactly);
 *   - "On" also retimes the LCD to a whole number of refreshes a frame (60 fps:
 *     ~120 Hz, 2 each; 50: 100 Hz; Doom's 35: 105 Hz, 3 each) by the pixel
 *     clock's divider (20-24) and VTOTAL (262-272): 60.12 and 119.80 Hz looked
 *     right on the device. The sound's resampling takes up the difference.
 * sync_off puts it all back: from fb16_off (every way out) and emu.gpe's
 * --screen-reset after each program (fb16_reset). */
#define SBUF_STEP 0x26000u                  /* 16-bit picture (150 KB) to the next, page-aligned */
#define T3_OURS ((144u << 4) | 2)           /* timer 3's divider: PLL1 / 145 (then / 2): 900 kHz */
#define LCD_CLK_BOOT 0x0163                 /* 0xC00031C4 as the Caanoo boots: PLL1, divider 23 */
#define LCD_VT_BOOT 262
static uint8_t *sbuf[3];
static uint32_t sbuf_phys[3];
static int s_back, s_pending = -1, s_shown;
/* Direct display (the PS1's GPU renderer): a picture in the 3D chip's 2D
   memory shown by layer 1 itself, through the display array window (the
   address + 0x20000000: the memory controller's block layout, rows 4096 bytes
   apart), nothing copied: reading GL's picture back cost ~10 ms a frame
   (device, 2026-12-14). The core sets retro_direct_addr (that address) and
   retro_direct_ptr (the same, mapped) for the frame it hands over, then
   video_refresh shows it. In tests (no display controller) the picture is
   in the chip's tile layout, rows of 32 in 2 KB tiles: copied out instead. */
uint32_t retro_direct_addr;
uint8_t *retro_direct_ptr;
static uint32_t direct_next;                /* to show at the next swap */
static uint8_t *direct_next_ptr;
static uint32_t lay_pend, lay_shown;        /* layer 1's address applied at the next vsync; on screen */
static uint8_t *lay_pend_ptr, *lay_shown_ptr;   /* a direct picture's mapping (NULL: one of ours) */
static volatile int sync_on, lcd_changed, t3_mine;
static volatile uint16_t *dpc_regs;
static int lcd_ok;                          /* the LCD's timing as the Caanoo boots: may be changed */
static int sync_k;                          /* refreshes a frame when retimed, else 0 */
static double vs_period, vs_t0, lcd_hz;     /* a refresh; a vsync's time (now_s) */

/* The LCD's timing written just after a vsync: lowering VTOTAL while the scan
   is already past the new value makes that frame run long (twice the next
   program found layer 1's apply bit still waiting after 60 ms, logs
   2026-12-14). Signal-safe. */
static void lcd_write(volatile uint16_t *d, volatile uint32_t *r, uint16_t clk, uint16_t vt)
{
    if (r) {
        r[MLC_CTRL1] |= 1u << 4;
        for (int i = 0; i < 2000000 && (r[MLC_CTRL1] & 1u << 4); i++) {}
    }
    d[0x84 / 2] = vt;
    d[0x1c4 / 2] = clk;
}

/* signal-safe */
static void sync_off(void)
{
    if (mlc_regs && fb_phys0 && (sync_on || mlc_regs[MLC_ADDR1] != fb_phys0)) {
        if (fb_bpp == 2) mlc_regs[MLC_VSTRIDE1] = SCR_W * 2;   /* from a direct picture's 4096 */
        mlc_regs[MLC_ADDR1] = fb_phys0;
        mlc_regs[MLC_CTRL1] |= 1u << 4;
        for (int i = 0; i < 2000000 && (mlc_regs[MLC_CTRL1] & 1u << 4); i++) {}
    }
    if (sync_on) sync_on = 0, fb = sbuf[0];
    if (lcd_changed && dpc_regs) {
        lcd_write(dpc_regs, mlc_regs, LCD_CLK_BOOT, LCD_VT_BOOT);
        lcd_changed = 0;
    }
    if (t3_mine) {
        volatile uint32_t *t = t3_regs;
        t3_regs = NULL;                     /* now_s: the system clock again */
        t[0x988 / 4] = 0x23;                /* stop, clear its interrupt (notaz's timer_cleanup) */
        t[0x980 / 4] = 0;
        t[0x9C0 / 4] = 0;
        t[0x9C4 / 4] = 0;
        t3_mine = 0;
    }
}

/* the next vsync: layer 1's settings applied again, unchanged (the apply bit
   clears at the vsync). 0 if none came in 100 ms. */
static int vs_wait(void)
{
    mlc_regs[MLC_CTRL1] |= 1u << 4;
    double give_up = now_s() + 0.1;
    while (mlc_regs[MLC_CTRL1] & 1u << 4)
        if (now_s() > give_up) return 0;
    return 1;
}

static int vs_measure(int n)
{
    if (!vs_wait()) return 0;
    double t0 = now_s(), t = t0;
    for (int i = 0; i < n; i++) {
        if (!vs_wait()) return 0;
        t = now_s();
    }
    vs_period = (t - t0) / n, vs_t0 = t;
    return 1;
}

/* Timer 3 and the two other pictures, once (fb16_on, the Caanoo only). Timer 3
   only if nobody's running it, or it's ours left running by a killed run. */
static void sync_init(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) return;
    volatile uint32_t *t = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0001000);
    volatile uint16_t *d = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0003000);
    volatile uint32_t *c = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0xC000F000);
    uint8_t *b = mmap(NULL, 2 * SBUF_STEP, PROT_READ | PROT_WRITE, MAP_SHARED, fd, fb_phys0 + SBUF_STEP);
    close(fd);
    if (t == MAP_FAILED || d == MAP_FAILED || c == MAP_FAILED || b == MAP_FAILED) {
        logf_("screen sync: can't map its registers\n");
        return;
    }
    uint32_t pll1 = c[0x008 / 4], ctrl = t[0x988 / 4], div = t[0x9C4 / 4], clocks = t[0x9C0 / 4];
    if (pll1 != 0x0024ae01) { logf_("screen sync: PLL1 %08x, not 261 MHz: off\n", pll1); return; }
    if ((ctrl & 8) && !(div == T3_OURS && clocks == 0x0c)) {
        logf_("screen sync: timer 3 in use (%08x %08x %08x): off\n", ctrl, clocks, div);
        return;
    }
    if (!(ctrl & 8)) {
        t[0x9C4 / 4] = T3_OURS;
        t[0x9C0 / 4] = 0x0c;                /* its clocks on */
        t[0x988 / 4] = 0x68;                /* run, clear its interrupt, latch; / 2 */
    }
    t3_rate = 261e6 / 2 / 145;
    t[0x988 / 4] = 0x48;
    t3_base = mono_s() - t[0x980 / 4] / t3_rate;
    t3_regs = t, t3_mine = 1;
    dpc_regs = d;
    uint16_t ht = d[0x7c / 2], vt = d[0x84 / 2], lclk = d[0x1c4 / 2];
    lcd_ok = ht == 407 && vt == LCD_VT_BOOT && lclk == LCD_CLK_BOOT;
    if (!lcd_ok && vt >= 262 && vt <= 272 && ht == 407 && (lclk & ~0x3f0u) == (LCD_CLK_BOOT & ~0x3f0u)) {
        /* ours, left by a killed run: back to the Caanoo's own first */
        lcd_write(d, mlc_regs, LCD_CLK_BOOT, LCD_VT_BOOT), lcd_ok = 1;
        logf_("screen sync: the LCD's timing was left changed (%u, %04x): put back\n", vt, lclk);
    }
    sbuf[0] = fb, sbuf_phys[0] = fb_phys0;
    for (int i = 1; i < 3; i++) {
        sbuf[i] = b + (i - 1) * SBUF_STEP, sbuf_phys[i] = fb_phys0 + i * SBUF_STEP;
        memset(sbuf[i], 0, SCR_W * SCR_H * 2);
    }
    logf_("screen sync: timer 3 %s at %.0f a second; pictures at %08x %08x %08x; LCD timing %s\n",
          ctrl & 8 ? "(ours, left running)" : "started", t3_rate, sbuf_phys[0], sbuf_phys[1], sbuf_phys[2],
          lcd_ok ? "as the Caanoo's" : "not as expected: not retimed");
}

static void lcd_restore(void)
{
    if (!lcd_changed) return;
    lcd_write(dpc_regs, mlc_regs, LCD_CLK_BOOT, LCD_VT_BOOT);
    lcd_changed = 0;
}

/* the game loop starts or resumes: mode 0 On (retimed), 1 swaps only, 2 off */
static void sync_start(double fps, int mode, int test)
{
    if (!t3_regs || !sbuf[1] || !fb16_active || test || mode == 2 || fps < 20 || fps > 125) {
        lcd_restore();
        sync_on = 0;
        return;
    }
    sync_k = 0;
    double want_hz = 0;
    int dv = 23, vt = LCD_VT_BOOT;
    if (mode == 0 && lcd_ok) {
        int k = (int)(105.75 / fps + 0.5);
        double target = (k < 1 ? 1 : k) * fps, err = 1;
        if (target >= 95 && target <= 122) {
            for (int d = 20; d <= 24; d++)
                for (int v = 262; v <= 272; v++) {
                    double hz = 261e6 / d / (408.0 * (v + 1)), e = hz > target ? hz / target - 1 : 1 - hz / target;
                    if (e < err) err = e, dv = d, vt = v, want_hz = hz;
                }
            sync_k = k < 1 ? 1 : k;
        }
    }
    if (sync_k) {
        if (dpc_regs[0x84 / 2] != vt || ((dpc_regs[0x1c4 / 2] >> 4) & 0x3f) != dv - 1) {
            lcd_changed = 1;
            lcd_write(dpc_regs, mlc_regs, (uint16_t)((LCD_CLK_BOOT & ~0x3f0u) | (unsigned)(dv - 1) << 4), (uint16_t)vt);
        }
    } else lcd_restore();
    if (!vs_measure(sync_k ? 40 : 30)) {
        logf_("screen sync: no vsync seen: off\n");
        lcd_restore();
        sync_k = 0, sync_on = 0;
        return;
    }
    lcd_hz = 1 / vs_period;
    s_shown = 0, s_pending = -1, s_back = 1;
    fb = sbuf[s_back];
    sync_on = 1;
    if (sync_k) logf_("screen sync: the LCD at %.2f Hz (divider %d, VTOTAL %d; worked out %.2f), %d refreshes a frame"
                      " (%.3f fps)\n", lcd_hz, dv, vt, want_hz, sync_k, fps);
    else logf_("screen sync: swaps at the vsyncs, the LCD at %.2f Hz (%.2f refreshes a frame)\n", lcd_hz,
               lcd_hz / fps);
}

static void lay_show(uint32_t addr, uint8_t *ptr, uint32_t vs);
static void direct_leave(uint8_t *to, uint32_t to_phys);
/* the menu: the picture on screen into the framebuffer itself, shown from there */
static void sync_pause(void)
{
    if (!sync_on) {                         /* a direct picture: into the framebuffer, shown from there */
        if (lay_shown_ptr || lay_pend_ptr || direct_next) direct_leave(fb, fb_phys0);
        return;
    }
    if (lay_shown_ptr || lay_pend_ptr || direct_next) {
        direct_leave(sbuf[0], sbuf_phys[0]);
        s_shown = 0, s_pending = -1;
        sync_on = 0;
        fb = sbuf[0];
        return;
    }
    double give_up = now_s() + 0.05;
    while ((mlc_regs[MLC_CTRL1] & 1u << 4) && now_s() < give_up) {}
    if (s_pending >= 0) s_shown = s_pending;
    if (s_shown != 0) {
        memcpy(sbuf[0], sbuf[s_shown], SCR_W * SCR_H * 2);
        mlc_regs[MLC_ADDR1] = sbuf_phys[0];
        vs_wait();
    }
    sync_on = 0;
    fb = sbuf[0];
}

/* the picture drawn (into fb): swapped in at the next vsync. The swap before
   it is let take first: until then the picture it replaces may be showing. */
static void sync_swap(void)
{
    double give_up = now_s() + 0.05;
    while ((mlc_regs[MLC_CTRL1] & 1u << 4) && now_s() < give_up) {}
    if (s_pending >= 0) s_shown = s_pending;
    if (direct_next) {                      /* GL's picture: ours all stay as they are */
        lay_show(direct_next, direct_next_ptr, 4096);
        direct_next = 0, direct_next_ptr = NULL;
        s_pending = -1;
        return;
    }
    lay_show(sbuf_phys[s_back], NULL, SCR_W * 2);
    s_pending = s_back;
    s_back = 3 - s_shown - s_pending;
    fb = sbuf[s_back];
}

/* layer 1's last address taken (its apply bit clear): on screen now */
static void lay_poll(void)
{
    if (lay_pend && mlc_regs && !(mlc_regs[MLC_CTRL1] & 1u << 4))
        lay_shown = lay_pend, lay_shown_ptr = lay_pend_ptr, lay_pend = 0, lay_pend_ptr = NULL;
}
/* layer 1 from addr at the next vsync, rows vs bytes apart */
static void lay_show(uint32_t addr, uint8_t *ptr, uint32_t vs)
{
    lay_poll();
    if (mlc_regs[MLC_VSTRIDE1] != vs) mlc_regs[MLC_VSTRIDE1] = vs;
    mlc_regs[MLC_ADDR1] = addr;
    mlc_regs[MLC_CTRL1] |= 1u << 4;
    lay_pend = addr, lay_pend_ptr = ptr;
}
/* the GPU renderer: may a picture be drawn over (not on screen, not about to be) */
int retro_direct_ok(void) { return mlc_regs && fb_bpp == 2 && fb16_active; }
int retro_direct_busy(uint32_t addr)
{
    lay_poll();
    return addr == lay_shown || addr == lay_pend || addr == direct_next;
}
/* a direct picture on screen (or about to be) copied into ours, shown from there */
static void direct_leave(uint8_t *to, uint32_t to_phys)
{
    if (!mlc_regs) return;
    double give_up = now_s() + 0.05;
    while ((mlc_regs[MLC_CTRL1] & 1u << 4) && now_s() < give_up) {}
    lay_poll();
    direct_next = 0, direct_next_ptr = NULL;
    if (!lay_shown_ptr && mlc_regs[MLC_VSTRIDE1] == SCR_W * 2) return;
    if (lay_shown_ptr)
        for (int y = 0; y < SCR_H; y++) memcpy(to + y * SCR_W * 2, lay_shown_ptr + y * 4096, SCR_W * 2);
    lay_show(to_phys, NULL, SCR_W * 2);
    vs_wait();
    lay_poll();
}

/* what a killed run leaves (emu.gpe's --screen-reset): the picture shown from
   one of ours, the LCD retimed, timer 3 running with our divider */
static void sync_leftovers(volatile uint32_t *r)
{
    int ffd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    uint32_t fix[20] = {0};
    if (ffd >= 0) ioctl(ffd, FBIOGET_FSCREENINFO, fix), close(ffd);
    uint32_t base = fix[4], a = r[MLC_ADDR1];
    if (base && (a == base + SBUF_STEP || a == base + 2 * SBUF_STEP || a >= 0x20000000u)) {
        if (a >= 0x20000000u) r[MLC_VSTRIDE1] = SCR_W * 2;   /* the PS1's GPU renderer's picture */
        r[MLC_ADDR1] = base;
        r[MLC_CTRL1] |= 1u << 4;
        for (int i = 0; i < 2000000 && (r[MLC_CTRL1] & 1u << 4); i++) {}
        printf("screen sync: the picture shown from %08x: back to %08x\n", a, base);
    }
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) return;
    volatile uint32_t *t = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0001000);
    volatile uint16_t *d = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC0003000);
    close(fd);
    if (d != MAP_FAILED) {
        uint16_t ht = d[0x7c / 2], vt = d[0x84 / 2], lclk = d[0x1c4 / 2];
        if (ht == 407 && vt >= 262 && vt <= 272 && (lclk & ~0x3f0u) == (LCD_CLK_BOOT & ~0x3f0u) &&
            (vt != LCD_VT_BOOT || lclk != LCD_CLK_BOOT)) {
            lcd_write(d, r, LCD_CLK_BOOT, LCD_VT_BOOT);
            printf("screen sync: the LCD's timing (%u, %04x) back to the Caanoo's\n", vt, lclk);
        }
    }
    if (t != MAP_FAILED && (t[0x988 / 4] & 8) && t[0x9C4 / 4] == T3_OURS && t[0x9C0 / 4] == 0x0c) {
        t[0x988 / 4] = 0x23, t[0x980 / 4] = 0, t[0x9C0 / 4] = 0, t[0x9C4 / 4] = 0;
        printf("screen sync: timer 3 stopped\n");
    }
}

/* the last vsync at or before t, counted from vs_t0 */
static double vs_at(double t)
{
    double k = (t - vs_t0) / vs_period;
    return k < 0 ? -(double)(long long)(1 - k) : (double)(long long)k;
}

/* screen_clear: all three */
static void sync_clear(void)
{
    for (int i = 0; i < 3; i++) memset(sbuf[i], 0, SCR_W * SCR_H * 2);
}

static int fb_open(void)
{
    const char *path = env_or("RETRO_FB", "/dev/fb0");
    fb_fd = open(path, O_RDWR | O_CLOEXEC | (getenv("RETRO_FB") ? O_CREAT : 0), 0644);
    if (fb_fd < 0) { logf_("no framebuffer %s: %s\n", path, strerror(errno)); return -1; }
    uint32_t var[40] = {0}, fix[20] = {0};
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, var) == 0 && ioctl(fb_fd, FBIOGET_FSCREENINFO, fix) == 0) {
        uint32_t xres = var[0], yres = var[1], yoff = var[5], bpp = var[6], line = fix[11];
        logf_("fb %ux%u, %u bpp, line %u, yoffset %u\n", xres, yres, bpp, line, yoff);
        if (xres != SCR_W || yres != SCR_H || bpp != 24) {
            logf_("the screen is not 320x240 at 24 bits\n");
            return -1;
        }
        if (line) fb_stride = line;
        uint8_t *m = mmap(NULL, (size_t)fb_stride * (yoff + SCR_H), PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
        if (m == MAP_FAILED) { logf_("fb mmap: %s\n", strerror(errno)); return -1; }
        fb = m + (size_t)yoff * fb_stride;
        fb_len = (size_t)SCR_H * fb_stride;
        memset(fb, 0, fb_len);
        fb16_on(fix[4], yoff);
    } else {
        fb = calloc(SCR_H, fb_stride);
        fb_len = (size_t)SCR_H * fb_stride;
        logf_("fb is a plain file (test)\n");
        /* tests: RETRO_FB16=1 draws as the 16-bit screen would (the dump reads it so) */
        if (atoi(env_or("RETRO_FB16", "0"))) fb_bpp = 2, fb_stride = SCR_W * 2, logf_("screen: 16-bit (test)\n");
    }
    memset(fb, 0, (size_t)SCR_H * fb_stride);
    return 0;
}

/* test runs: the screen as a PPM file */
static void fb_dump(void)
{
    const char *dir = getenv("RETRO_DUMP"), *shots = getenv("RETRO_SHOTS");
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
            const uint8_t *p = fb + y * fb_stride + x * fb_bpp;
            if (fb_bpp == 2) {          /* RGB565 as the 24-bit paths expand it */
                unsigned v = p[0] | p[1] << 8;
                fputc((v >> 8) & 0xf8, f), fputc((v >> 3) & 0xfc, f), fputc((v & 0x1f) << 3, f);
            } else
                fputc(p[2], f), fputc(p[1], f), fputc(p[0], f);
        }
    fclose(f);
}

/* ------------------------------------------------------------------ drawing
 * fill and text draw on a canvas: the off-screen UI buffer (menus) or the
 * screen itself (the FPS counter and messages over the game). */
static uint8_t ui_buf[SCR_H * SCR_W * 3], ui_bg[SCR_H * SCR_W * 3];
static uint8_t *cv = ui_buf;
static int cv_stride = SCR_W * 3, cv_bpp = 3;

static void on_ui(void) { cv = ui_buf, cv_stride = SCR_W * 3, cv_bpp = 3; }
static void on_screen(void) { cv = fb, cv_stride = fb_stride, cv_bpp = fb_bpp; }

static inline uint32_t rgb565(uint32_t rgb)
{
    return (rgb >> 8 & 0xf800) | (rgb >> 5 & 0x07e0) | (rgb >> 3 & 0x001f);
}
static inline void cv_put(uint8_t *p, uint32_t rgb)
{
    if (cv_bpp == 2) {
        uint32_t v = rgb565(rgb);
        p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8);
    } else
        p[0] = rgb, p[1] = rgb >> 8, p[2] = rgb >> 16;
}

static void fill(int x, int y, int w, int h, uint32_t rgb)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (int j = y; j < y + h; j++) {
        uint8_t *p = cv + j * cv_stride + x * cv_bpp;
        for (int i = 0; i < w; i++, p += cv_bpp) cv_put(p, rgb);
    }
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
                    cv_put(cv + (y + r) * cv_stride + (x + b) * cv_bpp, rgb);
                }
        }
    }
}
static void text(int x, int y, const char *s, uint32_t rgb) { text_f(1, x, y, s, rgb, 0, SCR_W); }
static void small(int x, int y, const char *s, uint32_t rgb) { text_f(0, x, y, s, rgb, 0, SCR_W); }
static void text_right(int rx, int y, const char *s, uint32_t rgb) { text(rx - (int)strlen(s) * FONT16_W, y, s, rgb); }

/* copy rows of a 24-bit picture (the UI buffer) to the screen */
static void present_buf(const uint8_t *src, int y, int h)
{
    if (fb_bpp == 2) {                      /* each row made 16-bit in a cached buffer, then copied */
        static uint16_t row[SCR_W];
        for (int j = y; j < y + h && j < SCR_H; j++) {
            const uint8_t *s = src + j * SCR_W * 3;
            for (int i = 0; i < SCR_W; i++, s += 3)
                row[i] = (uint16_t)((s[2] & 0xf8) << 8 | (s[1] & 0xfc) << 3 | s[0] >> 3);
            memcpy(fb + j * fb_stride, row, sizeof row);
        }
        return;
    }
    for (int j = y; j < y + h && j < SCR_H; j++) memcpy(fb + j * fb_stride, src + j * SCR_W * 3, SCR_W * 3);
}

/* the UI buffer to the screen; a whole new screen after slide_next set: wiped in (photos.h) */
static int slide_next, slide_have_old;
static void slide_run(int dir, const uint8_t *src);
static void present(int y, int h)
{
    if (slide_next && y == 0 && h >= SCR_H) {
        int d = slide_next;
        slide_next = 0;
        slide_run(d, ui_buf);
    }
    present_buf(ui_buf, y, h);
}

/* the house colors (the BENCO theme) */
#define C_BG 0x0b1408
#define C_TEXT 0xcdeab0
#define C_HEAD 0x78b946
#define C_BAR 0x3f5c28
#define C_DIM 0x55703f
#define C_WARN 0xd84a3a

/* ------------------------------------------------------------------ input */
enum { K_A = 1 << 0, K_B = 1 << 1, K_X = 1 << 2, K_Y = 1 << 3, K_L = 1 << 4, K_R = 1 << 5,
       K_H1 = 1 << 6, K_H2 = 1 << 7, K_HOME = 1 << 8,
       K_UP = 1 << 9, K_DOWN = 1 << 10, K_LEFT = 1 << 11, K_RIGHT = 1 << 12 };
#define K_DIRS (K_UP | K_DOWN | K_LEFT | K_RIGHT)
static int ev_fd = -1;
static uint32_t dev_keys;                          /* the Caanoo's own buttons, from event1 */
USBIN_CHECK_BITS();
static uint32_t keys, pressed, released, repeat;   /* repeat: directions, L and R firing (pressed or auto-repeat) */
static uint32_t stick_dirs;
static int stick_x = 128, stick_y = 128, rep_count[6];
static uint8_t pending[16];
static int have_pending;
static double home_since;                          /* when HOME went down */

static void ev_open(void)
{
    const char *path = env_or("RETRO_EV", "/dev/input/event1");
    ev_fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (ev_fd < 0) logf_("no input %s: %s\n", path, strerror(errno));
}

/* the stick (noisy, center ~128, range 34-255): latch a direction past 80 / 176,
   release it back inside 100-156 (DESIGN_RULES.md) */
static uint32_t stick_axis(int v, uint32_t old, uint32_t lo, uint32_t hi)
{
    if (v < 80) return lo;
    if (v > 176) return hi;
    if (v >= 100 && v <= 156) return 0;
    return old & (lo | hi);
}

static double clock_s(void) { return test_frames ? frame / 60.0 : now_s(); }

static void input_poll(void)
{
    uint32_t before = keys;
    if (ev_fd >= 0)
        for (;;) {
            if (!have_pending) {
                if (read(ev_fd, pending, 16) != 16) break;
                have_pending = 1;
            }
            if (test_frames) {
                int32_t when;
                memcpy(&when, pending, 4);
                if (when > frame) break;
            }
            uint16_t type = pending[8] | pending[9] << 8, code = pending[10] | pending[11] << 8;
            int32_t value;
            memcpy(&value, pending + 12, 4);
            have_pending = 0;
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
    released = before & ~keys;
    if (pressed & K_HOME) home_since = clock_s();
    repeat = 0;
    static const uint32_t rep_keys[6] = {K_UP, K_DOWN, K_LEFT, K_RIGHT, K_L, K_R};   /* L, R: paging */
    for (int i = 0; i < 6; i++) {
        uint32_t bit = rep_keys[i];
        if (!(keys & bit)) { rep_count[i] = 0; continue; }
        int c = ++rep_count[i];
        if (c == 1 || (c > 15 && (c - 15) % 4 == 0)) repeat |= bit;
    }
}

static double home_held(void) { return (keys & K_HOME) ? clock_s() - home_since : 0; }

/* ------------------------------------------------------------------ sound */
#define SNDCTL_DSP_RESET 0x5000
#define SNDCTL_DSP_SPEED 0xc0045002
#define SNDCTL_DSP_SETFMT 0xc0045005
#define SNDCTL_DSP_CHANNELS 0xc0045006
#define SNDCTL_DSP_SETFRAGMENT 0xc004500a
#define SNDCTL_DSP_GETOSPACE 0x8010500c
#define AFMT_S16_LE 0x10
#define OUT_RATE 22050
static int dsp_fd = -1, dsp_is_file, dsp_opened_before, dsp_frag = 2048, dsp_nfrag = 16;
static long long dsp_written;               /* bytes written since open: fragment boundaries */
static uint32_t rs_step, rs_phase;          /* resampler: input samples per output, 16.16 */
static double rs_base;                      /* rs_step unsteered (screen sync steers it: see the game loop) */
static void rs_set(double in_rate, double out)
{
    rs_base = in_rate / out * 65536.0;
    rs_step = (uint32_t)(rs_base + 0.5);
}
static double out_rate = OUT_RATE;          /* the rate the device really plays: see sound_rate_check */
static int16_t rs_prev[2];
static int16_t out_buf[8192 * 2];
static int out_n;                           /* stereo frames in out_buf */

static void dsp_open(double in_rate)
{
    const char *path = env_or("RETRO_DSP", "/dev/dsp");
    int file = getenv("RETRO_DSP") != NULL;
    dsp_fd = open(path, O_WRONLY | O_CLOEXEC | (file ? O_CREAT | (dsp_opened_before ? O_APPEND : O_TRUNC) : 0), 0644);
    if (dsp_fd < 0) { logf_("no sound %s: %s\n", path, strerror(errno)); return; }
    int quiet = dsp_opened_before;
    dsp_opened_before = 1;
    int frag = (16 << 16) | 11;             /* ask for 16 fragments of 2 KB: ~370 ms */
    ioctl(dsp_fd, SNDCTL_DSP_SETFRAGMENT, &frag);
    int fmt = AFMT_S16_LE, ch = 2, rate = OUT_RATE;
    if (ioctl(dsp_fd, SNDCTL_DSP_SETFMT, &fmt) < 0) {
        dsp_is_file = 1;
        if (!quiet) logf_("sound goes to a file (test)\n");
    } else {
        ioctl(dsp_fd, SNDCTL_DSP_CHANNELS, &ch);
        ioctl(dsp_fd, SNDCTL_DSP_SPEED, &rate);
        int info[4] = {0};
        ioctl(dsp_fd, SNDCTL_DSP_GETOSPACE, info);
        if (info[1] > 0 && info[2] > 0 && info[2] <= 65536) dsp_nfrag = info[1], dsp_frag = info[2];
        if (!quiet) logf_("sound: fmt %#x, %d ch, %d Hz; %d fragments of %d bytes\n", fmt, ch, rate, info[1], info[2]);
        if (fmt != AFMT_S16_LE || ch != 2 || rate != OUT_RATE) {
            logf_("sound device refused 16-bit stereo %d Hz: silent\n", OUT_RATE);
            close(dsp_fd);
            dsp_fd = -1;
            return;
        }
    }
    dsp_written = 0;
    rs_set(in_rate, out_rate);
    rs_phase = 0;
    rs_prev[0] = rs_prev[1] = 0;
    out_n = 0;
    if (!quiet) logf_("resampling %.0f Hz to %d Hz\n", in_rate, OUT_RATE);
}

/* The last 10 s of sound, for the HOME menu's Save sound: what the core made
   (at its own rate) and what the game loop gave the driver (22050 Hz, its
   silence top-ups included). Crunchy PS1 sound with no top-ups in the log
   (device, 2026-12-14): is it in the emulation or below the program? Only
   the game's own sound is kept (the menus' silence isn't). */
#define REC_S 10
struct rec { int16_t *buf; size_t cap, pos; int full; };
static struct rec rec_core, rec_out;
static void rec_put(struct rec *r, const int16_t *p, size_t frames)
{
    if (!r->buf) return;
    while (frames) {
        size_t k = r->cap - r->pos < frames ? r->cap - r->pos : frames;
        memcpy(r->buf + 2 * r->pos, p, k * 4);
        p += 2 * k, frames -= k, r->pos += k;
        if (r->pos == r->cap) r->pos = 0, r->full = 1;
    }
}
static void rec_start(double core_rate)
{
    size_t c = (size_t)(core_rate * REC_S), o = (size_t)OUT_RATE * REC_S;
    if (rec_core.buf && rec_core.cap == c) return;
    free(rec_core.buf), free(rec_out.buf);
    memset(&rec_core, 0, sizeof rec_core), memset(&rec_out, 0, sizeof rec_out);
    rec_core.buf = malloc(c * 4), rec_out.buf = malloc(o * 4);
    if (!rec_core.buf || !rec_out.buf) { free(rec_core.buf), free(rec_out.buf); rec_core.buf = rec_out.buf = NULL; return; }
    rec_core.cap = c, rec_out.cap = o;
}

static size_t audio_batch(const int16_t *data, size_t frames)
{
    rec_put(&rec_core, data, frames);
    for (size_t i = 0; i < frames; i++) {
        int l = data[2 * i], r = data[2 * i + 1];
        while (rs_phase < 65536 && out_n < 8192) {
            /* the step's fraction in 15 bits: a jump of up to 65535 times
               a 16-bit fraction overflowed 32 bits (crackle on loud sound) */
            int f = (int)(rs_phase >> 1);
            out_buf[2 * out_n] = rs_prev[0] + (((l - rs_prev[0]) * f) >> 15);
            out_buf[2 * out_n + 1] = rs_prev[1] + (((r - rs_prev[1]) * f) >> 15);
            out_n++;
            rs_phase += rs_step;
        }
        rs_phase -= 65536;
        rs_prev[0] = l, rs_prev[1] = r;
    }
    return frames;
}

static void audio_sample(int16_t l, int16_t r)
{
    int16_t s[2] = {l, r};
    audio_batch(s, 1);
}

static int audio_queued(void)               /* bytes waiting in the driver, -1 unknown */
{
    int info[4];
    if (dsp_fd < 0 || dsp_is_file || ioctl(dsp_fd, SNDCTL_DSP_GETOSPACE, info) < 0) return -1;
    return info[1] * info[2] - info[3];
}

static void dsp_write(const void *p, size_t n)
{
    while (n) {
        ssize_t w = write(dsp_fd, p, n);
        if (w < 0) {
            if (errno != EINTR) { logf_("sound write: %s\n", strerror(errno)); return; }
            continue;
        }
        dsp_written += w, n -= w, p = (const char *)p + w;
    }
}

static void audio_flush(void)
{
    rec_put(&rec_out, out_buf, (size_t)out_n);
    if (dsp_fd >= 0 && out_n) dsp_write(out_buf, out_n * 4);
    out_n = 0;
}

/* The driver must never be left with old sound in its buffer: when it runs dry,
   or is closed in the middle of a fragment, it plays what is still there (noise
   on the device: quitting, opening the HOME menu). So:
   - menus keep it fed with silence at the game's level (dsp_keep_fed, every
     menu frame), and a thread does during slow work (saving: slow_begin);
   - before closing, a whole buffer of silence, ending on a 32 KB boundary
     (dsp_quiet_all);
   - back in the game, that extra silence is let play out first (dsp_settle),
     or the sound would run behind the picture from then on. */
#define DSP_LEVEL 8192                      /* bytes queued in play: ~90 ms */
static const int16_t silence[16384];

static void dsp_keep_fed(void)
{
    if (dsp_fd < 0) return;
    if (dsp_is_file) {                      /* tests: a frame's worth, as a device would play */
        static int acc;
        acc += OUT_RATE;
        int n = acc / 60;
        acc %= 60;
        dsp_write(silence, (size_t)n * 4);
        return;
    }
    int q = audio_queued();
    if (q >= 0 && q < DSP_LEVEL) dsp_write(silence, (DSP_LEVEL - q) & ~3);
}

/* The driver reports the 2 KB fragments asked for, but closing on a 2 KB boundary
   still played noise (quitting, device 2026-12-12): it seems to play in its default
   32 KB fragments inside. So end on a 32 KB boundary, after at least a full buffer. */
#define DSP_HW_FRAG 32768
static void dsp_quiet_all(void)
{
    if (dsp_fd < 0 || dsp_is_file) return;
    size_t full = (size_t)dsp_frag * dsp_nfrag;
    if (full < DSP_HW_FRAG) full = DSP_HW_FRAG;
    long long end = dsp_written + (long long)full;
    end = (end + DSP_HW_FRAG - 1) / DSP_HW_FRAG * DSP_HW_FRAG;
    size_t n = (size_t)(end - dsp_written);
    while (n) {
        size_t k = n < sizeof silence ? n : sizeof silence;
        dsp_write(silence, k);
        n -= k;
    }
}

static void dsp_settle(void)
{
    if (dsp_fd < 0 || dsp_is_file) return;
    double give_up = now_s() + 1.0;
    while (audio_queued() > DSP_LEVEL && now_s() < give_up) {
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
    }
}

/* Slow work (saving to the card: write and sync can take a second) outruns any
   silence queued ahead, and the driver runs dry: noise after saving a state
   (device, 2026-12-12). A thread keeps it fed while the slow work runs. */
static pthread_t feeder;
static volatile int feeder_on;

static void *feeder_main(void *arg)
{
    (void)arg;
    while (feeder_on) {
        dsp_keep_fed();
        struct timespec ts = {0, 5000000};
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void slow_begin(void)
{
    if (dsp_fd < 0 || dsp_is_file || feeder_on) return;
    feeder_on = 1;
    if (pthread_create(&feeder, NULL, feeder_main, NULL) != 0) feeder_on = 0;
}

static void slow_end(void)
{
    if (!feeder_on) return;
    feeder_on = 0;
    pthread_join(feeder, NULL);
}

/* Closing played noise however much silence came first (2 KB and 32 KB boundaries
   both, device 2026-12-12), while an open, fed device never did. Perhaps the
   driver's real buffer is its default 8 x 32 KB whatever SETFRAGMENT reports, and
   closing plays some of it out. So: silence, then RESET (stop now, drop the rest),
   then close. Whether the driver takes RESET goes to the log. */
static void dsp_close(void)
{
    if (dsp_fd < 0) return;
    dsp_quiet_all();
    if (!dsp_is_file) {
        int r = ioctl(dsp_fd, SNDCTL_DSP_RESET, 0);
        logf_("sound: reset %s\n", r == 0 ? "ok" : strerror(errno));
    }
    close(dsp_fd);
    dsp_fd = -1;
}

/* ------------------------------------------------------------------ settings */
typedef struct {
    const char *key, *label, *help;
    int n, def;
    const char *names[6];
} Setting;

#if defined(CORE_SNES)
#include "core_snes.h"
#elif defined(CORE_PS1)
#include "core_ps1.h"
#elif defined(CORE_NES)
#include "core_nes.h"
#elif defined(CORE_NES_FCEUMM)
#include "core_fceumm.h"
#elif defined(CORE_GB)
#include "core_gb.h"
#elif defined(CORE_MD) || defined(CORE_SMS)
#include "core_sega.h"
#elif defined(CORE_DOOM)
#include "core_doom.h"
#elif defined(CORE_CAVE)
#include "core_cave.h"
#else
#include "core_gba.h"
#endif
/* hooks only some cores have (Doom's soundfont music): a core header that
   defines one says so with CORE_HAS_<name> */
#ifndef CORE_HAS_INIT
static void core_init(void) {}              /* before the settings are read */
#endif
#ifndef CORE_HAS_ENV
static bool core_environment(unsigned cmd, void *data) { (void)cmd, (void)data; return false; }
#endif
#ifndef CORE_HAS_MIX
static void core_mix(int16_t *buf, int frames) { (void)buf, (void)frames; }   /* a frame's sound */
#endif
#ifndef CORE_HAS_OLDSET
/* a setting under a key from an older version: the core's to convert (1 if it did) */
static int core_old_setting(const char *k, const char *v) { (void)k, (void)v; return 0; }
#endif
#ifndef CORE_HAS_END
static void core_end(void) {}               /* the run is over: the core's last words for the log */
#endif
#ifndef CORE_HAS_REFUSE
/* a game the core can't play, known before it tries: why, for the screen */
static const char *core_refuse(const char *rom) { (void)rom; return NULL; }
#endif

/* the Caanoo buttons a player can map */
#define NBTN 8
static const char *const btn_names[NBTN] = {"A", "B", "X", "Y", "L", "R", "HELP I", "HELP II"};
static const uint32_t btn_bits[NBTN] = {K_A, K_B, K_X, K_Y, K_L, K_R, K_H1, K_H2};
static int map[NBTN];
static char last_game[256];
static int options_changed;     /* tell the core (GET_VARIABLE_UPDATE) */

static void settings_defaults(void)
{
    for (int i = 0; i < S_N; i++) set[i] = settings_def[i].def;
    memcpy(map, map_def, sizeof map);
}

static int mapver;                          /* which defaults settings.cfg was saved with */

/* Per-game settings (the user's request, 2026-12-13): saves/<system>/<game>.cfg,
   every setting and button, in place of the global ones for that game when it
   exists. "Settings for" in a game's Settings switches it on (from the values
   shown) and off (the file goes, the global values come back). The global
   values are kept in gset/gmap meanwhile, so the global file still gets them
   (with "last") whatever the game uses. */
static int profile_on;                      /* the game's own settings are in use */
static int gset[S_N], gmap[NBTN];           /* the global settings, while profile_on */

static void profile_path(char *out, size_t size) { snprintf(out, size, "%.600s.cfg", game_base); }

static void settings_read(const char *path, int global)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[320];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (global && !strcmp(k, "last")) { snprintf(last_game, sizeof last_game, "%s", v); continue; }
        if (global && !strcmp(k, "mapver")) { mapver = atoi(v); continue; }
        if (core_old_setting(k, v)) continue;
        if (!strcmp(k, "clock")) {          /* before 740 was added: 0-3 the same; 4, 780, now 740 */
            int c = atoi(v);
            if (c >= 0 && c <= 4) set[S_CLOCK] = c;
            continue;
        }
        for (int i = 0; i < S_N; i++)
            if (!strcmp(k, settings_def[i].key) && atoi(v) >= 0 && atoi(v) < settings_def[i].n) set[i] = atoi(v);
        for (int i = 0; i < NBTN; i++) {
            char name[16];
            snprintf(name, sizeof name, "button%d", i);
            if (!strcmp(k, name) && atoi(v) >= 0 && atoi(v) < ACT_N) map[i] = atoi(v);
        }
    }
    fclose(f);
}

static void settings_load(void)
{
    settings_defaults();
    mapver = 0;
    if (access(cfg_path, R_OK) != 0) return;
    settings_read(cfg_path, 1);
    if (mapver < MAP_VERSION) {             /* new default buttons since this was saved */
#if MAP_VERSION > 1
        if (!memcmp(map, map_old_def, sizeof map)) {
            memcpy(map, map_def, sizeof map);
            logf_("buttons: moved to the new defaults\n");
        }
#endif
        mapver = MAP_VERSION;
    }
}

static void settings_write(const char *path, const int *sv, const int *mv, int global)
{
    char tmp[700];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { logf_("can't write %s: %s\n", tmp, strerror(errno)); return; }
    for (int i = 0; i < S_N; i++) fprintf(f, "%s=%d\n", settings_def[i].key, sv[i]);
    for (int i = 0; i < NBTN; i++) fprintf(f, "button%d=%d\n", i, mv[i]);
    if (global) {
        fprintf(f, "mapver=%d\n", MAP_VERSION);
        if (last_game[0]) fprintf(f, "last=%s\n", last_game);
    }
    slow_begin();
    fclose(f);
    rename(tmp, path);
    sync();
    slow_end();
}

/* the global file: the values in use, or the kept global ones while a game has
   its own; and the game's own file when it has one */
static void settings_save(void)
{
    if (!profile_on) { settings_write(cfg_path, set, map, 1); return; }
    settings_write(cfg_path, gset, gmap, 1);
    char path[700];
    profile_path(path, sizeof path);
    settings_write(path, set, map, 0);
}

/* at a game's start (game_base set): its own settings, if it has them */
static void profile_load(void)
{
    char path[700];
    profile_path(path, sizeof path);
    if (access(path, R_OK) != 0) return;
    memcpy(gset, set, sizeof gset), memcpy(gmap, map, sizeof gmap);
    settings_read(path, 0);
    profile_on = 1;
    logf_("settings: this game's own, %s\n", path);
}

/* "Settings for": on, from the values in use; off, back to the global ones */
static void profile_switch(int on)
{
    char path[700];
    profile_path(path, sizeof path);
    if (on && !profile_on) {
        memcpy(gset, set, sizeof gset), memcpy(gmap, map, sizeof gmap);
        profile_on = 1;
    } else if (!on && profile_on) {
        memcpy(set, gset, sizeof gset), memcpy(map, gmap, sizeof gmap);
        profile_on = 0;
        if (unlink(path) == 0) logf_("settings: %s removed, the global ones again\n", path);
        slow_begin(); sync(); slow_end();
    }
}

/* ------------------------------------------------------------------ menu pacing */
static double ui_next;

static int ui_begin(void)       /* start a menu frame; 0: the test run is over */
{
    if (test_frames && frame >= test_frames) return 0;
    input_poll();
    return 1;
}

static void ui_end(void)
{
    dsp_keep_fed();
    fb_dump();
    frame++;
    if (test_frames) return;
    double t = now_s();
    ui_next += 1.0 / 60;
    if (ui_next < t - 0.1) ui_next = t;
    if (ui_next - t > 0.012) {
        struct timespec ts = {0, (long)((ui_next - t - 0.011) * 1e9)};
        nanosleep(&ts, NULL);
    }
    while (now_s() < ui_next) {}
}

/* the frame of every menu screen: title, rule, footer */
static void ui_frame(const char *title, const char *help, const char *keys_line)
{
    on_ui();
    fill(0, 0, SCR_W, SCR_H, C_BG);
    text(8, 4, title, C_HEAD);
    fill(8, 22, SCR_W - 16, 1, C_BAR);
    fill(8, 215, SCR_W - 16, 1, C_BAR);
    if (help) small(8, 217, help, C_TEXT);
    small(8, 228, keys_line, C_DIM);
}

/* ------------------------------------------------------------------ brightness */
/* Brightness (2026-12-16; untested on the device): the Caanoo's own, the one
   the menu sets. GPH's SDL_SetLcdChange(3, value) is ioctl(fb, 0x4008445a,
   {3, value}) on the framebuffer, the backlight's PWM duty in the kernel. The
   menu's Brightness 1-4 (common.ini [display] brightness; 3 when missing or
   out of range, as the menu reads it) are 30, 35, 40, 50; nothing past those
   is sent. The row starts at the system's level and a change shows at once,
   but common.ini is on the internal flash: read here, never written. So a
   change lasts until the emulator quits, which puts the system's level back. */
#define LCD_CHANGE 0x4008445a                       /* _IOW('D', 0x5a, int[2]) */
static const int bright_val[5] = {0, 30, 35, 40, 50};
static int bright = 3, bright_sys = 3, bright_sent; /* now 1-4; the system's 1-4 */

static void bright_send(int level)
{
    int v[2] = {3, bright_val[level]};
    int r = ioctl(fb_fd, LCD_CHANGE, v);
    logf_("brightness %d (%d): %s\n", level, v[1], r == 0 ? "set" : strerror(errno));
}

static void bright_restore(void)                    /* atexit */
{
    if (bright_sent && fb_fd >= 0) bright_send(bright_sys);
}

static void bright_apply(void)
{
    bright_send(bright);
    if (!bright_sent) atexit(bright_restore), bright_sent = 1;
}

static void bright_load(void)
{
    char line[96], sec[32] = "";
    FILE *f = fopen(env_or("RETRO_COMMON_INI", "/mnt/ubifs/usr/gp2x/common.ini"), "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            int v;
            if (sscanf(line, " [%31[^]]", sec) == 1) continue;
            if (!strcmp(sec, "display") && sscanf(line, " brightness = %d", &v) == 1)
                bright_sys = v >= 1 && v <= 4 ? v : 3;
        }
        fclose(f);
    }
    bright = bright_sys;
    logf_("brightness: the system's %d\n", bright_sys);
}

/* ------------------------------------------------------------------ the app's own settings
 * config/emu.cfg, for every system (2026-12-20): how the game lists look, the menu
 * effect. At the end of Settings, under "All systems", after Restore defaults
 * (which leaves them be). */
enum { LIST_NAMES, LIST_SHOTS, LIST_BOXES, LIST_N };
static const char *const list_names[LIST_N] = {"Names", "Screenshots", "Box art"};
static int app_lists = LIST_NAMES;          /* the game lists: names, or grids of pictures (grid.h) */
static int app_fx = 1;                      /* the menu effects: the HOME menu's, the wipes (photos.h) */
static char app_cfg_path[320];

static void app_cfg_load(void)
{
    snprintf(app_cfg_path, sizeof app_cfg_path, "%s/emu.cfg", conf_dir);
    FILE *f = fopen(app_cfg_path, "r");
    char line[96];
    int v;
    while (f && fgets(line, sizeof line, f))
        if (sscanf(line, "menu_effect=%d", &v) == 1) app_fx = v != 0;
        else if (sscanf(line, "game_lists=%d", &v) == 1 && v >= 0 && v < LIST_N) app_lists = v;
    if (f) fclose(f);
    if (getenv("RETRO_FX")) app_fx = atoi(getenv("RETRO_FX")) != 0;   /* tests: for this run */
    if (getenv("RETRO_LISTS")) app_lists = atoi(getenv("RETRO_LISTS")) % LIST_N;
}

static int write_file_(const char *path, const void *p, size_t n);
static void app_cfg_save(void)
{
    char t[64];
    int n = snprintf(t, sizeof t, "game_lists=%d\nmenu_effect=%d\n", app_lists, app_fx);
    write_file_(app_cfg_path, t, (size_t)n);
}

/* ------------------------------------------------------------------ settings menu */
enum { ROW_HEAD, ROW_SET, ROW_BTN, ROW_PAD, ROW_DEFAULTS, ROW_PROFILE, ROW_BRIGHT, ROW_LISTS, ROW_FX };
typedef struct { int kind, idx; const char *head; } Row;

static int settings_rows(Row *r)
{
    int n = 0;
    if (game_base[0]) r[n++] = (Row){ROW_PROFILE, 0, 0};   /* in a game: whose settings these are */
    r[n++] = (Row){ROW_HEAD, 0, "Picture"};
    /* a setting with one choice is not shown (Cave Story: 320x240, the screen's
       own size, so no Screen size or Smoothing) */
    if (settings_def[S_SCALE].n > 1) r[n++] = (Row){ROW_SET, S_SCALE, 0};
    if (settings_def[S_SMOOTH].n > 1) r[n++] = (Row){ROW_SET, S_SMOOTH, 0};
    r[n++] = (Row){ROW_SET, S_FPS, 0};
    r[n++] = (Row){ROW_SET, S_SYNC, 0};
    r[n++] = (Row){ROW_BRIGHT, 0, 0};
    r[n++] = (Row){ROW_HEAD, 0, "Emulation"};
    for (int i = 0; emu_rows[i] >= 0; i++) r[n++] = (Row){ROW_SET, emu_rows[i], 0};
    r[n++] = (Row){ROW_HEAD, 0, "Buttons"};
    for (int i = 0; i < NBTN; i++) r[n++] = (Row){ROW_BTN, i, 0};
    for (int i = 0; rows_after_buttons[i] >= 0; i++) r[n++] = (Row){ROW_SET, rows_after_buttons[i], 0};
    r[n++] = (Row){ROW_PAD, 0, 0};
    r[n++] = (Row){ROW_DEFAULTS, 0, 0};
    r[n++] = (Row){ROW_HEAD, 0, "All systems"};
    r[n++] = (Row){ROW_LISTS, 0, 0};
    r[n++] = (Row){ROW_FX, 0, 0};
    return n;
}

static char osd[48];                        /* a message over the game */
static int osd_frames;

/* A DirectInput pad's layout, learned (common/usbin.h): each button asked for
   by its place, kept in usbpads.txt on the card for every app. Returns -1 if
   the test run ended in here. */
static int pad_setup(void)
{
    static const int order[9] = {2, 1, 3, 0, 4, 5, 6, 7, 8};       /* usbin_bnames: X B Y A L R HELP1 HELP2 HOME */
    static const char *const ask[9] = {"the left face button", "the right face button", "the top face button",
                                       "the bottom face button", "the left shoulder (L)", "the right shoulder (R)",
                                       "Start (HELP I)", "Select (HELP II)", "Home or Guide, if it has one"};
    int idx[9], step = 0, dirty = 1;
    for (int i = 0; i < 9; i++) idx[i] = -1;
    usbin_learn_start();
    usbin_learn_take();
    for (;;) {
        if (!ui_begin()) { usbin_learn_cancel(); return -1; }
        if (usbin_dinput_pad() < 0 || (pressed & K_HOME)) { usbin_learn_cancel(); logf_("USB pad setup: cancelled\n"); return 0; }
        int b = usbin_learn_take(), skip = (pressed & K_Y) != 0;
        if (b >= 0)
            for (int i = 0; i < 9; i++) if (idx[i] == b) b = -1;  /* a button only once */
        if (b >= 0 || skip) {
            idx[order[step]] = b;
            if (++step == 9) break;
            dirty = 1;
        }
        if (dirty) {
            char line[64];
            ui_frame("USB controller", "Its buttons go where the Caanoo's are",
                     "Y or Backspace: skip   HOME or Esc: cancel");
            snprintf(line, sizeof line, "%d of 9: on the pad, press", step + 1);
            text(16, 70, line, C_TEXT);
            text(16, 92, ask[order[step]], 0xffffff);
            text(16, 130, usbin_dev[usbin_dinput_pad()].name, C_DIM);
            present(0, SCR_H);
            dirty = 0;
        }
        ui_end();
    }
    int ok = usbin_learn_save(idx);
    snprintf(osd, sizeof osd, ok ? "USB controller set up" : "Couldn't save the layout");
    osd_frames = 120;
    return 0;
}

/* returns 0 normally, -1 if the test run ended in here */
static int settings_menu(void)
{
    Row rows[48];
    int n = settings_rows(rows), sel = 0, top = 0, dirty = 1, changed = 0;
    while (rows[sel].kind != ROW_SET) sel++;   /* on Screen size, as always: "Settings for" is above it */
    const int vis = 11;
    for (;;) {
        if (!ui_begin()) return -1;
        if (pressed & (K_Y | K_HOME)) break;
        int step = (repeat & K_DOWN) ? 1 : (repeat & K_UP) ? -1 : 0;
        if (step) {
            int s = sel;
            do s += step; while (s >= 0 && s < n && rows[s].kind == ROW_HEAD);
            if (s >= 0 && s < n) sel = s, dirty = 1;
        }
        int lr = (repeat & K_RIGHT) ? 1 : (repeat & K_LEFT) ? -1 : 0;
        if (pressed & K_B) lr = 1;
        Row *r = &rows[sel];
        if (lr && r->kind == ROW_PROFILE) {
            profile_switch(!profile_on);
            dirty = changed = 1;
        } else if (lr && r->kind == ROW_SET) {
            int m = settings_def[r->idx].n;
            set[r->idx] = (set[r->idx] + lr + m) % m;
            dirty = changed = 1;
        } else if (lr && r->kind == ROW_BRIGHT) {
            bright = (bright + lr + 3) % 4 + 1;
            bright_apply();
            dirty = 1;
        } else if (lr && r->kind == ROW_BTN) {
            map[r->idx] = (map[r->idx] + lr + ACT_N) % ACT_N;
            dirty = changed = 1;
        } else if (lr && r->kind == ROW_LISTS) {
            app_lists = (app_lists + lr + LIST_N) % LIST_N;
            app_cfg_save();
            dirty = 1;
        } else if (lr && r->kind == ROW_FX) {
            app_fx = !app_fx;
            app_cfg_save();
            dirty = 1;
        } else if ((pressed & K_B) && r->kind == ROW_PAD && usbin_dinput_pad() >= 0) {
            if (pad_setup() < 0) return -1;
            dirty = 1;
        } else if ((pressed & K_B) && r->kind == ROW_DEFAULTS) {
            settings_defaults();
            dirty = changed = 1;
        }
        if (sel < top + 1 && top > 0) top = sel - 1 < 0 ? 0 : sel - 1;   /* keep a section title in view */
        if (sel >= top + vis) top = sel - vis + 1;
        if (dirty) {
            const char *help = r->kind == ROW_SET ? settings_def[r->idx].help
                             : r->kind == ROW_BTN ? "What this Caanoo button does in a game"
                             : r->kind == ROW_PAD ? "B: teach it a USB pad's buttons (XInput needs none)"
                             : r->kind == ROW_BRIGHT ? "The Caanoo's own, 1 dimmest. Not kept on quit"
                             : r->kind == ROW_FX ? "An old TV's HOME menu; screens slide in"
                             : r->kind == ROW_LISTS ? (app_lists == LIST_NAMES ? "Game lists as names, as many as fit"
                                                       : app_lists == LIST_SHOTS ? "Pictures from Screenshot (HOME menu)"
                                                       : "Box fronts: boxart.py (on a PC) puts them on")
                             : r->kind == ROW_PROFILE ? (profile_on ? "This game keeps its own; All games drops them"
                                                                    : "This game: its own settings, from these")
                             : "Press B to set everything back";
            ui_frame(profile_on ? "Settings: this game" : "Settings", help, "B/stick change   Y or HOME back");
            for (int i = 0; i < vis && top + i < n; i++) {
                Row *w = &rows[top + i];
                int y = 27 + i * 17;
                if (w->kind == ROW_HEAD) { text(8, y, w->head, C_HEAD); continue; }
                if (top + i == sel) fill(4, y - 1, SCR_W - 8, 17, C_BAR);
                uint32_t c = top + i == sel ? 0xffffff : C_TEXT;
                char label[40], val[24];
                if (w->kind == ROW_SET) {
                    snprintf(label, sizeof label, "%s", settings_def[w->idx].label);
                    snprintf(val, sizeof val, "< %s >", settings_def[w->idx].names[set[w->idx]]);
                } else if (w->kind == ROW_BTN) {
                    snprintf(label, sizeof label, "Caanoo %s", btn_names[w->idx]);
                    snprintf(val, sizeof val, "< %s >", act_names[map[w->idx]]);
                } else if (w->kind == ROW_PROFILE) {
                    snprintf(label, sizeof label, "Settings for");
                    snprintf(val, sizeof val, "< %s >", profile_on ? "This game" : "All games");
                } else if (w->kind == ROW_BRIGHT) {
                    snprintf(label, sizeof label, "Brightness");
                    snprintf(val, sizeof val, "< %d >", bright);
                } else if (w->kind == ROW_LISTS) {
                    snprintf(label, sizeof label, "Game lists");
                    snprintf(val, sizeof val, "< %s >", list_names[app_lists]);
                } else if (w->kind == ROW_FX) {
                    snprintf(label, sizeof label, "Menu effects");
                    snprintf(val, sizeof val, "< %s >", app_fx ? "On" : "Off");
                } else if (w->kind == ROW_PAD) {
                    snprintf(label, sizeof label, "USB controller");
                    snprintf(val, sizeof val, "%s", usbin_dinput_pad() >= 0 ? "Set up" : "none");
                } else {
                    snprintf(label, sizeof label, "Restore defaults");
                    val[0] = 0;
                }
                text(16, y, label, c);
                text_right(SCR_W - 10, y, val, c);
            }
            present(0, SCR_H);
            dirty = 0;
        }
        ui_end();
    }
    if (changed) {
        settings_save();
        options_changed = 1;
        logf_("settings changed\n");
    }
    return 0;
}

/* ------------------------------------------------------------------ the picture */
static volatile int game_frame, in_core;  /* for a crash report */
static volatile unsigned vid_w, vid_h;
static int pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;
static int screen_clear = 1;                /* clear the borders before the next picture */
static int drawn_frames, drawn_total, drawn_all, fps_shown = -1;
static double blit_s;                       /* time spent putting the picture on the screen */
static double blit_all;                     /* the same, the whole run (the benchmark) */

#define B_(p) (((p) & 0x1f) << 3)
#define G_(p) (((p) >> 3) & 0xfc)
#define R_(p) (((p) >> 8) & 0xf8)

/* four RGB565 pixels -> twelve bytes B,G,R,... -> three words */
static inline void put4(uint32_t *o, uint32_t p0, uint32_t p1, uint32_t p2, uint32_t p3)
{
    o[0] = B_(p0) | G_(p0) << 8 | R_(p0) << 16 | B_(p1) << 24;
    o[1] = G_(p1) | R_(p1) << 8 | B_(p2) << 16 | G_(p2) << 24;
    o[2] = R_(p2) | B_(p3) << 8 | G_(p3) << 16 | R_(p3) << 24;
}

/* one RGB565 pixel -> its three screen bytes B,G,R in the low 24 bits */
static inline uint32_t unp(uint32_t p) { return B_(p) | G_(p) << 8 | R_(p) << 16; }
/* the average of two such pixels (or two packed words), byte by byte */
#define AVG8(a, b) (((((a) ^ (b)) & 0xfefefefeu) >> 1) + ((a) & (b)))
/* four unpacked pixels -> twelve bytes -> three words */
static inline void pack4(uint32_t *o, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    o[0] = a | b << 24;
    o[1] = b >> 8 | c << 16;
    o[2] = c >> 16 | d << 8;
}

/* 240 pixels -> 320: each 3 become 4, the doubled one sharp or blended */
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

/* where the game's picture is (video_refresh): its left column, its last row + 1 */
static int pic_left, pic_bottom = SCR_H, osd_w, osd_wipe;
static void draw_overlays(void)
{
    on_screen();
    if (set[S_FPS] && fps_shown >= 0) {
        char t[16];
        snprintf(t, sizeof t, "%d fps", fps_shown);
        fill(0, 0, 6 * 7 + 4, 12, 0);
        small(2, 0, t, 0x78b946);
    }
    if (osd_frames > 0) {
        osd_w = (int)strlen(osd) * 6 + 4;
        fill(0, SCR_H - 12, osd_w, 12, 0);
        if (--osd_frames > 0) small(2, SCR_H - 12, osd, C_TEXT);
        /* screen sync: the other two pictures still have it in the border
           (the game's picture covers the rest each frame): a message stayed
           there, flickering, with a 1:1 SNES picture (rows 232-239 are
           border; the user, 2026-12-14) */
        else if (sync_on) osd_wipe = 2;
    } else if (osd_wipe > 0) {
        int top = pic_bottom > SCR_H - 12 ? pic_bottom : SCR_H - 12;
        if (top < SCR_H) fill(0, top, osd_w, SCR_H - top, 0);
        if (pic_left > 0) fill(0, SCR_H - 12, osd_w < pic_left ? osd_w : pic_left, 12, 0);
        osd_wipe--;
    }
    on_ui();
}

/* 256 pixels -> 320 (the SNES, Full): each 4 become 5, the doubled one sharp or
   blended; the same pixels row_any makes, without its table */
static void row_5_4(const uint16_t *s, uint32_t *o, int smooth)
{
    for (int x = 0; x < 256; x += 16, s += 16, o += 15) {
        uint32_t t[20];
        for (int k = 0; k < 4; k++) {
            uint32_t a = unp(s[4 * k]), b = unp(s[4 * k + 1]);
            t[5 * k] = a;
            t[5 * k + 1] = smooth ? AVG8(a, b) : a;
            t[5 * k + 2] = b;
            t[5 * k + 3] = unp(s[4 * k + 2]);
            t[5 * k + 4] = unp(s[4 * k + 3]);
        }
        for (int k = 0; k < 5; k++) pack4(o + 3 * k, t[4 * k], t[4 * k + 1], t[4 * k + 2], t[4 * k + 3]);
    }
}

/* any width -> ow, by a table: each output pixel takes the source pixel under it;
   one that repeats the pixel before it is sharp, or blended with the next. Growing,
   each source pixel is made into screen bytes once. */
static void row_any(const uint16_t *s, uint32_t *o, int smooth, int w, int ow)
{
    static int tw = -1, tow = -1;
    static uint16_t xs[SCR_W];
    static uint8_t dup[SCR_W];
    static uint32_t t[SCR_W];
    if (w != tw || ow != tow) {
        for (int x = 0; x < ow; x++) {
            xs[x] = (uint16_t)(x * w / ow);
            dup[x] = x > 0 && xs[x] == xs[x - 1] && xs[x] + 1 < w;
        }
        tw = w, tow = ow;
    }
    if (w <= ow) {                          /* growing: each source pixel made once */
        static uint32_t u[SCR_W];
        for (int x = 0; x < w; x++) u[x] = unp(s[x]);
        if (smooth)
            for (int x = 0; x < ow; x++) t[x] = dup[x] ? AVG8(u[xs[x]], u[xs[x] + 1]) : u[xs[x]];
        else
            for (int x = 0; x < ow; x++) t[x] = u[xs[x]];
    } else if (smooth)
        for (int x = 0; x < ow; x++) t[x] = dup[x] ? AVG8(unp(s[xs[x]]), unp(s[xs[x] + 1])) : unp(s[xs[x]]);
    else
        for (int x = 0; x < ow; x++) t[x] = unp(s[xs[x]]);
    for (int x = 0; x < ow; x += 4, o += 3) pack4(o, t[x], t[x + 1], t[x + 2], t[x + 3]);
}

/* ---- the same for the 16-bit screen: RGB565 in and out, no conversion */
/* the average of two RGB565 pixels, or two pairs in a word (the low bit of each
   field is dropped: within 1 step of 32 or 64 of the exact average) */
#define AVG16(a, b) (((((a) ^ (b)) & 0xf7def7deu) >> 1) + ((a) & (b)))

static void row16_4_3(const uint16_t *s, uint16_t *o, int smooth)
{
    if (smooth)
        for (int x = 0; x < 240; x += 3, s += 3, o += 4)
            o[0] = s[0], o[1] = (uint16_t)AVG16(s[0], s[1]), o[2] = s[1], o[3] = s[2];
    else
        for (int x = 0; x < 240; x += 3, s += 3, o += 4) o[0] = o[1] = s[0], o[2] = s[1], o[3] = s[2];
}

static void row16_5_4(const uint16_t *s, uint16_t *o, int smooth)
{
    for (int x = 0; x < 256; x += 4, s += 4, o += 5)
        o[0] = s[0], o[1] = smooth ? (uint16_t)AVG16(s[0], s[1]) : s[0], o[2] = s[1], o[3] = s[2], o[4] = s[3];
}

static void row16_any(const uint16_t *s, uint16_t *o, int smooth, int w, int ow)
{
    static int tw = -1, tow = -1;
    static uint16_t xs[SCR_W];
    static uint8_t dup[SCR_W];
    if (w != tw || ow != tow) {
        for (int x = 0; x < ow; x++) {
            xs[x] = (uint16_t)(x * w / ow);
            dup[x] = x > 0 && xs[x] == xs[x - 1] && xs[x] + 1 < w;
        }
        tw = w, tow = ow;
    }
    if (smooth)
        for (int x = 0; x < ow; x++) o[x] = dup[x] ? (uint16_t)AVG16(s[xs[x]], s[xs[x] + 1]) : s[xs[x]];
    else
        for (int x = 0; x < ow; x++) o[x] = s[xs[x]];
}

/* the picture on the 16-bit screen: rows copied as they are (1:1), or made in a
   cached row and copied (scaled), the vertical blend two pixels a word */
static void video_refresh16(const void *data, unsigned w, unsigned h, size_t pitch, int ow, int oh, int x0, int y0)
{
    if (ow == (int)w && oh == (int)h) {
        /* Through a cached buffer, a block of rows at a time: first read them
           (the core's picture, mostly cache misses), then write them to the
           screen in one stream. Straight from the core's picture to the screen
           the reads and the screen's writes alternate, and the ARM926 did that
           badly: musl's memcpy was 36% of Super Metroid's time, up to 7 ms a
           frame for 114 KB (device log, 2026-12-13). 4 KB a block, so the block
           and the rows it came from fit in half the 16 KB data cache.
           RETRO_DIRECT16=1: the straight copy (the speed test compares). */
        static uint32_t bounce[1024];
        static int direct = -1;
        if (direct < 0) direct = atoi(env_or("RETRO_DIRECT16", "0")) != 0;
        size_t rowb = (size_t)(w & ~3u) * 2;
        uint8_t *dst = fb + y0 * fb_stride + x0 * 2;
        const uint8_t *src = data;
        if (direct || rowb > sizeof bounce) {
            for (unsigned y = 0; y < h; y++) memcpy(dst + y * fb_stride, src + y * pitch, rowb);
            return;
        }
        unsigned per = (unsigned)(sizeof bounce / rowb);
        for (unsigned y = 0; y < h; y += per) {
            unsigned n = h - y < per ? h - y : per;
            for (unsigned i = 0; i < n; i++) memcpy((uint8_t *)bounce + i * rowb, src + (y + i) * pitch, rowb);
            for (unsigned i = 0; i < n; i++) memcpy(dst + (y + i) * fb_stride, (uint8_t *)bounce + i * rowb, rowb);
        }
        return;
    }
    static uint32_t ra[SCR_W / 2], rb[SCR_W / 2], mixw[SCR_W / 2];
    uint32_t *cur = ra, *nxt = rb;
    int prev = -1, nxt_sy = -1, words = ow / 2, smooth = set[S_SMOOTH];
    int gba = w == 240 && ow == SCR_W, snes = w == 256 && ow == SCR_W;
#define MAKE_ROW16(sy_, buf) do { \
        const uint16_t *s_ = (const uint16_t *)((const uint8_t *)data + (sy_) * pitch); \
        if (gba) row16_4_3(s_, (uint16_t *)(buf), smooth); \
        else if (snes) row16_5_4(s_, (uint16_t *)(buf), smooth); \
        else row16_any(s_, (uint16_t *)(buf), smooth, (int)w, ow); \
    } while (0)
    for (int y = 0; y < oh; y++) {
        int sy = y * (int)h / oh;
        const uint32_t *out = cur;
        if (sy != prev) {
            if (sy == nxt_sy) {
                uint32_t *t = cur;
                cur = nxt, nxt = t, nxt_sy = -1;
            } else {
                MAKE_ROW16(sy, cur);
            }
            out = cur;
        } else if (smooth && sy + 1 < (int)h) {
            if (nxt_sy != sy + 1) {
                MAKE_ROW16(sy + 1, nxt);
                nxt_sy = sy + 1;
            }
            for (int i = 0; i < words; i++) mixw[i] = AVG16(cur[i], nxt[i]);
            out = mixw;
        }
        memcpy(fb + (y0 + y) * fb_stride + x0 * 2, out, (size_t)ow * 2);
        prev = sy;
    }
#undef MAKE_ROW16
}

/* The last picture the core drew, for a screenshot from the menu. Both cores
   draw into a buffer of their own that stays put (gpSP's gba_screen_pixels,
   Snes9x's GFX.Screen), and nothing runs the core while the menu is open. */
static const void *shot_data;
static unsigned shot_w, shot_h;
static size_t shot_pitch;

/* where a core picture of w x h goes on the screen (video_refresh's own sums) */
void retro_screen_rect(int w, int h, int *x0, int *y0, int *ow, int *oh)
{
    int a, b;
    core_screen(w, h, set[S_SCALE], &a, &b);
    if (a > SCR_W) a = SCR_W;
    if (b > SCR_H) b = SCR_H;
    a &= ~3;
    if (x0) *x0 = ((SCR_W - a) / 2) & ~3;
    if (y0) *y0 = (SCR_H - b) / 2;
    *ow = a, *oh = b;
}

static void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
    static unsigned last_w, last_h;
    static int last_ow;
    vid_w = w, vid_h = h;
    if (!data) return;                      /* a skipped frame */
    if (pixel_format != RETRO_PIXEL_FORMAT_RGB565 || w > 1024 || h > 512 || w < 4) return;
    uint32_t da = retro_direct_addr;
    uint8_t *dp = retro_direct_ptr;
    retro_direct_addr = 0, retro_direct_ptr = NULL;
    if (da && dp) {                         /* GL's picture, placed already (direct display) */
        drawn_frames++, drawn_total++, drawn_all++;
        int ow, oh;
        retro_screen_rect((int)w, (int)h, &pic_left, NULL, &ow, &oh);
        pic_bottom = (SCR_H - oh) / 2 + oh;
        if (!mlc_regs) {                    /* tests: out of its tiles into the framebuffer */
            static uint16_t row[SCR_W];
            static uint32_t row3[SCR_W * 3 / 4];
            for (int y = 0; y < SCR_H; y++) {
                for (int tx = 0; tx < SCR_W / 32; tx++)
                    memcpy(row + tx * 32, dp + (y >> 5) * 131072 + (y & 31) * 64 + tx * 2048, 64);
                if (fb_bpp == 2) { memcpy(fb + y * fb_stride, row, sizeof row); continue; }
                for (int x = 0; x < SCR_W; x += 4) put4(row3 + x * 3 / 4, row[x], row[x + 1], row[x + 2], row[x + 3]);
                memcpy(fb + y * fb_stride, row3, sizeof row3);
            }
            shot_data = fb, shot_w = SCR_W, shot_h = SCR_H, shot_pitch = (size_t)fb_stride;
            draw_overlays();
            return;
        }
        shot_data = dp, shot_w = SCR_W, shot_h = SCR_H, shot_pitch = 4096;
        uint8_t *keep = fb;
        int keep_stride = fb_stride;
        fb = dp, fb_stride = 4096;          /* the FPS and messages written into the picture itself */
        draw_overlays();
        fb = keep, fb_stride = keep_stride;
        screen_clear = 1;                   /* ours are stale by the next picture of our own */
        if (sync_on) direct_next = da, direct_next_ptr = dp;
        else lay_show(da, dp, 4096);
        return;
    }
    if (!sync_on && (lay_shown_ptr || lay_pend_ptr)) {   /* back from a direct picture */
        lay_show(fb_phys0, NULL, SCR_W * 2);
        screen_clear = 1;
    }
    shot_data = data, shot_w = w, shot_h = h, shot_pitch = pitch;
    double t0 = now_s();
    drawn_frames++, drawn_total++, drawn_all++;
    {   /* tests: RETRO_DRAW_COST_MS makes drawn frames that much slower (frameskip) */
        static double extra = -1;
        if (extra < 0) extra = atof(env_or("RETRO_DRAW_COST_MS", "0")) / 1e3;
        if (extra > 0) for (double until = now_s() + extra; now_s() < until;) {}
    }
    if (pic_hash_on) {
        uint32_t ph = 2166136261u;
        for (unsigned y = 0; y < h; y++) ph = fnv(ph, (const uint8_t *)data + y * pitch, w * 2);
        pic_hash = ph;
    }
    int ow, oh;
    core_screen((int)w, (int)h, set[S_SCALE], &ow, &oh);
    if (ow > SCR_W) ow = SCR_W;
    if (oh > SCR_H) oh = SCR_H;
    ow &= ~3;
    if (w != last_w || h != last_h || ow != last_ow) screen_clear = 1;
    last_w = w, last_h = h, last_ow = ow;
    if (screen_clear) {
        if (sync_on) sync_clear();
        else memset(fb, 0, (size_t)SCR_H * fb_stride);
        screen_clear = 0;
    }
    int x0 = ((SCR_W - ow) / 2) & ~3, y0 = (SCR_H - oh) / 2;
    pic_left = x0, pic_bottom = y0 + oh;
    if (fb_bpp == 2) {
        video_refresh16(data, w, h, pitch, ow, oh, x0, y0);
    } else if (ow == (int)w && oh == (int)h) {
        /* Converted into a cached row, then copied: the Caanoo's framebuffer
           takes a memcpy's bursts about twice as fast as scattered stores
           (screen test: 2.5 ms against 5.0 for an SNES picture). */
        static uint32_t row1[SCR_W * 3 / 4];
        for (unsigned y = 0; y < h; y++) {
            const uint16_t *s = (const uint16_t *)((const uint8_t *)data + y * pitch);
            uint32_t *o = row1;
            for (unsigned x = 0; x + 4 <= w; x += 4, s += 4, o += 3) put4(o, s[0], s[1], s[2], s[3]);
            memcpy(fb + (y0 + y) * fb_stride + x0 * 3, row1, (size_t)(w & ~3u) * 3);
        }
    } else {
        /* Each source row is made into screen bytes once (240 -> 320, the GBA, and
           256 -> 320, the SNES, have their own quick rows). An output row that
           repeats a source row is the same bytes again, or with smoothing the
           average of its row and the next, byte by byte: a few instructions a
           pixel, not a second conversion (GBA Fit with smoothing: 25% less work,
           cachegrind 2026-12-13). */
        static uint32_t ra[SCR_W * 3 / 4], rb[SCR_W * 3 / 4], mixw[SCR_W * 3 / 4];
        uint32_t *cur = ra, *nxt = rb;
        int prev = -1, nxt_sy = -1, words = ow * 3 / 4, smooth = set[S_SMOOTH];
        int gba = w == 240 && ow == SCR_W, snes = w == 256 && ow == SCR_W;
#define MAKE_ROW(sy_, buf) do { \
            const uint16_t *s_ = (const uint16_t *)((const uint8_t *)data + (sy_) * pitch); \
            if (gba) row_4_3(s_, buf, smooth); \
            else if (snes) row_5_4(s_, buf, smooth); \
            else row_any(s_, buf, smooth, (int)w, ow); \
        } while (0)
        for (int y = 0; y < oh; y++) {
            int sy = y * (int)h / oh;
            const uint32_t *out = cur;
            if (sy != prev) {
                if (sy == nxt_sy) {         /* made already, for the blend above it */
                    uint32_t *t = cur;
                    cur = nxt, nxt = t, nxt_sy = -1;
                } else {
                    MAKE_ROW(sy, cur);
                }
                out = cur;
            } else if (smooth && sy + 1 < (int)h) {
                if (nxt_sy != sy + 1) {
                    MAKE_ROW(sy + 1, nxt);
                    nxt_sy = sy + 1;
                }
                for (int i = 0; i < words; i++) mixw[i] = AVG8(cur[i], nxt[i]);
                out = mixw;
            }
            memcpy(fb + (y0 + y) * fb_stride + x0 * 3, out, (size_t)ow * 3);
            prev = sy;
        }
#undef MAKE_ROW
    }
    draw_overlays();
    blit_s += now_s() - t0;
    blit_all += now_s() - t0;
}

/* ------------------------------------------------------------------ the core */
static struct retro_vfs_interface vfs;
static struct retro_system_av_info av;
static retro_audio_buffer_status_callback_t audio_status_cb;
/* frameskip for a core that asks whether to draw (GET_AUDIO_VIDEO_ENABLE) instead
   of being told the sound's state: QuickNES. av_asked: it asked; av_skip: not this
   frame's picture */
static int av_asked, av_skip;
static uint32_t held_at_start;              /* buttons still held from a menu: ignored until let go */

static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    static const char *const names[] = {"debug", "info", "warn", "error"};
    if (level == RETRO_LOG_DEBUG) return;
    fprintf(stderr, "[core %s] ", names[level & 3]);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static bool environment(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = bios_dir;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
#ifdef CORE_EXTS
        /* a folder game (Cave Story): its own folder in saves/<system>/, so two
           games (the original and a mod) don't share their save files */
        if (CORE_EXTS[0] == '/' && game_base[0]) {
            mkdir(game_base, 0755);
            *(const char **)data = game_base;
            return true;
        }
#endif
        *(const char **)data = save_dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        int f = *(const enum retro_pixel_format *)data;
        if (f != RETRO_PIXEL_FORMAT_RGB565) return false;
        pixel_format = f;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        v->value = option(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = options_changed;
        options_changed = 0;
        return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
        /* bit 0 the picture, bit 1 the sound: a core told by audio_status_cb skips
           for itself, and always hears "draw" */
        av_asked = 1;
        if (data) *(int *)data = av_skip && !audio_status_cb ? 2 : 3;
        return true;
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK: {
        const struct retro_audio_buffer_status_callback *c = data;
        audio_status_cb = c ? c->callback : NULL;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
        return true;
    case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
        struct retro_vfs_interface_info *vi = data;
        if (vi->required_interface_version > 2) return false;
        vi->iface = &vfs;
        vi->required_interface_version = 2;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
        av = *(const struct retro_system_av_info *)data;
        logf_("core changed its timing: %.3f fps, %.0f Hz\n", av.timing.fps, av.timing.sample_rate);
        rs_set(av.timing.sample_rate, out_rate);
        return true;
    default:
        return core_environment(cmd, data);
    }
}

/* ------------------------------------------------------------------ loading, with a bar
 * gpSP reads the game through the frontend's file functions when it offers them
 * (libretro VFS, version 2), so the frontend sees every read of the ROM and can
 * draw how far it has got. Reads are split into 256 KB pieces for a smooth bar. */
struct retro_vfs_file_handle {
    FILE *f;
    char *path;
    int bar;                                /* the game being loaded: drawn as it's read */
};
static const char *loading_path;            /* set while retro_load_game runs */
static int64_t load_total, load_done;
static int load_shown = -1;

static void loading_screen(const char *rom)
{
    const char *base = strrchr(rom, '/');
    char name[64];
    snprintf(name, sizeof name, "%s", base ? base + 1 : rom);
    char *dot = strrchr(name, '.');
    if (dot && !is_dir(rom)) *dot = 0;
    if (strlen(name) > 36) strcpy(name + 33, "...");
    ui_frame("Loading", NULL, "");
    text(SCR_W / 2 - (int)strlen(name) * FONT16_W / 2, 84, name, C_TEXT);
    fill(28, 112, SCR_W - 56, 20, C_BAR);
    fill(30, 114, SCR_W - 60, 16, C_BG);
    present(0, SCR_H);
    load_done = 0, load_total = 0, load_shown = -1;
}

static void loading_bar(void)
{
    if (load_total <= 0) return;
    int64_t done = load_done < load_total ? load_done : load_total;
    int w = (int)((SCR_W - 64) * done / load_total);
    if (w == load_shown) return;
    load_shown = w;
    on_ui();
    fill(32, 116, w, 12, C_HEAD);
    char t[40];
    snprintf(t, sizeof t, "%.1f of %.1f MB", done / 1048576.0, load_total / 1048576.0);
    fill(0, 140, SCR_W, 16, C_BG);
    text(SCR_W / 2 - (int)strlen(t) * FONT16_W / 2, 140, t, C_DIM);
    present(112, 44);
}

/* a core's own loading (Doom's soundfont): the bar from done of total bytes;
   total 0 ends it, the bar empty again for the game */
static void __attribute__((unused)) load_progress(long done, long total)
{
    load_done = done, load_total = total;
    if (total > 0) { loading_bar(); return; }
    load_shown = -1;
    on_ui();
    fill(30, 114, SCR_W - 60, 16, C_BG);
    fill(0, 140, SCR_W, 16, C_BG);
    present(112, 44);
}

static const char *vfs_get_path(struct retro_vfs_file_handle *h) { return h->path; }

static struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints)
{
    (void)hints;
    const char *m = "rb";
    if (mode == RETRO_VFS_FILE_ACCESS_WRITE) m = "wb";
    else if (mode == RETRO_VFS_FILE_ACCESS_READ_WRITE) m = "w+b";
    else if (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) m = "r+b";
    FILE *f = fopen(path, m);
    if (!f) return NULL;
    struct retro_vfs_file_handle *h = calloc(1, sizeof *h);
    h->f = f;
    h->path = strdup(path);
    if (loading_path && mode == RETRO_VFS_FILE_ACCESS_READ && !strcmp(path, loading_path)) {
        struct stat st;
        h->bar = 1;
        if (fstat(fileno(f), &st) == 0) load_total = st.st_size;
    }
    return h;
}

static int vfs_close(struct retro_vfs_file_handle *h)
{
    int r = fclose(h->f);
    free(h->path);
    free(h);
    return r == 0 ? 0 : -1;
}

static int64_t vfs_size(struct retro_vfs_file_handle *h)
{
    struct stat st;
    fflush(h->f);
    return fstat(fileno(h->f), &st) == 0 ? st.st_size : -1;
}

static int64_t vfs_tell(struct retro_vfs_file_handle *h) { return ftello(h->f); }

static int64_t vfs_seek(struct retro_vfs_file_handle *h, int64_t offset, int whence)
{
    return fseeko(h->f, offset, whence == RETRO_VFS_SEEK_POSITION_END ? SEEK_END
                  : whence == RETRO_VFS_SEEK_POSITION_CURRENT ? SEEK_CUR : SEEK_SET) == 0 ? ftello(h->f) : -1;
}

static int64_t vfs_read(struct retro_vfs_file_handle *h, void *s, uint64_t len)
{
    if (!h->bar || !loading_path) return (int64_t)fread(s, 1, len, h->f);
    uint64_t got = 0;
    while (got < len) {
        size_t want = len - got > 262144 ? 262144 : (size_t)(len - got);
        size_t n = fread((char *)s + got, 1, want, h->f);
        got += n;
        load_done += n;
        loading_bar();
        if (n < want) break;
    }
    return (int64_t)got;
}

static int64_t vfs_write(struct retro_vfs_file_handle *h, const void *s, uint64_t len)
{
    return (int64_t)fwrite(s, 1, len, h->f);
}

static int vfs_flush(struct retro_vfs_file_handle *h) { return fflush(h->f) == 0 ? 0 : -1; }
static int vfs_remove(const char *path) { return remove(path) == 0 ? 0 : -1; }
static int vfs_rename(const char *a, const char *b) { return rename(a, b) == 0 ? 0 : -1; }

static int64_t vfs_truncate(struct retro_vfs_file_handle *h, int64_t len)
{
    fflush(h->f);
    return ftruncate(fileno(h->f), len) == 0 ? 0 : -1;
}

static struct retro_vfs_interface vfs = {
    vfs_get_path, vfs_open, vfs_close, vfs_size, vfs_tell, vfs_seek, vfs_read, vfs_write,
    vfs_flush, vfs_remove, vfs_rename, vfs_truncate,
};

static void *read_with_bar(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    struct stat st;
    if (!f) return NULL;
    if (fstat(fileno(f), &st) != 0 || st.st_size <= 0) { fclose(f); return NULL; }
    uint8_t *d = malloc((size_t)st.st_size);
    if (!d) { fclose(f); return NULL; }
    load_total = st.st_size;
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        size_t want = (size_t)st.st_size - got > 262144 ? 262144 : (size_t)st.st_size - got;
        size_t n = fread(d + got, 1, want, f);
        got += n;
        load_done += n;
        loading_bar();
        if (n < want) break;
    }
    fclose(f);
    if (got != (size_t)st.st_size) { free(d); return NULL; }
    *size = got;
    return d;
}

static void input_poll_cb(void) {}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)index;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
    uint32_t k = keys & ~held_at_start, m = 0;
    for (int i = 0; i < NBTN; i++)
        if ((k & btn_bits[i]) && act_retro[map[i]] >= 0) m |= 1u << act_retro[map[i]];
    if (k & K_UP) m |= 1 << RETRO_DEVICE_ID_JOYPAD_UP;
    if (k & K_DOWN) m |= 1 << RETRO_DEVICE_ID_JOYPAD_DOWN;
    if (k & K_LEFT) m |= 1 << RETRO_DEVICE_ID_JOYPAD_LEFT;
    if (k & K_RIGHT) m |= 1 << RETRO_DEVICE_ID_JOYPAD_RIGHT;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)m;
    return id < 16 ? (m >> id) & 1 : 0;
}

/* ------------------------------------------------------------------ saves */
static void game_name(const char *rom)
{
    const char *base = strrchr(rom, '/');
    base = base ? base + 1 : rom;
    snprintf(game_base, sizeof game_base, "%s/%s", save_dir, base);
    char *dot = strrchr(game_base, '.');
    if (dot && dot > strrchr(game_base, '/') && !is_dir(rom)) *dot = 0;
}

static int write_file_(const char *path, const void *p, size_t n);

static int write_file(const char *path, const void *p, size_t n)
{
    slow_begin();                           /* the write and sync are slow */
    int r = write_file_(path, p, n);
    slow_end();
    return r;
}

static int write_file_(const char *path, const void *p, size_t n)
{
    char tmp[1000];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { logf_("can't write %s: %s\n", tmp, strerror(errno)); return -1; }
    size_t put = fwrite(p, 1, n, f);
    if (fclose(f) != 0 || put != n) { logf_("writing %s failed\n", tmp); unlink(tmp); return -1; }
    rename(tmp, path);
    sync();
    return 0;
}

static void srm_load(void)
{
    char path[640];
    snprintf(path, sizeof path, "%s.srm", game_base);
    size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    void *p = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    FILE *f = fopen(path, "rb");
    if (!n || !p || !f) { if (f) fclose(f); return; }
    size_t got = fread(p, 1, n, f);
    fclose(f);
    logf_("loaded %zu bytes of save from %s\n", got, path);
}

static void srm_save(void)
{
    char path[640];
    snprintf(path, sizeof path, "%s.srm", game_base);
    size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    const uint8_t *p = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (!n || !p) return;
    size_t used = 0;                        /* don't write a save for a game that never saved */
    for (size_t i = 0; i < n; i++) if (p[i] != 0xff && p[i] != 0) { used = 1; break; }
    struct stat st;
    if (!used && stat(path, &st) != 0) return;
    if (write_file(path, p, n) == 0) logf_("saved %zu bytes to %s\n", n, path);
}

static void state_path(char *out, size_t size, int slot) { snprintf(out, size, "%.600s.st%d", game_base, slot); }

static int state_exists(int slot)
{
    char path[640];
    struct stat st;
    state_path(path, sizeof path, slot);
    return stat(path, &st) == 0;
}

/* "Slot 2: saved 12-12 14:03" or "Slot 2: empty" */
static void slot_info(int slot, char *out, size_t size)
{
    char path[640];
    struct stat st;
    state_path(path, sizeof path, slot);
    if (stat(path, &st) != 0) { snprintf(out, size, "Slot %d: empty", slot); return; }
    struct tm tm;
    time_t t = st.st_mtime;
    localtime_r(&t, &tm);
    snprintf(out, size, "Slot %d: saved %02d-%02d %02d:%02d", slot, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

static int state_save(int slot)
{
    size_t n = retro_serialize_size();
    void *p = malloc(n);
    int ok = p && retro_serialize(p, n);
    char path[640];
    state_path(path, sizeof path, slot);
    if (ok) ok = write_file(path, p, n) == 0;
    free(p);
    logf_("state %d %s\n", slot, ok ? "saved" : "NOT saved");
    return ok;
}

static int state_load(int slot)
{
    size_t n = retro_serialize_size();
    void *p = malloc(n);
    char path[640];
    state_path(path, sizeof path, slot);
    slow_begin();
    FILE *f = fopen(path, "rb");
    int ok = p && f && fread(p, 1, n, f) == n;
    if (f) fclose(f);
    slow_end();
    if (ok) state_hash = fnv(2166136261u, p, n);
    if (ok) ok = retro_unserialize(p, n);
    if (ok) core_started();
    free(p);
    logf_("state %d %s\n", slot, ok ? "loaded" : "NOT loaded");
    return ok;
}

#include "photos.h"                         /* the viewer, tiles, the menu effect */

/* ------------------------------------------------------------------ screenshots
 * PNG, 8-bit RGB, stored (uncompressed) deflate blocks: no zlib needed, and the
 * Caanoo's photo viewer reads it. photo/<game> 001.png, the first number free. */
static uint32_t crc_tab[256];

static uint32_t png_crc(uint32_t c, const uint8_t *p, size_t n)
{
    if (!crc_tab[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1;
            crc_tab[i] = v;
        }
    c = ~c;
    while (n--) c = crc_tab[(c ^ *p++) & 0xff] ^ (c >> 8);
    return ~c;
}

static uint8_t *put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
    return p + 4;
}

static uint8_t *png_chunk(uint8_t *p, const char *type, const uint8_t *data, uint32_t n)
{
    p = put32(p, n);
    memcpy(p, type, 4);
    if (n) memmove(p + 4, data, n);
    uint32_t c = png_crc(0, p, 4 + n);
    return put32(p + 4 + n, c);
}

/* an RGB565 picture -> a PNG in memory; returns its size, 0 if out of memory */
static size_t png_make(const void *src, unsigned w, unsigned h, size_t pitch, uint8_t **out)
{
    size_t row = (size_t)w * 3 + 1, raw_n = row * h, blocks = (raw_n + 65534) / 65535;
    size_t idat_n = 2 + raw_n + blocks * 5 + 4;
    size_t total = 8 + (12 + 13) + (12 + idat_n) + 12;
    uint8_t *raw = malloc(raw_n), *png = malloc(total);
    if (!raw || !png) { free(raw), free(png); return 0; }
    for (unsigned y = 0; y < h; y++) {
        const uint16_t *s = (const uint16_t *)((const uint8_t *)src + y * pitch);
        uint8_t *d = raw + y * row;
        *d++ = 0;                               /* filter: none */
        for (unsigned x = 0; x < w; x++) {
            unsigned c = s[x], r = c >> 11, g = (c >> 5) & 63, b = c & 31;
            *d++ = (uint8_t)(r << 3 | r >> 2), *d++ = (uint8_t)(g << 2 | g >> 4), *d++ = (uint8_t)(b << 3 | b >> 2);
        }
    }
    uint8_t *p = png;
    memcpy(p, "\x89PNG\r\n\x1a\n", 8), p += 8;
    uint8_t ihdr[13];
    put32(ihdr, w), put32(ihdr + 4, h);
    ihdr[8] = 8, ihdr[9] = 2, ihdr[10] = ihdr[11] = ihdr[12] = 0;   /* 8-bit RGB */
    p = png_chunk(p, "IHDR", ihdr, 13);
    /* IDAT built in place after its length and type */
    uint8_t *z = p + 8, *zp = z;
    *zp++ = 0x78, *zp++ = 0x01;                 /* zlib: deflate, no dictionary */
    uint32_t a = 1, b = 0;
    for (size_t off = 0; off < raw_n;) {
        size_t n = raw_n - off > 65535 ? 65535 : raw_n - off;
        *zp++ = off + n == raw_n;               /* last block? stored */
        *zp++ = (uint8_t)n, *zp++ = (uint8_t)(n >> 8), *zp++ = (uint8_t)~n, *zp++ = (uint8_t)(~n >> 8);
        memcpy(zp, raw + off, n);
        for (size_t i = 0; i < n; i++) a = (a + zp[i]) % 65521, b = (b + a) % 65521;
        zp += n, off += n;
    }
    zp = put32(zp, b << 16 | a);
    p = png_chunk(p, "IDAT", z, (uint32_t)(zp - z));
    p = png_chunk(p, "IEND", NULL, 0);
    free(raw);
    *out = png;
    return (size_t)(p - png);
}

/* returns the number used, 0 if it failed */
static int screenshot(void)
{
    if (!shot_data) return 0;
    uint8_t *png;
    size_t n = png_make(shot_data, shot_w, shot_h, shot_pitch, &png);
    if (!n) return 0;
    mkdir(photo_dir, 0755);
    const char *name = strrchr(game_base, '/');
    name = name ? name + 1 : game_base;
    char path[960];                         /* photo_dir + a game_base name: never cut short */
    int num = 0;
    for (int i = 1; i < 1000 && !num; i++) {
        snprintf(path, sizeof path, "%s/%s %03d.png", photo_dir, name, i);
        if (access(path, F_OK) != 0) num = i;
    }
    if (num && write_file(path, png, n) != 0) num = 0;
    if (num) logf_("screenshot: %s (%ux%u)\n", path, shot_w, shot_h);
    if (num) tile_from_shot(shot_data, shot_w, shot_h, shot_pitch);   /* the grid game lists' picture */
    {   /* the PS1's GPU renderer: what the next pictures are drawn from, into the log */
        extern int ps1gl_trace_req __attribute__((weak));
        if (&ps1gl_trace_req) ps1gl_trace_req = 2;
    }
    free(png);
    return num;
}

/* one recording as a WAV in logs/; its loudest sample and how many are at full
   scale (clipping) to the log. 0 if it failed */
static int rec_save(const struct rec *r, double rate, int num, const char *what)
{
    size_t n = r->full ? r->cap : r->pos;
    if (!r->buf || !n) return 0;
    uint8_t *f = malloc(44 + n * 4);
    if (!f) return 0;
    uint32_t data = (uint32_t)(n * 4), hz = (uint32_t)(rate + 0.5);
    uint32_t hdr[11] = {0x46464952, 36 + data, 0x45564157, 0x20746d66, 16, 0x00020001, hz, hz * 4, 0x00100004,
                        0x61746164, data};
    memcpy(f, hdr, 44);                     /* RIFF, little-endian like the CPU */
    size_t first = r->full ? r->cap - r->pos : 0;   /* oldest first */
    memcpy(f + 44, r->buf + 2 * (r->full ? r->pos : 0), first * 4);
    memcpy(f + 44 + first * 4, r->buf, (n - first) * 4);
    int peak = 0;
    size_t full = 0;
    const int16_t *s = (const int16_t *)(f + 44);
    for (size_t i = 0; i < n * 2; i++) {
        int v = s[i] < 0 ? -s[i] : s[i];
        if (v > peak) peak = v;
        if (v >= 32767) full++;
    }
    char path[96];
    snprintf(path, sizeof path, "logs/sound_%s_%03d_%s.wav", CORE_SYS, num, what);
    int ok = write_file(path, f, 44 + n * 4) == 0;
    free(f);
    if (ok) logf_("sound saved: %s, %.1f s at %u Hz; loudest %d of 32767, %zu samples at full scale\n",
                  path, (double)n / rate, (unsigned)hz, peak, full);
    return ok;
}

/* ------------------------------------------------------------------ the game menu (HOME) */
enum { GO_RESUME, GO_LIST, GO_QUIT, GO_END, GO_RESTART };
static int slot = 1;

static void hold_bar(double held)           /* "hold HOME to quit", filling up */
{
    if (held < 0.25) return;
    double f = held > 1 ? 1 : held;
    fill(60, 200, 200, 16, 0);
    fill(60, 200, (int)(200 * f), 16, C_BAR);
    text(SCR_W / 2 - 8 * 8, 200, "Quitting...", 0xffffff);
}

/* the settings as the game began: Reset game compares the "Next start" ones */
static int set_started[S_N];
static int next_start_changed(void)
{
    for (int i = 0; i < S_N; i++)
        if (set[i] != set_started[i] && strstr(settings_def[i].help, "Next start")) {
            logf_("reset: %s changed (Next start)\n", settings_def[i].label);
            return 1;
        }
    return 0;
}

static int photos_count(void)               /* this game's screenshots */
{
    const char *base = strrchr(game_base, '/');
    char prefix[610];
    snprintf(prefix, sizeof prefix, "%s ", base ? base + 1 : game_base);
    Photo *l = NULL;
    int n = photos_scan(prefix, &l);
    photos_free(l, n);
    return n;
}

static int game_menu_in(void);
static int game_menu(void)                  /* it comes on, and goes, as an old TV's picture (photos.h) */
{
    fx_grab();
    fx_pending = app_fx;
    int go = game_menu_in();
    if (go == GO_RESUME && !fx_pending) fx_close();
    fx_pending = 0;
    return go;
}

static int game_menu_in(void)
{
    /* Save sound last: the tests count rows to the others */
    enum { M_RESUME, M_SAVE, M_LOAD, M_SHOT, M_PHOTOS, M_SETTINGS, M_RESET, M_LIST, M_QUIT, M_SOUND, M_N };
    static const char *const items[M_N] = {"Resume", "Save state", "Load state", "Screenshot", "Photos", "Settings",
                                           "Reset game", "Game list", "Quit", "Save sound"};
    int n_photos = photos_count();
    /* the paused game, darkened, behind the menu */
    for (int y = 0; y < SCR_H; y++) {
        const uint8_t *s = fb + y * fb_stride;
        uint8_t *d = ui_bg + y * SCR_W * 3;
        if (fb_bpp == 2)
            for (int i = 0; i < SCR_W; i++, s += 2, d += 3) {
                unsigned v = s[0] | s[1] << 8;
                d[0] = (uint8_t)(((v & 0x1f) << 3) / 3), d[1] = (uint8_t)(((v >> 3) & 0xfc) / 3),
                d[2] = (uint8_t)(((v >> 8) & 0xf8) / 3);
            }
        else
            for (int i = 0; i < SCR_W * 3; i++) d[i] = s[i] / 3;
    }
    /* HOME: the press that opened the menu is let go and the menu stays; a new
       tap resumes; held 1 s (either press) quits */
    int sel = 0, dirty = 1, home_state = (keys & K_HOME) ? 1 : 0, confirm = 0;
    char status[48] = "";
    int status_ok = 0;                      /* the status line is good news */
    ui_next = now_s();
    for (;;) {
        if (!ui_begin()) return GO_END;
        double held = home_held();
        if (held >= 1.0) return GO_QUIT;
        if (released & K_HOME) {
            if (home_state == 2) return GO_RESUME;
            home_state = 0;
        }
        if (pressed & K_HOME) home_state = 2;
        /* asking "overwrite?" or "load?": B goes ahead, anything else cancels */
        if (confirm && ((pressed & (K_Y | K_A | K_X)) || (repeat & K_DIRS))) {
            confirm = 0, dirty = 1;
            ui_end();
            continue;
        }
        if (pressed & K_Y) return GO_RESUME;
        if (repeat & K_DOWN) sel = (sel + 1) % M_N, dirty = 1, status[0] = 0;
        if (repeat & K_UP) sel = (sel + M_N - 1) % M_N, dirty = 1, status[0] = 0;
        if ((sel == M_SAVE || sel == M_LOAD) && (repeat & (K_LEFT | K_RIGHT))) {
            slot = (slot + ((repeat & K_RIGHT) ? 0 : 2)) % 4 + 1;
            dirty = 1, status[0] = 0;
        }
        if ((pressed & K_B) && (sel == M_SAVE || sel == M_LOAD) && !retro_serialize_size()) {
            /* a core without states (NXEngine: Cave Story saves at its own save points) */
            snprintf(status, sizeof status, "No states here: use the game's saves");
            status_ok = 0, dirty = 1;
            ui_end();
            continue;
        }
        if (pressed & K_B) {
            /* a state that's there is only replaced, or loaded over the game, on a second B */
            if ((sel == M_SAVE || sel == M_LOAD) && state_exists(slot) && confirm != sel) {
                confirm = sel, dirty = 1;
                ui_end();
                continue;
            }
            confirm = 0;
            switch (sel) {
            case M_RESUME: return GO_RESUME;
            case M_SAVE:
                on_ui(), text(SCR_W / 2 - 5 * 8, 200, "Saving...", 0xffffff), present(200, 16);
                if (state_save(slot)) {
                    snprintf(osd, sizeof osd, "State %d saved", slot);
                    osd_frames = 120;
                    return GO_RESUME;
                }
                snprintf(status, sizeof status, "Could not save state %d", slot);
                break;
            case M_LOAD:
                if (!state_exists(slot)) { snprintf(status, sizeof status, "Slot %d is empty", slot); break; }
                if (state_load(slot)) {
                    snprintf(osd, sizeof osd, "State %d loaded", slot);
                    osd_frames = 120;
                    return GO_RESUME;
                }
                snprintf(status, sizeof status, "Could not load state %d", slot);
                break;
            case M_SHOT: {
                on_ui(), text(SCR_W / 2 - 5 * 8, 200, "Saving...", 0xffffff), present(200, 16);
                int num = screenshot();
                if (num) snprintf(status, sizeof status, "Saved in photo/ as number %03d", num), status_ok = 1;
                else snprintf(status, sizeof status, "Could not save the screenshot"), status_ok = 0;
                n_photos = photos_count();
                dirty = 1;
                break;
            }
            case M_PHOTOS:                  /* this game's screenshots: where was that dungeon? */
                slide_next = 1;
                if (photo_viewer() < 0) return GO_END;
                slide_next = -1;
                n_photos = photos_count();
                break;
            case M_SOUND: {                 /* the last 10 s, for finding crunchy sound */
                on_ui(), text(SCR_W / 2 - 5 * 8, 200, "Saving...", 0xffffff), present(200, 16);
                /* numbered: a second save mustn't replace the one that caught it (device, 2026-12-14) */
                mkdir("logs", 0755);
                int num = 0;
                char p[96];
                for (int i = 1; i < 1000 && !num; i++) {
                    snprintf(p, sizeof p, "logs/sound_%s_%03d_core.wav", CORE_SYS, i);
                    if (access(p, F_OK) != 0) num = i;
                }
                int ok = num && rec_save(&rec_core, av.timing.sample_rate, num, "core") &&
                         rec_save(&rec_out, OUT_RATE, num, "out");
                if (ok) snprintf(status, sizeof status, "The last 10 s: logs/sound_*_%03d_*", num), status_ok = 1;
                else snprintf(status, sizeof status, "Could not save the sound"), status_ok = 0;
                dirty = 1;
                break;
            }
            case M_SETTINGS:
                slide_next = 1;
                if (settings_menu() < 0) return GO_END;
                slide_next = -1;
                core_started();
                break;
            case M_RESET:
#ifdef CORE_RESET_RESTARTS
                /* the core's own reset isn't a fresh start (PrBoom's is Doom's End
                   Game): the whole program again, on the same game */
                return GO_RESTART;
#else
                /* a "Next start" setting changed since the game began (CPU speed,
                   speed hacks...): the whole program again, so it takes hold
                   (the user, 2026-12-14) */
                if (next_start_changed()) return GO_RESTART;
                retro_reset();
                core_started();
                return GO_RESUME;
#endif
            case M_LIST: return GO_LIST;
            case M_QUIT: return GO_QUIT;
            }
            dirty = 1;
        }
        if (dirty || held >= 0.25) {
            on_ui();
            memcpy(ui_buf, ui_bg, sizeof ui_buf);
            /* rows 16 apart since Photos (17 before): it still ends at the hold bar */
            int x = 50, w = 220, y0 = 4, hgt = 8 + 16 * M_N + 32;
            fill(x, y0, w, hgt, C_BG);
            fill(x, y0, w, 1, C_BAR), fill(x, y0 + hgt - 1, w, 1, C_BAR);
            for (int i = 0; i < M_N; i++) {
                int y = y0 + 6 + i * 16;
                if (i == sel) fill(x + 2, y - 1, w - 4, 16, C_BAR);
                uint32_t c = i == sel ? 0xffffff : C_TEXT;
                text(x + 10, y, items[i], c);
                char t[16];
                if (i == M_SAVE || i == M_LOAD) {
                    snprintf(t, sizeof t, "<%d>", slot);
                    text_right(x + w - 8, y, t, i == M_LOAD && !state_exists(slot) ? C_DIM : c);
                }
                if (i == M_PHOTOS && n_photos) snprintf(t, sizeof t, "%d", n_photos), text_right(x + w - 8, y, t, C_DIM);
            }
            /* line 1: a question, a problem, or the slot's date; line 2: the keys */
            char info[48] = "";
            uint32_t ic = C_TEXT;
            if (confirm) {
                snprintf(info, sizeof info, confirm == M_SAVE ? "Replace state %d? B yes, Y no" : "Load state %d? B yes, Y no", slot);
                ic = C_WARN;
            } else if (status[0]) {
                snprintf(info, sizeof info, "%s", status);
                ic = status_ok ? C_TEXT : C_WARN;
            } else if (sel == M_SAVE || sel == M_LOAD) {
                slot_info(slot, info, sizeof info);
            } else if (sel == M_PHOTOS) {
                snprintf(info, sizeof info, n_photos ? "This game's screenshots" : "No screenshots of this game yet");
            }
            int ly = y0 + 8 + 16 * M_N + 3;
            small(x + 8, ly, info, ic);
            small(x + 8, ly + 13, "B ok  Y back  hold HOME quit", C_DIM);
            hold_bar(held);
            fx_box(x, y0, w, hgt);
            fx_present();
            dirty = 0;
        }
        ui_end();
    }
}

/* ------------------------------------------------------------------ the game list */
/* a game that is a folder (Cave Story: Doukutsu.exe and its data/): "exts" is
   "/" and the file that makes a folder a game. The folder is the game: its name
   in the lists, saves/<system>/<folder>, favorites; the core gets the file */
static int folder_game(const char *dir, const char *name, const char *exts)
{
    if (exts[0] != '/') return 0;
    char p[1100];
    snprintf(p, sizeof p, "%.600s/%.255s/%.200s", dir, name, exts + 1);
    return access(p, R_OK) == 0;
}

static int has_ext(const char *name, const char *exts)
{
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    char want[16], list[64];
    snprintf(want, sizeof want, "|%s|", dot + 1);
    snprintf(list, sizeof list, "|%s|", exts);
    for (char *p = want; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    return strstr(list, want) != NULL;
}

/* not a game of its own: a disc's track file (PS1). A .bin with a .cue of the same
   name beside it, and "(Track N)" .bin files. */
static int list_skip(const char *dir, const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot || strcasecmp(dot, ".bin")) return 0;
    if (strcasestr(name, "(Track ")) return 1;
    char p[700];
    snprintf(p, sizeof p, "%s/%.*s.cue", dir, (int)(dot - name), name);
    return access(p, F_OK) == 0;
}

static int list_back;                       /* Y on the game list: back to the systems */

/* ------------------------------------------------------------------ favorites
 * favorites.cfg in the app folder, shared by every system: one game a line,
 * "<system>/<file name>" (the file in roms/<system>/). X on a game list stars a
 * game (first in its list); the system list's Favorites row lists them all. */
static char **favs;
static int nfavs, favs_loaded;

static void favs_load(void)
{
    if (favs_loaded) return;
    favs_loaded = 1;
    char path[700], line[400];
    snprintf(path, sizeof path, "%s/favorites.cfg", conf_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strchr(line, '/')) continue;
        char **nf = realloc(favs, (nfavs + 1) * sizeof *favs);
        if (!nf) break;
        favs = nf;
        if ((favs[nfavs] = strdup(line))) nfavs++;
    }
    fclose(f);
}

static void favs_save(void)
{
    char path[700], tmp[720];
    snprintf(path, sizeof path, "%s/favorites.cfg", conf_dir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { logf_("can't write %s: %s\n", tmp, strerror(errno)); return; }
    for (int i = 0; i < nfavs; i++) fprintf(f, "%s\n", favs[i]);
    if (fclose(f) == 0) rename(tmp, path);
    sync();
}

static int fav_find(const char *sys, const char *name)
{
    favs_load();
    size_t n = strlen(sys);
    for (int i = 0; i < nfavs; i++)
        if (!strncmp(favs[i], sys, n) && favs[i][n] == '/' && !strcmp(favs[i] + n + 1, name)) return i;
    return -1;
}

static int fav_toggle(const char *sys, const char *name)   /* 1: now a favorite */
{
    int i = fav_find(sys, name);
    if (i >= 0) {
        free(favs[i]);
        memmove(favs + i, favs + i + 1, (size_t)(nfavs - i - 1) * sizeof *favs);
        nfavs--;
    } else {
        char **nf = realloc(favs, (nfavs + 1) * sizeof *favs);
        if (!nf) return 0;
        favs = nf;
        size_t len = strlen(sys) + strlen(name) + 2;
        if (!(favs[nfavs] = malloc(len))) return 0;
        snprintf(favs[nfavs++], len, "%s/%s", sys, name);
    }
    favs_save();
    logf_("%s %s/%s\n", i >= 0 ? "not a favorite:" : "favorite:", sys, name);
    return i < 0;
}

#define C_STAR 0xeecb2e
#define C_UNSTAR 0x9fb88a                  /* a star taken out: its outline */
static void star(int x, int y, uint32_t rgb)   /* a favorite's mark, 11x11; C_UNSTAR: hollow */
{
    static const char *const g[11] = {".....#.....", ".....#.....", "....###....", "....###....",
        "###########", ".#########.", "..#######..", "...#####...", "..###.###..", "..##...##..", ".#.......#."};
#define STAR_AT(r, c) ((r) >= 0 && (r) < 11 && (c) >= 0 && (c) < 11 && g[r][c] == '#')
    for (int r = 0; r < 11; r++)
        for (int c = 0; c < 11; c++)
            if (g[r][c] == '#' && (rgb != C_UNSTAR || !STAR_AT(r - 1, c) || !STAR_AT(r + 1, c) ||
                                   !STAR_AT(r, c - 1) || !STAR_AT(r, c + 1)))
                fill(x + c, y + r, 1, 1, rgb);
#undef STAR_AT
}

static int cmp_fav_first(const void *a, const void *b)   /* this system's game list */
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int fx = fav_find(CORE_SYS, x) >= 0, fy = fav_find(CORE_SYS, y) >= 0;
    return fx != fy ? fy - fx : strcasecmp(x, y);
}

#include "grid.h"                           /* the game lists as pictures */

/* returns a malloc'd path, or NULL to quit (or go back: list_back) */
static char *pick_rom(const char *dir, const char *exts)
{
    char **names = NULL;
    int n = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)))
            if (e->d_name[0] != '.' && (folder_game(dir, e->d_name, exts) ||
                                        (has_ext(e->d_name, exts) && !list_skip(dir, e->d_name)))) {
                names = realloc(names, (n + 1) * sizeof *names);
                names[n++] = strdup(e->d_name);
            }
        closedir(d);
    }
    if (n) qsort(names, n, sizeof *names, cmp_fav_first);   /* favorites first */
    const int rows = 11, list_x0 = 8, list_x1 = SCR_W - 24;  /* the star at the right */
    int sel = 0, top = 0, dirty = 1, tick = 0;
    for (int i = 0; i < n; i++) if (!strcmp(names[i], last_game)) sel = i;
    char *chosen = NULL;
    ui_next = now_s();
    const GridLook *lk = app_lists != LIST_NAMES ? &grid_looks[app_lists] : NULL;
    if (lk) top = sel - sel % lk->cols - (sel / lk->cols >= lk->rows ? (lk->rows - 1) * lk->cols : 0);
    for (;;) {
        if (!ui_begin()) break;
        int old = sel;
        if (lk) grid_move(lk, n, &sel, &top);
        else {
            if (repeat & K_DOWN) sel++;
            if (repeat & K_UP) sel--;
            if (repeat & K_L) sel -= rows;   /* held: it keeps paging */
            if (repeat & K_R) sel += rows;
        }
        if (sel > n - 1) sel = n - 1;
        if (sel < 0) sel = 0;
        if (sel != old) dirty = 1, tick = 0;
        if (pressed & K_HOME) break;
        if (pressed & K_Y) { list_back = 1; slide_save(); break; }   /* the systems slide back over this */
        if (pressed & K_H1) {
            slide_next = 1;                 /* Settings slides in, the list back */
            if (settings_menu() < 0) break;
            slide_next = -1;
            lk = app_lists != LIST_NAMES ? &grid_looks[app_lists] : NULL;   /* Game lists may have changed */
            top = lk ? sel - sel % lk->cols : sel < rows ? 0 : sel - rows + 1;
            dirty = 1;
        }
        if (n && (pressed & K_X)) {         /* a favorite or not: it moves, the choice follows */
            char *was = names[sel];
            fav_toggle(CORE_SYS, was);
            qsort(names, n, sizeof *names, cmp_fav_first);
            for (int i = 0; i < n; i++) if (names[i] == was) sel = i;
            if (lk) top = sel < top || sel >= top + lk->cols * lk->rows ? sel - sel % lk->cols : top;
            else {
                if (sel < top) top = sel;
                if (sel >= top + rows) top = sel - rows + 1;
            }
            dirty = 1, tick = 0;
        }
        if (n && (pressed & (K_B | K_A | K_H2))) {
            size_t len = strlen(dir) + strlen(names[sel]) + 2;
            chosen = malloc(len);
            snprintf(chosen, len, "%s/%s", dir, names[sel]);
            snprintf(last_game, sizeof last_game, "%s", names[sel]);
            break;
        }
        if (lk) {                           /* the grid: drawn whole when it changes */
            if (dirty) {
                ui_frame(CORE_TITLE, NULL, "B start  X favorite  Y systems  I settings");
                if (!n) {
                    text(8, 40, "No games yet.", C_TEXT);
                    text(8, 60, CORE_ROMS_LINE1, C_TEXT);
                    text(8, 78, CORE_ROMS_LINE2, C_TEXT);
                } else {
                    GridItem *it = malloc((size_t)n * sizeof *it);
                    for (int i = 0; it && i < n; i++) it[i] = (GridItem){CORE_SYS, names[i], fav_find(CORE_SYS, names[i]) >= 0};
                    if (it) grid_draw(lk, it, n, sel, top, NULL);
                    free(it);
                }
                present(0, SCR_H);
                dirty = 0;
            }
            ui_end();
            continue;
        }
        if (sel < top) top = sel, dirty = 1;
        if (sel >= top + rows) top = sel - rows + 1, dirty = 1;
        /* a name too long for its row scrolls: wait 1 s, scroll, wait 1 s, back */
        int sel_y = 28 + (sel - top) * 17, scroll = 0, ticking = 0;
        if (n) {
            int over = (int)strlen(names[sel]) * FONT16_W - (list_x1 - list_x0);
            if (over > 0) {
                ticking = 1;
                int t = tick % (over + 120);
                scroll = t < 60 ? 0 : t < 60 + over ? t - 60 : over;
                tick++;
            }
        }
        if (dirty) {
            ui_frame(CORE_TITLE, NULL, "B start  X favorite  Y systems  I settings");
            if (!n) {
                text(8, 40, "No games yet.", C_TEXT);
                text(8, 60, CORE_ROMS_LINE1, C_TEXT);
                text(8, 78, CORE_ROMS_LINE2, C_TEXT);
            }
            for (int i = 0; i < rows && top + i < n; i++) {
                text_f(1, list_x0, 28 + i * 17, names[top + i], C_TEXT, list_x0, list_x1);
                if (fav_find(CORE_SYS, names[top + i]) >= 0) star(SCR_W - 20, 28 + i * 17 + 2, C_STAR);
            }
            if (n) {
                char where[32];
                snprintf(where, sizeof where, "%d/%d", sel + 1, n);
                small(SCR_W - 8 - (int)strlen(where) * 6, 217, where, C_DIM);
            }
        }
        if (n && (dirty || ticking)) {
            on_ui();
            fill(4, sel_y - 1, SCR_W - 8, 17, C_BAR);
            text_f(1, list_x0 - scroll, sel_y, names[sel], 0xffffff, list_x0, list_x1);
            if (fav_find(CORE_SYS, names[sel]) >= 0) star(SCR_W - 20, sel_y + 2, C_STAR);
        }
        if (dirty) present(0, SCR_H);
        else if (ticking) present(sel_y - 1, 17);
        dirty = 0;
        ui_end();
    }
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
    return chosen;
}

/* ------------------------------------------------------------------ the system list
 * BENCO Emulators (game/emu/emu.gpe) runs any of its programs with
 * --systems FILE first: the list of systems whose program is in the app folder,
 * each with its number of games, and Favorites when there are any. The choice
 * ("gba", "snes"; or a favorite: its system, then its path, on two lines) goes
 * to FILE; nothing there means quit. The script then runs <system>.bin (with
 * --favorite PATH for a favorite), which exits with EXIT_SYSTEMS for Y on its
 * game list, EXIT_FAVORITES for "Game list" in a game started from Favorites. */
enum { EXIT_SYSTEMS = 3, EXIT_FAVORITES = 4 };   /* 4: "Game list" in a game from Favorites */
/* in the list's order: by name, A to Z, ignoring case (the user's request,
   2026-12-13; Favorites stays first). tests/test_systems.sh checks it */
static const struct { const char *id, *name, *exts; } systems[] = {
    {"cave", "Cave Story", "/Doukutsu.exe"},                     /* core_cave.h's CORE_EXTS: folders */
    {"doom", "Doom", "wad"},                                     /* core_doom.h's CORE_EXTS */
    {"gba", "Game Boy Advance", "gba|bin|agb|gbz|u1"},           /* gpSP's */
    {"gb", "Game Boy and Color", "gb|gbc|dmg"},                  /* Gambatte's */
    {"md", "Genesis", "md|gen|smd|bin"},
    {"sms", "Master System", "sms|gg|sg"},                       /* core_sega.h's CORE_EXTS */
    {"nes", "NES", "fds|nes|unf|unif"},                        /* FCEUmm's valid_extensions */
    {"ps1", "PlayStation", "bin|cue|img|mdf|pbp|toc|cbn|m3u|chd|iso|exe"},   /* PCSX ReARMed's */
    {"snes", "Super Nintendo", "smc|fig|sfc|gd3|gd7|dx2|bsx|swc"},   /* Snes9x 2002's */
};
#define N_SYSTEMS ((int)(sizeof systems / sizeof *systems))

static int count_games(const char *dir, const char *exts)
{
    int n = 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.' && (folder_game(dir, e->d_name, exts) ||
                                    (has_ext(e->d_name, exts) && !list_skip(dir, e->d_name)))) n++;
    closedir(d);
    return n;
}

/* the favorites list: games of every system. 1: one chosen (its system and
   path in sys/path), 0: Y (back to the systems), -1: HOME */
static int pick_favorite(char *sys, size_t sys_n, char *path, size_t path_n, char *last, size_t last_n)
{
    typedef struct { int sys; const char *name; } Fav;
    Fav *list = malloc((nfavs ? nfavs : 1) * sizeof *list);
    int n = 0;
    for (int i = 0; list && i < nfavs; i++) {
        const char *slash = strchr(favs[i], '/');
        for (int k = 0; k < N_SYSTEMS; k++) {
            char p[700];
            if (strlen(systems[k].id) != (size_t)(slash - favs[i]) || strncmp(favs[i], systems[k].id, slash - favs[i])) continue;
            snprintf(p, sizeof p, "%s/bin/%s.bin", app_dir, systems[k].id);
            if (access(p, X_OK) != 0) break;
            snprintf(p, sizeof p, "%s/roms/%s/%s", root_dir, systems[k].id, slash + 1);
            if (access(p, F_OK) == 0) list[n].sys = k, list[n++].name = strdup(slash + 1);
            break;
        }
    }
    for (int i = 1; i < n; i++)             /* by name (insertion sort: a short list) */
        for (int j = i; j > 0 && strcasecmp(list[j - 1].name, list[j].name) > 0; j--) {
            Fav t = list[j]; list[j] = list[j - 1]; list[j - 1] = t;
        }
    int sel = 0, top = 0, dirty = 1, tick = 0, result = -1;
    const int rows = 11, list_x0 = 8, list_x1 = SCR_W - 62;
    for (int i = 0; i < n; i++) {
        char key[300];
        snprintf(key, sizeof key, "%s/%s", systems[list[i].sys].id, list[i].name);
        if (!strcmp(key, last)) sel = i;
    }
    const GridLook *lk = app_lists != LIST_NAMES ? &grid_looks[app_lists] : NULL;
    if (lk) top = sel - sel % lk->cols - (sel / lk->cols >= lk->rows ? (lk->rows - 1) * lk->cols : 0);
    ui_next = now_s();
    for (;;) {
        if (!ui_begin()) break;
        int old = sel;
        if (lk) grid_move(lk, n, &sel, &top);
        else {
            if (repeat & K_DOWN) sel++;
            if (repeat & K_UP) sel--;
            if (repeat & K_L) sel -= rows;   /* held: it keeps paging */
            if (repeat & K_R) sel += rows;
        }
        if (sel > n - 1) sel = n - 1;
        if (sel < 0) sel = 0;
        if (sel != old) dirty = 1, tick = 0;
        if (pressed & K_HOME) break;
        if (pressed & K_Y) { result = 0; break; }
        if (n && (pressed & K_X)) fav_toggle(systems[list[sel].sys].id, list[sel].name), dirty = 1;   /* shown till you leave */
        if (n && (pressed & (K_B | K_A | K_H2))) {
            const char *id = systems[list[sel].sys].id;
            snprintf(sys, sys_n, "%s", id);
            snprintf(path, path_n, "%s/roms/%s/%s", root_dir, id, list[sel].name);
            snprintf(last, last_n, "%s/%s", id, list[sel].name);
            result = 1;
            break;
        }
        if (lk) {
            if (dirty) {
                ui_frame("Favorites", NULL, "B start  X favorite  Y systems  HOME quit");
                if (!n) {
                    text(8, 40, "No favorites yet.", C_TEXT);
                    text(8, 60, "X on a game in a game list", C_TEXT);
                    text(8, 78, "makes it one.", C_TEXT);
                } else {
                    GridItem *it = malloc((size_t)n * sizeof *it);
                    for (int i = 0; it && i < n; i++)
                        it[i] = (GridItem){systems[list[i].sys].id, list[i].name, fav_find(systems[list[i].sys].id, list[i].name) >= 0 ? 1 : 2};
                    if (it) grid_draw(lk, it, n, sel, top, systems[list[sel].sys].name);
                    free(it);
                }
                present(0, SCR_H);
                dirty = 0;
            }
            ui_end();
            continue;
        }
        if (sel < top) top = sel, dirty = 1;
        if (sel >= top + rows) top = sel - rows + 1, dirty = 1;
        int sel_y = 28 + (sel - top) * 17, scroll = 0, ticking = 0;
        if (n) {                            /* a long name scrolls, as in the game list */
            int over = (int)strlen(list[sel].name) * FONT16_W - (list_x1 - list_x0);
            if (over > 0) {
                ticking = 1;
                int t = tick % (over + 120);
                scroll = t < 60 ? 0 : t < 60 + over ? t - 60 : over;
                tick++;
            }
        }
        for (int pass = 0; pass < 2; pass++) {   /* 0: every row (when dirty); 1: the chosen one */
            if (pass == 0 && !dirty) continue;
            if (pass == 1 && !(n && (dirty || ticking))) continue;
            if (pass == 0) {
                ui_frame("Favorites", NULL, "B start  X favorite  Y systems  HOME quit");
                if (!n) {
                    text(8, 40, "No favorites yet.", C_TEXT);
                    text(8, 60, "X on a game in a game list", C_TEXT);
                    text(8, 78, "makes it one.", C_TEXT);
                }
                if (n) {
                    char where[32];
                    snprintf(where, sizeof where, "%d/%d", sel + 1, n);
                    small(SCR_W - 8 - (int)strlen(where) * 6, 217, where, C_DIM);
                }
            } else on_ui();
            for (int i = pass ? sel - top : 0; i < (pass ? sel - top + 1 : rows) && top + i < n; i++) {
                int k = top + i, y = 28 + i * 17, on = k == sel;
                char tag[8];
                snprintf(tag, sizeof tag, "%s", systems[list[k].sys].id);
                for (char *c = tag; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
                if (on) fill(4, y - 1, SCR_W - 8, 17, C_BAR);
                text_f(1, list_x0 - (on ? scroll : 0), y, list[k].name, on ? 0xffffff : C_TEXT, list_x0, list_x1);
                small(SCR_W - 24 - (int)strlen(tag) * 6, y + 3, tag, on ? 0xffffff : C_DIM);
                star(SCR_W - 20, y + 2, fav_find(systems[list[k].sys].id, list[k].name) >= 0 ? C_STAR : C_UNSTAR);
            }
        }
        if (dirty) present(0, SCR_H);
        else if (ticking) present(sel_y - 1, 17);
        dirty = 0;
        ui_end();
    }
    for (int i = 0; i < n; i++) free((char *)list[i].name);
    free(list);
    return result;
}

static int favs_present(void)               /* favorites whose system and game are here */
{
    int n = 0;
    favs_load();
    for (int i = 0; i < nfavs; i++) {
        const char *slash = strchr(favs[i], '/');
        char p[700];
        snprintf(p, sizeof p, "%s/bin/%.*s.bin", app_dir, (int)(slash - favs[i]), favs[i]);
        if (access(p, X_OK) != 0) continue;
        snprintf(p, sizeof p, "%s/roms/%s", root_dir, favs[i]);
        if (access(p, F_OK) == 0) n++;
    }
    return n;
}

/* the system list; with open_favs (emu.gpe, after "Game list" in a game started
   from Favorites) it opens the favorites list straight away */
static int pick_system(const char *out, int open_favs)
{
    int ids[N_SYSTEMS + 1], games[N_SYSTEMS + 1], n = 0, sel = 0;
    char path[700], last[32] = "", lastfav[300] = "", line[400];
    snprintf(path, sizeof path, "%s/systems.cfg", conf_dir);
    FILE *f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "last=", 5)) snprintf(last, sizeof last, "%.31s", line + 5);
            if (!strncmp(line, "fav=", 4)) snprintf(lastfav, sizeof lastfav, "%.299s", line + 4);
        }
        fclose(f);
    }
    int nfav = favs_present();
    if (nfav) {                             /* Favorites: the first row */
        games[n] = nfav;
        if (!strcmp(last, "favorites")) sel = n;
        ids[n++] = -1;
    }
    for (int i = 0; i < N_SYSTEMS; i++) {
        snprintf(path, sizeof path, "%s/bin/%s.bin", app_dir, systems[i].id);
        if (access(path, X_OK) != 0) continue;
        snprintf(path, sizeof path, "%s/roms/%s", root_dir, systems[i].id);
        games[n] = count_games(path, systems[i].exts);
        if (!strcmp(systems[i].id, last)) sel = n;
        ids[n++] = i;
    }
    int dirty = 1, chosen = -2, top = 0;
    enum { SYS_ROWS = 7 };                  /* rows of 26 px between the title and the footer */
    char fsys[16] = "", fpath[700] = "";
    ui_next = now_s();
    for (;;) {
        if (open_favs) {
            open_favs = 0;
            int r = pick_favorite(fsys, sizeof fsys, fpath, sizeof fpath, lastfav, sizeof lastfav);
            if (r > 0) { chosen = -1; break; }
            if (r < 0) break;
            slide_next = -1;
            int k = nfav ? 1 : 0;           /* back: the favorites may have changed */
            nfav = favs_present();
            if (nfav && !k) {
                memmove(ids + 1, ids, n * sizeof *ids), memmove(games + 1, games, n * sizeof *games);
                ids[0] = -1, n++, sel++;
            } else if (!nfav && k) {
                memmove(ids, ids + 1, (n - 1) * sizeof *ids), memmove(games, games + 1, (n - 1) * sizeof *games);
                n--, sel = sel ? sel - 1 : 0;
            }
            if (nfav) games[0] = nfav;
            pressed = 0, dirty = 1;
            ui_next = now_s();
        }
        if (!ui_begin()) break;
        if (pressed & K_HOME) break;
        if ((repeat & K_DOWN) && sel < n - 1) sel++, dirty = 1;
        if ((repeat & K_UP) && sel > 0) sel--, dirty = 1;
        if (n && ids[sel] >= 0 && (pressed & (K_B | K_A | K_H2))) { chosen = ids[sel]; break; }
        if (n && ids[sel] < 0 && (pressed & (K_B | K_A | K_H2))) {
            logf_("favorites\n");
            open_favs = 1, slide_next = 1;   /* Favorites slides in, the systems back */
            ui_end();
            continue;
        }
        if (dirty) {
            ui_frame("BENCO Emulators", NULL, "B choose  HOME quit");
            if (!n) text(8, 40, "No emulators in this folder.", C_WARN);
            if (sel < top) top = sel;       /* more systems than rows: the list follows the bar */
            if (sel >= top + SYS_ROWS) top = sel - SYS_ROWS + 1;
            if (top > n - SYS_ROWS) top = n > SYS_ROWS ? n - SYS_ROWS : 0;
            for (int i = top; i < n && i < top + SYS_ROWS; i++) {
                int y = 36 + (i - top) * 26;
                if (i == sel) fill(4, y - 4, SCR_W - 8, 24, C_BAR);
                uint32_t c = i == sel ? 0xffffff : C_TEXT;
                if (ids[i] < 0) star(12, y + 2, C_STAR), text(28, y, "Favorites", c);
                else text(12, y, systems[ids[i]].name, c);
                char t[24];
                snprintf(t, sizeof t, games[i] == 1 ? "1 game" : "%d games", games[i]);
                small(SCR_W - 12 - (int)strlen(t) * 6, y + 5, t, i == sel ? 0xffffff : C_DIM);
            }
            char where[80];
            if (n && ids[sel] < 0) snprintf(where, sizeof where, "X on a game in its list makes it a favorite");
            else snprintf(where, sizeof where, "Games go in roms/%s/ on the SD card", n ? systems[ids[sel]].id : "...");
            small(8, 217, where, C_TEXT);
            if (n > SYS_ROWS) {             /* where in the list, as the favorites show it */
                char at[24];
                snprintf(at, sizeof at, "%d/%d", sel + 1, n);
                small(SCR_W - 8 - (int)strlen(at) * 6, 217, at, C_DIM);
            }
            present(0, SCR_H);
            dirty = 0;
        }
        ui_end();
    }
    if (chosen == -2) { logf_("no system chosen\n"); return 0; }
    const char *id = chosen >= 0 ? systems[chosen].id : fsys;
    logf_("system: %s%s%s\n", id, chosen < 0 ? ", favorite " : "", chosen < 0 ? fpath : "");
    char cfg[400];
    int len = snprintf(cfg, sizeof cfg, lastfav[0] ? "last=%s\nfav=%s\n" : "last=%s\n",
                       chosen >= 0 ? id : "favorites", lastfav);
    snprintf(path, sizeof path, "%s/systems.cfg", conf_dir);
    write_file_(path, cfg, (size_t)len);
    if (chosen >= 0) slide_save();          /* its game list slides in over this */
    char outl[800];
    len = snprintf(outl, sizeof outl, chosen >= 0 ? "%s\n" : "%s\n%s\n", id, fpath);
    if (write_file_(out, outl, (size_t)len) != 0) return 1;
    return 0;
}

/* ------------------------------------------------------------------ main */
#if defined(CORE_LIST_BIN) || defined(CORE_FALLBACK)
/* a program beside this one (argv[0]'s folder): the NES's two cores */
static void sibling(char *out, size_t n, const char *argv0, const char *name)
{
    const char *slash = strrchr(argv0, '/');
    snprintf(out, n, "%.*s%s", slash ? (int)(slash - argv0 + 1) : 0, argv0, name);
}
#endif

static void back_to_list(char **argv)
{
    char f[16];
    snprintf(f, sizeof f, "%d", frame);
    setenv("RETRO_FRAME0", f, 1);           /* tests: the frame count goes on */
    fflush(NULL);
    fb16_off();                             /* the next program sets it up again */
    PGO_DUMP();
#ifdef CORE_LIST_BIN
    {   /* FCEUmm, given a game by QuickNES: the list is QuickNES's */
        char p[512];
        sibling(p, sizeof p, argv[0], CORE_LIST_BIN);
        execv(p, (char *[]){p, NULL});
        logf_("could not start %s: %s\n", p, strerror(errno));
    }
#endif
    execv(argv[0], (char *[]){argv[0], NULL});
    execv("/proc/self/exe", (char *[]){argv[0], NULL});
    logf_("could not restart for the game list: %s\n", strerror(errno));
}

/* Reset game: this program again on the same game (exec: the same process, so
   emu.gpe's log and exit code carry on), from Favorites or not */
static void restart_game(char **argv, const char *rom, int from_fav)
{
    logf_("reset: starting %s again\n", rom);
    char f[16];
    snprintf(f, sizeof f, "%d", frame);
    setenv("RETRO_FRAME0", f, 1);           /* tests: the frame count goes on */
    fflush(NULL);
    fb16_off();
    PGO_DUMP();
    if (from_fav) execv(argv[0], (char *[]){argv[0], "--favorite", (char *)rom, NULL});
    else execv(argv[0], (char *[]){argv[0], (char *)rom, NULL});
    logf_("could not restart: %s\n", strerror(errno));
}

#ifdef CORE_FALLBACK
/* the game to the other core's program, in this one's place (exec: the same
   process, so emu.gpe gets its exit code): started from Favorites or not */
static void fallback(char **argv, const char *rom, int from_fav)
{
    char p[512];
    sibling(p, sizeof p, argv[0], CORE_FALLBACK);
    logf_("%s: for %s\n", CORE_FALLBACK, rom);
    char f[16];
    snprintf(f, sizeof f, "%d", frame);
    setenv("RETRO_FRAME0", f, 1);           /* tests: the frame count goes on */
    fflush(NULL);
    fb16_off();
    PGO_DUMP();
    if (from_fav) execv(p, (char *[]){p, "--favorite", (char *)rom, NULL});
    else execv(p, (char *[]){p, (char *)rom, NULL});
    logf_("could not start %s: %s\n", p, strerror(errno));
}
#endif

/* ------------------------------------------------------------------ crashes
 * A crash logs where it happened (pc, lr, registers, and words on the stack that
 * point into the program's code: likely return addresses), then stops the sound
 * (no noise) and exits. The addresses match the unstripped copy the build keeps
 * (cores/build/<name>.elf): arm-none-eabi-addr2line -f -e <elf> <address>. */
extern char __executable_start[], etext[];

/* ------------------------------------------------------------------ CPU clock
 * The Caanoo's CPU clock (PLL0 of the Pollux chip), set as PocketSNES 7.2.0 sets it
 * (its "Cpu Speed", disassembled 2026-12-12): PLL0 = PDIV 20, MDIV = MHz * 20 / 27
 * (a 27 MHz crystal), SDIV 0, at 0xC000F004; then bit 15 of 0xC000F07C applies it
 * and clears when done. The register's first value is put back when the program
 * ends, crashes, or restarts for the game list. Tests (RETRO_FB) never touch it. */
/* 740 added 2026-12-13 (780 crashed and rebooted the user's Caanoo), and the
   default where it was 780 (PS1, Doom); the setting's key became "cpu" then:
   settings_read moves an old "clock" over, 780 to 740 to be safe (the user's
   choice: 780 can be picked again) */
static const int clock_mhz[6] = {0, 600, 650, 700, 740, 780};   /* 0: leave it alone (533) */
static volatile uint32_t *clk_regs;          /* the page at 0xC000F000 */
#define CLK_MODE (0x000 / 4)                    /* 0xC000F000: dividers */
#define CLK_PLL0 (0x004 / 4)                    /* 0xC000F004 */
#define CLK_UPDATE (0x07C / 4)                  /* 0xC000F07C */
#define CLK_STOCK 0x00518a00u                   /* PLL0 as the Caanoo sets it: 531 MHz */
static uint32_t clk_orig, clk_mode_orig;
static volatile int clk_mode_changed;
static volatile int clk_changed;

static int clk_mhz_of(uint32_t v)
{
    uint32_t p = (v >> 18) & 0x3f, m = (v >> 8) & 0x3ff, s = v & 0xff;
    return p && s < 8 ? (int)(27 * m / (p << s)) : 0;
}

static void clk_write(uint32_t v)
{
    clk_regs[CLK_PLL0] = v;
    clk_regs[CLK_UPDATE] |= 0x8000;
    for (int i = 0; (clk_regs[CLK_UPDATE] & 0x8000) && i < 0x100000; i++) {}
}

static void clk_restore(void)
{
    if (clk_changed) clk_write(clk_orig), clk_changed = 0;   /* the clock down first, */
    if (clk_mode_changed) clk_regs[CLK_MODE] = clk_mode_orig, clk_mode_changed = 0;   /* then the bus */
}

static void clk_set(int mhz)
{
    if (getenv("RETRO_FB")) return;         /* a test: not the Caanoo */
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) { logf_("CPU clock: no /dev/mem: %s\n", strerror(errno)); return; }
    void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0xC000F000);
    close(fd);
    if (m == MAP_FAILED) { logf_("CPU clock: mmap: %s\n", strerror(errno)); return; }
    clk_regs = m;
    clk_orig = clk_regs[CLK_PLL0];
    /* one of our own overclock values: an earlier run ended without putting the
       clock back (a crash before 2026-12-12 could). Back to the Caanoo's own
       value (531 MHz, as read on the device) before anything else. */
    for (int i = 1; i < 6; i++)
        if (clk_orig == ((20u << 18) | ((uint32_t)clock_mhz[i] * 20 / 27 << 8))) {
            logf_("CPU clock: PLL0 %08x = %d MHz, left by an earlier run; put back to 531 MHz\n",
                  clk_orig, clk_mhz_of(clk_orig));
            clk_write(CLK_STOCK);
            clk_orig = clk_regs[CLK_PLL0];
            break;
        }
    clk_mode_orig = clk_regs[CLK_MODE];
    /* CLKMODE: bits 0-3 the CPU's divider of PLL0, bits 6-9 the AHB bus's of the
       CPU clock, less one (as notaz's Wiz/Caanoo code reads them) */
    int cpu_div = (int)(clk_mode_orig & 0xf) + 1, ahb_div = (int)((clk_mode_orig >> 6) & 0xf) + 1;
    logf_("CPU clock: CLKMODE %08x: CPU = PLL0 / %d, bus = CPU / %d = %d MHz\n", clk_mode_orig, cpu_div,
          ahb_div, clk_mhz_of(clk_orig) / cpu_div / ahb_div);
    double before = cpu_loop_rate();
    logf_("CPU clock: PLL0 %08x = %d MHz; CPU loop %.1f M a second\n", clk_orig, clk_mhz_of(clk_orig), before);
    if (!mhz) return;
    int now_mhz = clk_mhz_of(clk_orig);
    if (now_mhz < 500 || now_mhz > 560) {   /* not the layout expected: hands off */
        logf_("CPU clock: PLL0 doesn't read as about 533 MHz; left alone\n");
        return;
    }
    uint32_t mdiv = (uint32_t)mhz * 20 / 27;
    if (mdiv > 0x3ff) return;
    uint32_t v = (20u << 18) | (mdiv << 8);
    /* notaz keeps the AHB bus at 250 MHz or less, raising its divider before the
       clock; PocketSNES leaves it. Raised here only if it would go past 250. */
    if (cpu_div == 1 && clk_mhz_of(v) / ahb_div > 250) {
        int a = ahb_div;
        while (clk_mhz_of(v) / a > 250) a++;
        clk_mode_changed = 1;
        clk_regs[CLK_MODE] = (clk_mode_orig & ~0x3c0u) | ((uint32_t)(a - 1) << 6);
        logf_("CPU clock: bus divider %d -> %d (bus %d MHz)\n", ahb_div, a, clk_mhz_of(v) / a);
    }
    clk_changed = 1;
    clk_write(v);
    double after = cpu_loop_rate();
    logf_("CPU clock: PLL0 %08x = %d MHz; CPU loop %.1f M a second (x%.2f; x%.2f expected if the "
          "clock that times it did not move)\n", clk_regs[CLK_PLL0], clk_mhz_of(clk_regs[CLK_PLL0]),
          after, after / before, (double)clk_mhz_of(v) / clk_mhz_of(clk_orig));
    atexit(clk_restore);
}

static int *volatile crash_ptr = (int *)16;   /* RETRO_CRASH_AT writes there */
static unsigned long stack_top;              /* main's frame: the stack scan stops there */

static void crash(int sig, siginfo_t *si, void *ctx)
{
    /* the clock and the sound first: a fault in the report below would end the
       program (the signal is blocked in here) and leave the Caanoo overclocked
       until it is switched off (device, 2026-12-12: the stack scan ran past the
       stack's top) */
    if (dsp_fd >= 0 && !dsp_is_file) ioctl(dsp_fd, SNDCTL_DSP_RESET, 0);
    clk_restore();
    fb16_off();
    const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    char t[600];
    int n = snprintf(t, sizeof t, "\nCRASH: signal %d at pc %08lx, lr %08lx, sp %08lx; address %08lx; "
                     "game frame %d, %s, picture %ux%u\n", sig, m->arm_pc, m->arm_lr, m->arm_sp,
                     (unsigned long)si->si_addr, game_frame, in_core ? "in the core" : "in the frontend",
                     vid_w, vid_h);
    write(2, t, (size_t)n);
    n = snprintf(t, sizeof t, "r0 %08lx r1 %08lx r2 %08lx r3 %08lx r4 %08lx r5 %08lx r6 %08lx r7 %08lx\n"
                 "r8 %08lx r9 %08lx r10 %08lx fp %08lx ip %08lx cpsr %08lx\n",
                 m->arm_r0, m->arm_r1, m->arm_r2, m->arm_r3, m->arm_r4, m->arm_r5, m->arm_r6, m->arm_r7,
                 m->arm_r8, m->arm_r9, m->arm_r10, m->arm_fp, m->arm_ip, m->arm_cpsr);
    write(2, t, (size_t)n);
    n = snprintf(t, sizeof t, "code on the stack:");
    const unsigned long *sp = (const unsigned long *)m->arm_sp;
    unsigned long lo = (unsigned long)__executable_start, hi = (unsigned long)etext;
    for (int i = 0, found = 0; i < 1024 && found < 24 && n < (int)sizeof t - 12 &&
                               (unsigned long)(sp + i) < stack_top && (unsigned long)(sp + i) >= m->arm_sp; i++)
        if (sp[i] >= lo && sp[i] < hi) n += snprintf(t + n, sizeof t - (size_t)n, " %08lx", sp[i]), found++;
    t[n++] = '\n';
    write(2, t, (size_t)n);
    _exit(128 + sig);
}

/* ------------------------------------------------------------------ profile
 * While a game runs, a timer samples where the program is 100 times a second of
 * CPU time; on quit the busiest 64-byte blocks of code go to the log (addresses:
 * tools/profile.sh turns them into functions with the unstripped program). */
#define PROF_SHIFT 6
static unsigned *prof_hits, prof_n, prof_other, prof_total, prof_jit;
/* gpSP's recompiler writes the game's translated code past the end of the
   program (its .jit section, up to _end): counted on its own, not as "outside".
   The other cores have no such symbol: the weak reference is then 0. */
extern char rom_translation_cache[] __attribute__((weak));
extern char _end[];
static volatile int prof_idle;              /* waiting for the next frame, or in a menu: not counted */

static void prof_sample(int sig, siginfo_t *si, void *ctx)
{
    (void)sig, (void)si;
    unsigned long pc = ((ucontext_t *)ctx)->uc_mcontext.arm_pc, lo = (unsigned long)__executable_start;
    if (prof_idle) return;
    prof_total++;
    core_pc_sample();
    if (pc >= lo && ((pc - lo) >> PROF_SHIFT) < prof_n) prof_hits[(pc - lo) >> PROF_SHIFT]++;
    else if (rom_translation_cache && pc >= (unsigned long)rom_translation_cache && pc < (unsigned long)_end)
        prof_jit++;
    else prof_other++;
}

static void prof_start(void)
{
    prof_n = (unsigned)(((unsigned long)etext - (unsigned long)__executable_start) >> PROF_SHIFT) + 1;
    prof_hits = calloc(prof_n, sizeof *prof_hits);
    if (!prof_hits) return;
    struct sigaction sa = {0};
    sa.sa_sigaction = prof_sample;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    struct itimerval it = {{0, 10000}, {0, 10000}};
    setitimer(ITIMER_PROF, &it, NULL);
}

static void prof_report(void)
{
    if (!prof_hits) return;
    struct itimerval off = {{0, 0}, {0, 0}};
    setitimer(ITIMER_PROF, &off, NULL);
    if (rom_translation_cache)
        logf_("profile: %u samples, %u in the game's translated code, %u outside the program (the kernel)\n"
              "profile top:", prof_total, prof_jit, prof_other);
    else
        logf_("profile: %u samples, %u outside the program (the kernel, the C library's assembly)\nprofile top:",
              prof_total, prof_other);
    for (int k = 0; k < 48; k++) {          /* the busiest blocks, one at a time */
        unsigned best = 0, at = 0;
        for (unsigned i = 0; i < prof_n; i++)
            if (prof_hits[i] > best) best = prof_hits[i], at = i;
        if (!best) break;
        logf_(" %lx:%u", (unsigned long)__executable_start + ((unsigned long)at << PROF_SHIFT), best);
        prof_hits[at] = 0;
    }
    logf_("\n");
}

/* ------------------------------------------------------------------ screen test
 * RETRO_SCREENTEST=1 (the old SNES benchmark): how fast the picture can be written to the
 * framebuffer, several ways. Logs and exits. */
#define ST_FRAMES 60
static uint16_t st_src[224][256];          /* an SNES-sized picture: color bars */

static double st_time(int how, int w, int h)
{
    static uint32_t row[SCR_W * 3 / 4];
    double t0 = now_s();
    for (int f = 0; f < ST_FRAMES; f++) {
        int x0 = ((SCR_W - w) / 2) & ~3, y0 = (SCR_H - h) / 2;
        for (int y = 0; y < h; y++) {
            const uint16_t *s = st_src[y % 224];
            uint8_t *line = fb + (y0 + y) * fb_stride;
            if (how == 0) {                 /* convert straight into the screen (the 1:1 path) */
                uint32_t *o = (uint32_t *)(line + x0 * 3);
                for (int x = 0; x < w; x += 4, s += 4, o += 3) put4(o, s[0], s[1], s[2], s[3]);
            } else if (how == 1) {          /* convert into a cached row, then copy it */
                uint32_t *o = row;
                for (int x = 0; x < w; x += 4, s += 4, o += 3) put4(o, s[0], s[1], s[2], s[3]);
                memcpy(line + x0 * 3, row, (size_t)w * 3);
            } else {                        /* copy a ready 24-bit row (the bus alone) */
                memcpy(line + x0 * 3, row, (size_t)w * 3);
            }
        }
    }
    return (now_s() - t0) / ST_FRAMES;
}

static void fb_log_info(const char *when)
{
    uint32_t v[40] = {0}, f[20] = {0};
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, v) != 0 || ioctl(fb_fd, FBIOGET_FSCREENINFO, f) != 0) {
        logf_("screentest %s: can't read the screen info: %s\n", when, strerror(errno));
        return;
    }
    /* fix: id[16] = words 0-3, smem_start 4, smem_len 5, type 6, ..., line_length 11 */
    logf_("screentest %s: %ux%u virtual %ux%u offset %u,%u, %u bpp, rgb %u/%u %u/%u %u/%u, "
          "activate %u; smem_start 0x%08x len %u, line %u\n", when, v[0], v[1], v[2], v[3], v[4], v[5],
          v[6], v[8], v[9], v[11], v[12], v[14], v[15], v[21], f[4], f[5], f[11]);
}

static void screen_test(void)
{
    for (int y = 0; y < 224; y++)
        for (int x = 0; x < 256; x++) {
            static const uint16_t bars[8] = {0xffff, 0xffe0, 0x07ff, 0x07e0, 0xf81f, 0xf800, 0x001f, 0x0000};
            st_src[y][x] = bars[x / 32];
        }
    fb_log_info("24-bit at start");
    double a = st_time(0, 256, 224), b = st_time(1, 256, 224), c = st_time(2, 256, 224), d = st_time(2, 320, 240);
    logf_("screentest 24-bit, 256x224: straight %.2f ms, by row %.2f ms, copy only %.2f ms; "
          "320x240 copy %.2f ms (%.0f MB/s)\n", a * 1e3, b * 1e3, c * 1e3, d * 1e3, 230400 / d / 1e6);
    /* Tried 2026-12-12: converting through two 256-entry tables (2.98 ms, slower
       than 2.52), and reading two pixels a word (GCC makes it no shorter). */
    /* 16 bits a pixel was tried here once (2026-12-12): the screen takes the
       mode, but copying was slower (1.8 ms), the picture landed 95 KB off, and
       switching back to 24 bits hung the Caanoo. Never again. */
    if (fb) memset(fb, 0, (size_t)SCR_H * fb_stride);
}

/* killed (SIGTERM, SIGINT, SIGHUP): the clock and the screen back, then end */
static void killed(int sig)
{
    if (dsp_fd >= 0 && !dsp_is_file) ioctl(dsp_fd, SNDCTL_DSP_RESET, 0);
    clk_restore();
    fb16_off();
    _exit(128 + sig);
}

static void crash_catch(void)
{
    signal(SIGTERM, killed), signal(SIGINT, killed), signal(SIGHUP, killed);
    static char alt[16384];                 /* in case the stack itself is what broke */
    stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt};
    sigaltstack(&ss, NULL);
    struct sigaction sa = {0};
    sa.sa_sigaction = crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int sig = SIGILL; sig <= SIGSEGV; sig++)
        if (sig == SIGILL || sig == SIGBUS || sig == SIGFPE || sig == SIGSEGV) sigaction(sig, &sa, NULL);
}

/* settings, favorites and the system list from where they were before config/
   (the app folder itself): moved, unless config/ has one already */
static void config_move_old(void)
{
    char names[N_SYSTEMS + 2][40];
    int n = 0;
    snprintf(names[n++], sizeof names[0], "favorites.cfg");
    snprintf(names[n++], sizeof names[0], "systems.cfg");
    for (int i = 0; i < N_SYSTEMS; i++) snprintf(names[n++], sizeof names[0], "settings_%s.cfg", systems[i].id);
    for (int i = 0; i < n; i++) {
        char from[320], to[320];
        snprintf(from, sizeof from, "%.255s/%.39s", app_dir, names[i]);
        snprintf(to, sizeof to, "%.271s/%.39s", conf_dir, names[i]);
        if (access(from, F_OK) == 0 && access(to, F_OK) != 0 && rename(from, to) == 0)
            logf_("moved %s to config/\n", names[i]);
    }
}

int main(int argc, char **argv)
{
    stack_top = (unsigned long)__builtin_frame_address(0);
    int crash_at = atoi(env_or("RETRO_CRASH_AT", "-1"));
    crash_catch();
    test_frames = atoi(env_or("RETRO_FRAMES", "0"));
    frame = atoi(env_or("RETRO_FRAME0", "1"));
    if (getcwd(app_dir, sizeof app_dir) == NULL) strcpy(app_dir, ".");
    snprintf(conf_dir, sizeof conf_dir, "%s/config", app_dir);
    mkdir(conf_dir, 0755);
    config_move_old();
    app_cfg_load();
    slide_load();                           /* emu.gpe: from the list before, if it says so */
    snprintf(root_dir, sizeof root_dir, "%s", env_or("RETRO_ROOT", "/mnt/sd"));
    {
        char d[300];
        snprintf(d, sizeof d, "%s/roms", root_dir), mkdir(d, 0755);
        snprintf(d, sizeof d, "%s/saves", root_dir), mkdir(d, 0755);
    }
    snprintf(roms_dir, sizeof roms_dir, "%s/roms/%s", root_dir, CORE_SYS);
    snprintf(save_dir, sizeof save_dir, "%s/saves/%s", root_dir, CORE_SYS);
    snprintf(bios_dir, sizeof bios_dir, "%s/bios", root_dir);
    snprintf(photo_dir, sizeof photo_dir, "%s/photo", root_dir);
    snprintf(cfg_path, sizeof cfg_path, "%s/settings_%s.cfg", conf_dir, CORE_SYS);
    mkdir(roms_dir, 0755), mkdir(save_dir, 0755), mkdir(bios_dir, 0755);
    logf_("caanoo-retro starting in %s; the SD card's files under %s\n", app_dir, root_dir);
    if (argc > 1 && !strcmp(argv[1], "--screen-reset")) return fb16_reset();
    if (fb_open() < 0) return 1;
    bright_load();
    if (getenv("RETRO_SCREENTEST")) { screen_test(); return 0; }
    ev_open();
    usbin_init(test_frames, 1);
    if (argc > 2 && !strcmp(argv[1], "--systems"))
        return pick_system(argv[2], argc > 3 && !strcmp(argv[3], "--favorites"));
    int from_fav = argc > 2 && !strcmp(argv[1], "--favorite");   /* started from Favorites */
    if (test_frames && getenv("RETRO_FRAME0"))   /* restarted in a test: drop the events already used */
        while (read(ev_fd, pending, 16) == 16) {
            int32_t when;
            memcpy(&when, pending, 4);
            if (when > frame) { have_pending = 1; break; }
        }
    core_init();
    settings_load();
    int bench = atoi(env_or("RETRO_BENCH", "0"));
    {   /* RETRO_SET="key=value,...": settings for this run only (the benchmark) */
        char ov[256];
        snprintf(ov, sizeof ov, "%s", env_or("RETRO_SET", ""));
        for (char *tok = strtok(ov, ","); tok; tok = strtok(NULL, ",")) {
            char *eq = strchr(tok, '=');
            if (!eq) continue;
            *eq = 0;
            for (int i = 0; i < S_N; i++)
                if (!strcmp(settings_def[i].key, tok)) {
                    int v = atoi(eq + 1);
                    if (v >= 0 && v < settings_def[i].n) set[i] = v;
                }
        }
    }
    if (bench && !strstr(env_or("RETRO_SET", ""), "frameskip=")) set[S_FSKIP] = 1;   /* Off, unless asked */
    /* 1:1 unless the run asks for a size: the same work each run (never saved: a
       benchmark saves nothing) */
    if (bench && !strstr(env_or("RETRO_SET", ""), "scale=")) set[S_SCALE] = 0;

    struct retro_system_info info;
    retro_get_system_info(&info);
    logf_("core %s %s\n", info.library_name, info.library_version);

    char *rom = from_fav ? strdup(argv[2]) : argc > 1 ? strdup(argv[1]) : NULL;
    if (!rom) {
#ifdef CORE_FALLBACK
        char exts[64];
        snprintf(exts, sizeof exts, "%s|%s", info.valid_extensions, CORE_FALLBACK_EXT);
        rom = pick_rom(roms_dir, exts);
#else
#ifdef CORE_EXTS
        rom = pick_rom(roms_dir, CORE_EXTS);   /* fewer than the core's: no CDs */
#else
        rom = pick_rom(roms_dir, info.valid_extensions);
#endif
#endif
        if (!rom && list_back) { logf_("back to the systems\n"); return EXIT_SYSTEMS; }
        if (!rom) { logf_("no game chosen\n"); return 0; }
        settings_save();                    /* remembers the game */
    }
#ifdef CORE_FALLBACK
    if (has_ext(rom, CORE_FALLBACK_EXT)) fallback(argv, rom, from_fav);
#endif
    logf_("loading %s\n", rom);
    game_name(rom);                         /* saves/<system>/<game>: its own settings too */
    if (!bench) profile_load();
    for (int i = 0; i < S_N; i++) logf_("%s %s; ", settings_def[i].label, settings_def[i].names[set[i]]);
    logf_("\n");
    loading_screen(rom);

    retro_set_environment(environment);
    retro_set_video_refresh(video_refresh);
    retro_set_audio_sample(audio_sample);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state);
    retro_init();
    struct retro_game_info game = {rom, NULL, 0, NULL};
#ifdef CORE_EXTS
    char game_file[900];                    /* a folder game: its file (core_cave.h) */
    if (CORE_EXTS[0] == '/' && is_dir(rom)) {
        snprintf(game_file, sizeof game_file, "%s/%s", rom, CORE_EXTS + 1);
        game.path = game_file;
    }
#endif
    loading_path = rom;
    double t_load = now_s();
    void *rom_data = NULL;
    int loaded = 1;
    if (!info.need_fullpath) {              /* the core wants the game in memory */
        size_t size;
        rom_data = read_with_bar(rom, &size);
        if (rom_data) game.data = rom_data, game.size = size, core_patch_rom(rom_data, size, bios_dir);
        else loaded = 0;
    }
    const char *refused = loaded ? core_refuse(rom) : NULL;
    if (refused) loaded = 0, logf_("not for this core: %s\n", refused);
    if (loaded) loaded = retro_load_game(&game);
    if (loaded) core_started();
    loading_path = NULL;
    logf_("loading took %.1f s (%lld KB through the bar)\n", now_s() - t_load, (long long)(load_done / 1024));
    fb_dump();
    frame++;
    memset(fb, 0, (size_t)SCR_H * fb_stride);
#ifdef CORE_FALLBACK
    if (!loaded && rom_data) {              /* read, but not this core's: the other's */
        retro_deinit();
        fallback(argv, rom, from_fav);
    }
#endif
    if (!loaded) {
        logf_("the core could not load %s\n", rom);
        on_screen();
        text(8, 100, "Could not load the game.", C_WARN);
        if (refused) text(8, 120, refused, C_TEXT);
        else if (core_load_hint()) text(8, 120, core_load_hint(), C_TEXT);
        retro_deinit();
        if (test_frames || (argc > 1 && !from_fav)) return 1;
        sleep(3);
        if (from_fav) return EXIT_FAVORITES;
        back_to_list(argv);
        return 1;
    }
    retro_get_system_av_info(&av);
    logf_("%ux%u, %.3f fps, sound %.0f Hz\n", av.geometry.base_width, av.geometry.base_height,
          av.timing.fps, av.timing.sample_rate);
    game_name(rom);
    srm_load();
    if (bench) {
        logf_("bench: CPU loop before: %.1f M a second\n", cpu_loop_rate());
        state_load(bench);
    }
    memcpy(set_started, set, sizeof set_started);   /* Reset game: which "Next start" ones changed */
    clk_set(clock_mhz[set[S_CLOCK]]);       /* before the sound opens: its clock may move too */
    dsp_open(av.timing.sample_rate);
    rec_start(av.timing.sample_rate);
    dsp_keep_fed();                         /* start at the level the clock holds */
    held_at_start = keys;

    /* the frame loop: run, then wait for the frame's time. Track how far behind
       we are, and tell the core (it skips drawing frames to catch up). */
    sync_start(av.timing.fps, set[S_SYNC], test_frames);
    double frame_time = 1.0 / av.timing.fps, next = now_s(), fps_t0 = now_s();
    /* screen sync: the refresh the next picture is aimed at (counted from vs_t0;
       fractional when the LCD isn't retimed) */
    double tgt = sync_on ? vs_at(next) + 2 : 0;
    int sync_late = 0, sync_rephase = 0;
    double busy_sum = 0, busy_max = 0, blit_sum = 0;
    int behind_reports = 0, go = GO_QUIT;
    enum { MAX_SKIP = 2 };                  /* frames skipped in a row, at most: 20 pictures a second */
    int skips_in_row = 0, topped_up = 0, more_sound = 0;
    /* the whole run's sound and timing, for the line at the end: a run quit
       before the first report (frame 600) still says how it went (Chex Quest's
       fuzzy sound, a 10 s run, 2026-12-14) */
    int topped_all = 0, more_all = 0, slow_all = 0, game_all = 0, queue_low = -1;
    double busy_all = 0, worst_all = 0;
    int more_sound_test = atoi(env_or("RETRO_MORE_SOUND", "0"));   /* tests: extra core frames a frame */
    /* Auto frameskip skips only where it pays. Skipping a frame saves its drawing,
       but the drawn frame after it can cost more (catching up), and how much
       drawing is of a frame depends on the game: Plok 30%, Mega Man 7's miniboss
       5% (device, 2026-12-12). So, timed only while behind: a drawn frame after a
       drawn one (cost_draw), and a skip group, its skipped frames and the drawn
       one ending it, per frame (cost_group). Skipping is taken up when it saves
       20% or more, and kept while it saves 10% (no flip-flopping between the
       two: kept only while it saved 15%, Mega Man Zero's busy rooms at 780 MHz
       switched every few seconds, each time it measured 11-15%; device,
       2026-12-13). Less isn't worth it: Plok at 780 MHz saved 11% by drawing 1 frame in
       3, and 21 pictures a second felt far worse than a game a little slow
       (device, 2026-12-12). It starts out drawing every frame. While it pays,
       one frame a second (5 at first) is drawn anyway to time drawing; while it
       doesn't, a skip group is tried every 1.5 s. */
    double cost_draw = 0, cost_group = 0, group_sum = 0, probe_at = 0;
    double frame_cost = atof(env_or("RETRO_FRAME_COST_MS", "0")) / 1e3;   /* tests: every frame slower */
    int n_cost_draw = 0, n_cost_group = 0, group_n = 0, prev_drawn = 1, skip_pays = 0, pays_reports = 0;
    /* the sound's real rate: what the device took in 8 s of play. A changed CPU
       clock can move the sound's clock too (PocketSNES at 780 MHz plays high), so
       the resampler then aims at the rate measured. Once a run; a menu restarts it. */
    int meas_n0 = 120, meas_done = 0, meas_topups = 0, meas_resets = 0;
    /* Mega Man Legends' slow intro (frames up to 90 ms, the queue ~90 ms) read
       21591 Hz for a device playing ~22050, and resampling to it made the sound
       2% fast and short of data: crackle (device, 2026-12-14). The queue can run
       dry inside a slow frame with both ends looking fine. So the lowest queue
       at every frame's start counts too, and a rate is only taken when two
       measures in a row agree within 0.5%. */
    int meas_min = 1 << 30, meas_tries = 0;
    double meas_prev = 0;
    double meas_t = 0;
    long long meas_b = 0;
    double play_t0 = now_s();
    int play_f0 = frame, drawn_f0 = drawn_all;
    double t_start = now_s();
    int frame_start = frame;
    prof_start();
    for (int n = 1;; n++, frame++) {
        game_frame = n;
        if (n == crash_at) *crash_ptr = 0;  /* tests: RETRO_CRASH_AT=frame */
        if (bench && frame >= test_frames - 2) pic_hash_on = 1;   /* the last picture's fingerprint */
        if (test_frames && frame >= test_frames) { go = GO_END; break; }
        input_poll();
        held_at_start &= keys;
        if (pressed & K_HOME) {
            prof_idle = 1;
            sync_pause();                   /* the menu draws on the framebuffer itself */
            go = game_menu();               /* the sound stays open, fed silence */
            prof_idle = 0;
            if (go != GO_RESUME) break;
            sync_start(av.timing.fps, set[S_SYNC], test_frames);   /* Screen sync may have changed */
            if (!sync_k) rs_step = (uint32_t)(rs_base + 0.5);
            dsp_settle();
            if (!meas_done) meas_n0 = n + 60;
            held_at_start = keys;
            screen_clear = 1;
            next = now_s();
            tgt = sync_on ? vs_at(next) + 2 : 0;
            continue;
        }
        /* the sound queued in the driver: what frameskip goes by (gpSP skips drawing a
           frame when told the sound is about to run dry) and what the clock steers by */
        int queued = audio_queued(), frame_behind = 0, drawn_before = drawn_all;
        av_skip = 0;
        if (audio_status_cb || av_asked) {
            double lag = test_frames ? 0 : now_s() - next;   /* > 0: behind */
            unsigned occ = queued < 0 ? 100 : queued >= 2 * DSP_LEVEL ? 100 : (unsigned)(queued * 50 / DSP_LEVEL);
            int under = (queued >= 0 && queued < DSP_LEVEL * 3 / 8) || lag > frame_time;
            /* The cores' automatic frameskip skips while told the sound is short, up
               to 30 frames in a row (Snes9x 2002). When even a skipped frame takes
               longer than a frame (Mega Man 7's miniboss at 533 MHz: ~17 ms), it
               never catches up: 2 pictures a second (device, 2026-12-12). So at most
               MAX_SKIP in a row; past that the game runs a little slow instead.
               A steady pattern chosen from measured frame costs was tried: the
               costs move with the pattern, so it flip-flopped between 60 and 30
               pictures a second; worse on the GBA (device, 2026-12-12). */
            frame_behind = under;
            if (under && skips_in_row >= MAX_SKIP) under = 0;
            if (under && skips_in_row == 0 && set[S_FSKIP] == 0) {   /* Auto: does it pay? */
                double t = now_s();
                if (skip_pays) { if (t >= probe_at) under = 0, probe_at = t + (n_cost_draw < 8 ? 0.2 : 1.0); }
                else if (t >= probe_at) probe_at = t + (n_cost_group < 4 ? 0.3 : 1.5);
                else under = 0;
            }
            if (av_asked && !audio_status_cb) {   /* the frontend picks the frames to skip */
                if (set[S_FSKIP] == 1) under = 0;                    /* Off */
                else if (set[S_FSKIP] >= 2) under = n % set[S_FSKIP] != 0;   /* Skip 1: 1 in 2 */
                av_skip = under;
            }
            skips_in_row = under ? skips_in_row + 1 : 0;
            if (audio_status_cb) audio_status_cb(true, occ, under);
        }
        double t0 = now_s();
        blit_s = 0;
        if (frame_cost > 0) for (double until = now_s() + frame_cost; now_s() < until;) {}
        in_core = 1;
        retro_run();
        in_core = 0;
        core_mix(out_buf, out_n);           /* Doom's soundfont music */
        audio_flush();
        if (test_frames && more_sound_test > 0 && core_more_sound(more_sound_test)) audio_flush();
        if (!test_frames && dsp_fd >= 0 && !dsp_is_file) {
            /* Running slow: the driver must not run dry (it plays old sound: noise).
               First more of the core's own sound (the SNES: core_more_sound), from
               half the usual level back to three quarters; failing that, a little
               silence. At full speed the queue sits near DSP_LEVEL and neither
               happens. */
            int q = audio_queued();
            if (q >= 0 && q < DSP_LEVEL / 2) {
                int out_frames = (DSP_LEVEL * 3 / 4 - q) / 4;
                if (core_more_sound((int)(out_frames * av.timing.sample_rate / out_rate))) {
                    audio_flush();
                    more_sound++, more_all++;
                    q = audio_queued();
                }
            }
            if (q >= 0 && q < DSP_LEVEL / 4) {
                dsp_write(silence, (size_t)(DSP_LEVEL / 2 - q) & ~3u);
                rec_put(&rec_out, silence, (size_t)(DSP_LEVEL / 2 - q) / 4);
                topped_up++, topped_all++;
            }
            if (q >= 0 && (queue_low < 0 || q < queue_low)) queue_low = q;
        }
        if (!meas_done && n > meas_n0 && queued >= 0 && queued < meas_min) meas_min = queued;
        if (!meas_done && !test_frames && dsp_fd >= 0 && !dsp_is_file && (n == meas_n0 || n == meas_n0 + 480)) {
            int q = audio_queued();
            double t = now_s();
            long long played = dsp_written - (q > 0 ? q : 0);
            int clean = q >= DSP_LEVEL / 4;  /* never dry, at either end or between */
            if (n == meas_n0) {
                meas_t = t, meas_b = played, meas_topups = topped_up, meas_resets = behind_reports;
                meas_min = 1 << 30;
                if (!clean) meas_n0 = n + 60;
            } else if (!clean || meas_min < DSP_LEVEL / 4 || topped_up != meas_topups || behind_reports != meas_resets) {
                meas_n0 = n + 60;           /* it ran low or fell behind: not a fair measure; again */
            } else if (t > meas_t) {
                double rate = (double)(played - meas_b) / 4 / (t - meas_t);
                int agree = meas_prev > 0 && rate > meas_prev * 0.995 && rate < meas_prev * 1.005;
                if (!agree && ++meas_tries < 6) {
                    meas_prev = rate;
                    meas_n0 = n + 1;            /* once more, straight on */
                } else {
                    meas_done = 1;
                    /* the queue steering (1.5%) covers small drift: only a big move counts */
                    int adopt = agree && (rate > out_rate * 1.02 || rate < out_rate * 0.98) && rate > 8000 && rate < 50000;
                    logf_("sound plays at %.0f Hz (asked %d; the measure before: %.0f)%s\n", rate, OUT_RATE, meas_prev,
                          adopt ? ": resampling to that" : agree ? "" : ": measures disagree, left as asked");
                    if (adopt) {
                        out_rate = rate;
                        rs_set(av.timing.sample_rate, out_rate);
                    }
                }
            }
        }
        fb_dump();
        double busy = now_s() - t0;
        {   /* Auto frameskip's timing (see cost_draw) */
            int drawn = drawn_all != drawn_before;
            double *c = NULL, v = 0;
            int *cn = NULL;
            if (!frame_behind) group_sum = 0, group_n = 0;
            else if (!drawn) group_sum += busy, group_n++;
            else if (group_n) v = (group_sum + busy) / (group_n + 1), c = &cost_group, cn = &n_cost_group,
                              group_sum = 0, group_n = 0;
            else if (prev_drawn) v = busy, c = &cost_draw, cn = &n_cost_draw;
            prev_drawn = drawn;
            if (c) {
                *c = *cn < 8 ? (*c * *cn + v) / (*cn + 1) : *c + 0.25 * (v - *c);
                (*cn)++;
                if (n_cost_draw >= 8 && n_cost_group >= 4) {
                    int pays = cost_group < cost_draw * (skip_pays ? 0.90 : 0.80);
                    if (pays != skip_pays && pays_reports++ < 20)
                        logf_("frameskip: drawn %.1f ms a frame, skipping %.1f: %s\n", cost_draw * 1e3,
                              cost_group * 1e3, pays ? "skipping pays" : "it doesn't pay, drawing all");
                    skip_pays = pays;
                }
            }
        }
        busy_sum += busy;
        blit_sum += blit_s;
        busy_all += busy, game_all++;
        if (busy > worst_all) worst_all = busy;
        if (busy > frame_time) slow_all++;
        if (busy > busy_max) busy_max = busy;
        if (n % 60 == 0) {
            double t = now_s();
            /* tests count pictures a game second (repeatable); the benchmark runs on
               the device with RETRO_FRAMES too, and there it's the real rate (it
               showed "60 fps" for 33 a second, 2026-12-13) */
            fps_shown = test_frames && !bench ? drawn_frames : (int)(drawn_frames / (t - fps_t0) + 0.5);
            drawn_frames = 0;
            fps_t0 = t;
        }
        if (n % 600 == 0) {
            logf_("game frame %d: work %.1f ms average (screen %.1f), %.1f worst; %d drawn; sound queued %d bytes, "
                  "%d times more from the core, topped up %d times\n",
                  n, busy_sum / 600 * 1e3, blit_sum / 600 * 1e3, busy_max * 1e3, drawn_total, audio_queued(),
                  more_sound, topped_up);
            topped_up = more_sound = 0;
            busy_sum = busy_max = blit_sum = 0;
            drawn_total = 0;
        }
        if (test_frames) continue;
        /* the system clock and the sound chip's drift apart (the queue wandered from 4 to
           21 KB, device log 2026-12-12): run up to 1.5% slower or faster to hold it */
        double steer = queued < 0 ? 0 : 0.015 * (queued - DSP_LEVEL) / DSP_LEVEL;
        if (steer > 0.015) steer = 0.015;
        if (steer < -0.015) steer = -0.015;
        if (sync_on) {
            /* The picture is swapped in halfway through the refresh before its
               own, so it shows from that one. Retimed (sync_k refreshes a
               frame), the game keeps the screen's pace and the sound's
               resampling takes the steering instead, a third as much (the LCD
               is within 0.3% of the game's rate). */
            int drawn = drawn_all != drawn_before;
            if (sync_k) {
                rs_step = (uint32_t)(rs_base * (1 + steer / 3) + 0.5);
                tgt += sync_k;
            } else tgt += frame_time / vs_period * (1 + steer);
            double aim = (double)(long long)(tgt + 0.999999);   /* the refresh it shows from */
            double open = vs_t0 + (aim - 0.5) * vs_period, t = now_s();
            if (t - (vs_t0 + aim * vs_period) > 0.25) {     /* far behind (loading?): aim again */
                tgt = vs_at(t) + 1;
                if (behind_reports++ < 3) logf_("fell behind by %.0f ms; aim reset\n",
                                               (t - (vs_t0 + aim * vs_period)) * 1e3);
                open = t;
            } else if (t > vs_t0 + aim * vs_period) sync_late++;
            prof_idle = 1;
            if (open - t > 0.012) {         /* sleeps are 10 ms coarse: sleep the bulk, spin the rest */
                struct timespec ts = {0, (long)((open - t - 0.011) * 1e9)};
                nanosleep(&ts, NULL);
            }
            while (now_s() < open) {}
            if (drawn) sync_swap();
            /* now and then, while there's time: when the swap is taken is a
               vsync; the count and the refresh's length kept true by it */
            if (drawn && ++sync_rephase >= 300 && busy < frame_time / 2) {
                sync_rephase = 0;
                double give_up = now_s() + 2 * vs_period;
                while ((mlc_regs[MLC_CTRL1] & 1u << 4) && now_s() < give_up) {}
                double tv = now_s();
                if (tv < give_up) {
                    double k = (double)(long long)((tv - vs_t0) / vs_period + 0.5);
                    if (k > 0) {
                        vs_period += ((tv - vs_t0) / k - vs_period) * 0.5;
                        vs_t0 = tv, tgt -= k;
                    }
                }
            }
            prof_idle = 0;
            next = open;                    /* when the next frame should start: now (the frameskip's lag) */
            if (n % 600 == 0)
                logf_("screen sync: %d pictures late for their refresh in the last 600 frames; a refresh %.4f ms\n",
                      sync_late, vs_period * 1e3), sync_late = 0;
            continue;
        }
        next += frame_time * (1 + steer);
        double ahead = next - now_s();
        if (ahead < -0.25) {                /* far behind (loading?): start the clock again */
            next = now_s();
            if (behind_reports++ < 3) logf_("fell behind by %.0f ms; clock reset\n", -ahead * 1e3);
            continue;
        }
        prof_idle = 1;
        if (ahead > 0.012) {                /* sleeps are 10 ms coarse: sleep the bulk, spin the rest */
            struct timespec ts = {0, (long)((ahead - 0.011) * 1e9)};
            nanosleep(&ts, NULL);
        }
        while (now_s() < next) {}
        prof_idle = 0;
    }
    sync_pause();                           /* lists and menus draw on the framebuffer */
    prof_idle = 1;
    if (bench) {
        double t = now_s() - t_start;
        logf_("bench: %d frames in %.2f s: %.2f ms a frame\n", frame - frame_start, t,
              t * 1e3 / (frame - frame_start));
        logf_("bench: state %08x, last picture %08x (the same pair: the same work)\n", state_hash, pic_hash);
        logf_("bench: the picture to the screen %.2f ms a frame (%d-bit screen)\n",
              blit_all * 1e3 / (frame - frame_start), fb_bpp * 8);
        logf_("bench: CPU loop after: %.1f M a second\n", cpu_loop_rate());
    }
    {
        double t = now_s() - play_t0;
        int f = frame - play_f0, d = drawn_all - drawn_f0;
        if (t > 0 && f > 0)
            logf_("played %d frames in %.1f s (menus too): %.0f a second, %d drawn (%.0f a second)\n",
                  f, t, f / t, d, d / t);
        if (game_all > 0)
            logf_("the whole run: work %.1f ms a frame average, %.1f worst, %d of %d frames over their "
                  "%.1f ms; sound: lowest queue %d bytes, topped up %d times, %d times more from the core, "
                  "fell behind %d times\n", busy_all / game_all * 1e3, worst_all * 1e3, slow_all, game_all,
                  frame_time * 1e3, queue_low, topped_all, more_all, behind_reports);
    }
    core_end();
    core_pc_report();
    prof_report();
    if (go != GO_END) {
        on_ui();
        memcpy(ui_buf, ui_bg, sizeof ui_buf);
        text(SCR_W / 2 - 5 * 8, 110, "Saving...", 0xffffff);
        present(0, SCR_H);
    }
    if (!bench) srm_save();                 /* the sound fed meanwhile (slow_begin) */
    dsp_close();                            /* right away: nothing feeds it from here */
    retro_unload_game();
    retro_deinit();
    clk_restore();
    logf_("quit\n");
    if (go == GO_LIST && from_fav) return EXIT_FAVORITES;
    if (go == GO_LIST) back_to_list(argv);
    if (go == GO_RESTART) restart_game(argv, rom, from_fav);
    return 0;
}
