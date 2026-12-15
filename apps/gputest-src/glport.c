/* Our own porting layer ("GLESOAL") for GPH's OpenGL ES library.
 *
 * libopengles_lite.so leaves the machine-specific part to libglport.so: mapping
 * the 3D engine's registers and its memory, and the framebuffer driver calls
 * that show its picture. These functions take GPH's place: a symbol defined in
 * the program comes before the same symbol in a library, so the GL library
 * calls these (GPH's libglport is still loaded, as libopengles_lite.so lists it,
 * but never called). They do what GPH's do (read from its code, 2026-12-14),
 * with three changes:
 *   - The 2D memory is 24 MB, physical 0x06800000-0x08000000. GPH's maps and
 *     clears 32 MB from 0x06800000, which ends 8 MB past the end of the
 *     Caanoo's 128 MB: if the memory controller ignores the high address bits,
 *     that clears physical 0x0-0x800000, where the kernel is.
 *   - A failure returns 0 (the GL library then reports it) instead of exit().
 *   - Every step is logged, and the wait for the display has a limit.
 *
 * glport_offscreen (the PS1 emulator's GPU helper, emu-src/ps1gpu): GL's
 * picture is never shown; the emulator reads it from memory and shows it on
 * its own layer. So none of the framebuffer driver's calls are made (the
 * framebuffer, its layers and the LCD are the emulator's), and nothing waits
 * for the display.
 */
#include "glapi.h"

void say(const char *fmt, ...);
long long now_us(void);
int *__errno_location(void);

/* what the GL library is told (GLESOAL_Initalize's argument): the registers,
   then lists of 1D and 2D memory blocks, in MB */
struct oal_block { uint32_t virt, phys, mb; };
struct oal_mem {
    uint32_t regs;
    uint32_t n1d;
    struct oal_block m1d[32];
    uint32_t n2d;
    struct oal_block m2d[1];
};
_Static_assert(offsetof(struct oal_mem, n2d) == 392, "GPH's layout: 2D count at 392");
_Static_assert(offsetof(struct oal_mem, m2d) == 396, "GPH's layout: 2D list at 396");

/* the framebuffer driver's calls (pollux-fb), with GPH's arguments */
#define FB_CMD          0x4008445a  /* {what, value}: GPH sends {3, 0} first, {3, 75} last */
#define FB_LAYER_ONOFF  0x400c444d  /* {layer, on, apply} */
#define FB_3D_LAYER     0x402c444e  /* 11 words: the 3D picture's layer */
#define FB_WAIT_ADDR    0x40104450  /* 0 once the new picture's address took */
#define FB_GET_DIR      0x80044460  /* 17: the screen is turned */

#define REGS_PHYS 0xC001A000u
#define FB_PHYS   0x05600000u
#define FB_BYTES  230400u           /* 320 x 240 x 3 */
#define M1D_PHYS  0x06000000u
#define M1D_BYTES (8u << 20)        /* 7 MB told, as GPH's */
#define M2D_PHYS  0x06800000u
#define M2D_BYTES (24u << 20)       /* GPH's: 32, past the RAM's end */

static int fb = -1, mem = -1, dir = -1;
static void *regs;
void *m1d;                         /* gputest round 9 reads it */
static int ga3d = -1;
/* the test's too: where textures live (version 2 writes frames there) */
void *m2d;
static size_t regs_bytes;
static int layer_cfg[11];
static int wait_arg[4];             /* GPH's: 3 words and, after them, its fb handle */

/* for the test's log */
int oal_swaps, oal_wait_fails, oal_addr_logged, oal_waits, oal_sleeps;
long long oal_wait_us, oal_wait_tries, oal_sleep_ms, oal_sleep_us;
/* 0: GPH's sleep (a whole kernel tick, ~9.5 ms, whatever is asked: the first
   run's times came in steps of that); 1: 100 us of spinning instead */
int oal_sleep_mode;
/* set (by the PS1 helper, while the emulator waits for it): spin as mode 1 */
volatile int oal_hurry;
int glport_offscreen;

static int fb_cmd(int what, int value)
{
    int a[2] = {what, value};
    int r = ioctl(fb, FB_CMD, a);
    say("glport: fb command {%d, %d}: %d\n", what, value, r);
    return r;
}

int GLESOAL_GetDisplayDirection(void)
{
    if (dir >= 0) return dir;
    int f = open("/dev/fb0", O_RDWR);
    uint32_t v = 0;
    int r = ioctl(f, FB_GET_DIR, &v);
    dir = (v & 0xff) == 17;
    say("glport: display direction: fb %d, ioctl %d, value %u: %s\n", f, r, (unsigned)v, dir ? "turned" : "as is");
    if (dir) { int a[2] = {6, 0}; ioctl(f, FB_CMD, a); }
    if (f >= 0) close(f);
    return dir;
}

static void undo(void)
{
    if (m2d) munmap(m2d, M2D_BYTES), m2d = 0;
    if (m1d) munmap(m1d, M1D_BYTES), m1d = 0;
    if (regs) munmap(regs, regs_bytes), regs = 0;
    if (mem >= 0) close(mem), mem = -1;
    if (ga3d >= 0) close(ga3d), ga3d = -1;
    if (fb >= 0) close(fb), fb = -1;
}

static void *map(void *where, size_t n, int fd, uint32_t phys, const char *what)
{
    void *p = mmap(where, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_LOCKED | MAP_POPULATE, fd, (off_t)phys);
    if (p == MAP_FAILED) {
        say("glport: mapping %s (physical 0x%08x, %u KB) failed: errno %d\n", what, (unsigned)phys,
            (unsigned)(n >> 10), *__errno_location());
        return 0;
    }
    say("glport: %s: physical 0x%08x, %u KB, at %p\n", what, (unsigned)phys, (unsigned)(n >> 10), p);
    return p;
}

int GLESOAL_Initalize(struct oal_mem *m, int fsaa)
{
    long long t0 = now_us();
    say("glport: setup (FSAA %d)\n", fsaa);
    fb = open("/dev/fb0", O_RDWR);
    if (fb < 0) { say("glport: /dev/fb0 won't open: errno %d\n", *__errno_location()); return 0; }
    if (!glport_offscreen) fb_cmd(3, 0);
    int d = glport_offscreen ? 0 : GLESOAL_GetDisplayDirection();
    regs_bytes = (size_t)getpagesize() * 2;
    ga3d = open("/dev/ga3d", O_RDWR | O_SYNC);
    if (ga3d < 0) { say("glport: /dev/ga3d won't open: errno %d\n", *__errno_location()); undo(); return 0; }
    mem = open("/dev/mem", O_RDWR | O_SYNC);
    if (mem < 0) { say("glport: /dev/mem won't open: errno %d\n", *__errno_location()); undo(); return 0; }
    /* the framebuffer cleared (the 24-bit layer, under or beside the 3D picture) */
    if (!glport_offscreen) {
        void *f = mmap(0, FB_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, mem, (off_t)FB_PHYS);
        if (f != MAP_FAILED) memset(f, 0, FB_BYTES), munmap(f, FB_BYTES);
    }
    regs = map(0, regs_bytes, ga3d, REGS_PHYS, "3D registers");
    m1d = map((void *)0xb1000000, M1D_BYTES, mem, M1D_PHYS, "1D memory");
    m2d = map((void *)0xb1800000, M2D_BYTES, mem, M2D_PHYS, "2D memory");
    if (!regs || !m1d || !m2d) { undo(); return 0; }
    memset(m1d, 0, M1D_BYTES);
    memset(m2d, 0, M2D_BYTES);
    m->regs = (uint32_t)regs;
    m->n1d = 1;
    m->m1d[0].virt = (uint32_t)m1d, m->m1d[0].phys = M1D_PHYS, m->m1d[0].mb = 7;
    m->n2d = 1;
    m->m2d[0].virt = (uint32_t)m2d, m->m2d[0].phys = M2D_PHYS, m->m2d[0].mb = M2D_BYTES >> 20;
    int c[11] = {0, 0, 0, 0, 320, 240, 2, 4096, 1, 0, 1};
    if (d == 1 || d == 3) c[4] = 240, c[5] = 320;
    memcpy(layer_cfg, c, sizeof c);
    if (glport_offscreen) {
        say("glport: off screen: no layer, no framebuffer calls\n");
    } else {
        int r = ioctl(fb, FB_3D_LAYER, layer_cfg);
        say("glport: 3D layer set: %d\n", r);
        fb_cmd(3, 75);
    }
    say("glport: setup done in %lld ms\n", (now_us() - t0) / 1000);
    return 1;
}

void GLESOAL_Finalize(void)
{
    say("glport: cleanup\n");
    if (fb < 0 || glport_offscreen) { undo(); return; }
    fb_cmd(3, 0);
    for (int l = 0; l < 3; l++) {
        int a[3] = {l, 0, 1};
        say("glport: layer %d off: %d\n", l, ioctl(fb, FB_LAYER_ONOFF, a));
    }
    layer_cfg[8] = 0;
    say("glport: 3D layer off: %d\n", ioctl(fb, FB_3D_LAYER, layer_cfg));
    if (dir == 1) fb_cmd(5, 0);
    fb_cmd(3, 75);
    undo();
}

void GLESOAL_SwapBufferCallback(void)
{
    if (glport_offscreen) { oal_swaps++; return; }
    int a[3] = {0, 1, 1};
    int r = ioctl(fb, FB_LAYER_ONOFF, a);
    if (oal_swaps++ == 0) say("glport: first picture shown: %d\n", r);
}

void GLESOAL_WaitForDisplayAddressPatched(void)
{
    if (glport_offscreen) return;
    long long t0 = now_us();
    wait_arg[0] = 0, wait_arg[1] = 1, wait_arg[2] = 1, wait_arg[3] = fb;
    int tries = 0;
    while (ioctl(fb, FB_WAIT_ADDR, wait_arg) != 0) {
        /* GPH's waits for ever; a stuck display would hang the test */
        if (++tries >= 20000) { if (oal_wait_fails++ < 3) say("glport: the display never took the address\n"); break; }
        usleep(10);
    }
    oal_waits++;
    oal_wait_tries += tries;
    oal_wait_us += now_us() - t0;
}

void GLESOAL_SetDisplayAddress(uint32_t addr)
{
    if (oal_addr_logged < 4) oal_addr_logged++, say("glport: picture address 0x%08x\n", (unsigned)addr);
}

void GLESOAL_SetWindow(void *w) { (void)w; }

void GLESOAL_GetWindowSize(int *w, int *h) { *w = 320, *h = 240; }

void GLESOAL_Sleep(unsigned ms)
{
    long long t0 = now_us();
    oal_sleeps++, oal_sleep_ms += ms;
    if (oal_sleep_mode || oal_hurry) while (now_us() - t0 < 100) {}
    else usleep(ms ? ms * 1000 : 1);
    oal_sleep_us += now_us() - t0;
}
