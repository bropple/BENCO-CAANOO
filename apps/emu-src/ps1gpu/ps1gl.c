/* ps1gl: the PS1 emulator's GPU renderer, the emulator's side (p1gl.h says
 * how the work is split with the helper, ps1gpu.c).
 *
 * PCSX ReARMed's gpulib calls a renderer's renderer_* functions. fix_ps1.py
 * renames the Unai software renderer's to unai_renderer_*, and these take
 * their place: with the GPU renderer off they pass everything to Unai, as
 * before; on, drawing commands become vertices and draw calls for the 3D chip.
 *
 * Stage 1 (2026-12-14): polygons, rectangles and fills, flat, shaded and
 * textured, the four blend modes, into the frame being drawn. Not yet: lines,
 * the texture window, the mask bit, a texel's own semi-transparency bit (a
 * semi-transparent polygon blends all its texels), drawing to places that
 * aren't a whole frame (render to texture), and pictures a game puts in the
 * frame with image transfers (they show only if nothing was drawn after).
 *
 * Frames: the PS1 draws a frame into the drawing area (E3/E4) and shows
 * another part of its video memory (the display start). A frame is sent to
 * the helper when the drawing area moves elsewhere (a double-buffered game
 * starting its next frame) or, if it's the area on show, when the picture is
 * wanted (vout). The picture shown is the newest drawn frame whose area is
 * the one on show, read from GL's memory straight into the core's output.
 *
 * Textures: the PS1's are 4- or 8-bit with a color table (CLUT) or 15-bit, in
 * 256x256 texture pages of its 1024x512 video memory. Each (page, depth,
 * CLUT) in use gets a slot: a quarter of one of the hello.ntex 512x512 GL
 * textures (the fourth quarter is white, for untextured polygons, so they
 * need no texture change). A slot's 32x32 tiles are converted when a polygon
 * first uses them, and forgotten when the game writes over their source.
 *
 * Tests (qemu): PS1GL_SOFT=1 in the environment runs all of this without the
 * helper, with a small software stand-in for the chip (soft_draw).
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "gpu.h"
#include "gpu_timing.h"
#include "p1gl.h"

/* Unai's (fix_ps1.py) */
int unai_renderer_init(void);
void unai_renderer_finish(void);
void unai_renderer_notify_screen_change(const struct psx_gpu_screen *screen);
int unai_renderer_do_cmd_list(uint32_t *list, int count, uint32_t *ex_regs, int *cycles_sum, int *cycles_last,
                              int *last_cmd);
void unai_renderer_sync_ecmds(uint32_t *ecmds);
void unai_renderer_update_caches(int x, int y, int w, int h, int state_changed);
void unai_renderer_flush_queues(void);
void unai_renderer_set_interlace(int enable, int is_odd);
void unai_renderer_set_config(const struct rearmed_cbs *config);
/* the core's output (fix_ps1.py, libretro.c's vout_flip) */
extern int (*ps1gl_vout)(void *dest, int dstride, int w, int h, int bgr24);

int ps1gl_want;             /* the frontend: Renderer GPU (1; 2 read back), set before the game loads */
int ps1gl_on;               /* running */

#define M1D_PHYS 0x06000000u
#define M1D_BYTES (8u << 20)
#define M2D_PHYS 0x06800000u
#define M2D_BYTES (24u << 20)

static int soft_said;                   /* pictures left to Unai, said in the log */
static int soft_from;                   /* PS1GL_SOFT_FROM=n: the stand-in draws from picture n on (tests) */
static int sock = -1, soft, dry;       /* dry (PS1GL_SOFT=2): everything but drawing, for traces */
static pid_t helper;
static struct p1gl_hello hello;
static uint8_t *m1d, *m2d;
static p1gl_vertex *vbo_mem[2];
static uint8_t *tex_mem[P1GL_NTEX], *pic_mem[P1GL_NPIC];
/* direct display (retro.c: retro_direct_addr): the frontend's layer 1 shows GL's
   picture itself, through the display array window (m2w: the 2D memory at its
   address + 0x20000000, read and written in rows of 4096 bytes); each frame
   drawn into a picture the screen isn't showing */
static int direct;
static uint8_t *m2w;
static uint32_t pic_seq[P1GL_NPIC];     /* the frame last drawn in each, + 1 */
static int pic_x[P1GL_NPIC], pic_y[P1GL_NPIC];   /* its place in the PS1's video memory */
/* and the frame's size (the PS1's) and place in it (GL's), as last drawn */
static int pic_ow[P1GL_NPIC], pic_oh[P1GL_NPIC], pic_vx[P1GL_NPIC], pic_vy[P1GL_NPIC], pic_vw[P1GL_NPIC], pic_vh[P1GL_NPIC];
static int vx, vy;                      /* the frame's top left in the picture */
extern uint32_t retro_direct_addr;
extern uint8_t *retro_direct_ptr;
int retro_direct_ok(void);
int retro_direct_busy(uint32_t addr);
void retro_screen_rect(int w, int h, int *x0, int *y0, int *ow, int *oh);
static uint16_t lut[65536];             /* PS1 texel -> the chip's */
static uint16_t alpha_bit;              /* the chip's opaque bit */
#define KEY_OPAQUE 0x200                /* a slot of copied pixels: black is black, not see-through */
#define KEY_SUB 0x400                   /* a slot for subtract polygons: texels twice as bright (sub_color) */
static uint16_t twice[32768];           /* a PS1 texel, each color doubled (at most 31) */

/* this frame's draw calls */
static p1gl_vertex vbuf[P1GL_VMAX];
static struct p1gl_cmd cmds[P1GL_CMAX];
static int nv, ncmd, last_tex;
static int tgt_x, tgt_y;                /* the frame's place: the drawing area's top left */
static int vw = 320, vh = 240;          /* the picture's size (the last vout's) */

/* frames sent: their place and what became of them */
#define NSENT 8
static struct { int x, y; uint32_t seq; int done, pic; uint32_t loads; } sent[NSENT];
static uint32_t seq, seq_done, vbo_next;
static uint32_t loads;                  /* image transfers into the area on show, counted */

/* image transfers anywhere (the last NLOAD), so a frame's picture starts with
   what the game put in its area (a logo faded by a black polygon over it):
   copied into GL's picture before the frame is drawn */
#define NLOAD 32
static struct { int x, y, w, h; } ld[NLOAD];
static uint32_t load_gen, pic_gen[P1GL_NPIC];
static unsigned copied_px;

/* the PS1's drawing state */
static uint32_t e1;
static int da_x1, da_y1, da_x2 = 1024, da_y2 = 512, off_x, off_y;

static struct {
    unsigned load_quads, clipped;
    unsigned frames, prims, verts, calls, calls_max, tiles, evicted, skipped, lines, dropped, soft_shown;
    unsigned us_max, sent_frames;
    unsigned loads_n, loads_px, gone_tiles, gone_slots;   /* image transfers in; tiles and slots they made stale */
    unsigned tex_waits, lost, overwritten;                /* waits before texture changes; pictures not shown */
    unsigned crowded, slots_max, slots_now;               /* slots taken from this frame's polygons; slots a frame */
    unsigned tex_changes;
    unsigned pic_waits, pic_forced, direct_shown, hurries, loads_kept, loads_shown, sub_exact;           /* direct display: waits for a free picture; pictures shown */                                 /* draw calls with another texture than the one before */
    unsigned cpu0, cpu1;                                  /* the helper's CPU time at the first and last reply */
    long long us;
} st;

/* ---- the texture slots ---- */
#define NSLOT (P1GL_NTEX * 3)
static int nslot = 24;                  /* hello.ntex * 3 */
/* pal: the palette its tiles were made with (4- and 8-bit). A transfer over a
   palette only marks it for a look (pal_check): Mega Man Legends loads a block
   over its palettes about twice a frame, mostly the same data, and remaking
   whole slots each time was ~70 tiles a frame (qemu, 2026-12-14) */
static struct { uint32_t key; uint32_t used; uint64_t valid, need; int pal_check; uint16_t pal[256]; } slot[NSLOT];
static int last_slot = -1;
static uint32_t frame_no;

static void white_quarters(void)
{
    static uint16_t t[1024];
    for (int i = 0; i < 1024; i++) t[i] = lut[0x7fff];
    for (int k = 0; k < hello.ntex; k++)
        for (int ty = 8; ty < 16; ty++)
            for (int tx = 8; tx < 16; tx++) memcpy(tex_mem[k] + tx * 2048 + ty * 131072, t, 2048);
}

static void make_lut(int fmt)
{
    for (int t = 0; t < 65536; t++) {
        unsigned r = t & 31, g = t >> 5 & 31, b = t >> 10 & 31, a = (t & 0xffff) != 0;
        lut[t] = (uint16_t)(fmt == P1GL_FMT_ARGB1555 ? a << 15 | r << 10 | g << 5 | b : r << 11 | g << 6 | b << 1 | a);
    }
    alpha_bit = fmt == P1GL_FMT_ARGB1555 ? 0x8000 : 1;
    for (int t = 0; t < 32768; t++) {
        int r = (t & 31) * 2, g = (t >> 5 & 31) * 2, b = (t >> 10 & 31) * 2;
        twice[t] = (uint16_t)((r > 31 ? 31 : r) | (g > 31 ? 31 : g) << 5 | (b > 31 ? 31 : b) << 10);
    }
}

/* slot s's 32x32 tile (tx, ty), converted from the PS1's video memory */
static void convert_tile(int s, int tx, int ty)
{
    static uint16_t t[1024];
    uint32_t key = slot[s].key;
    int tp = key & 0xffff, clut = key >> 16;
    int px = (tp & 15) * 64, py = (tp >> 4 & 1) * 256, depth = tp >> 7 & 3;
    uint16_t opaque = tp & KEY_OPAQUE ? alpha_bit : 0;
    const uint16_t *vram = gpu.vram, *cl = vram + (clut >> 6 & 511) * 1024 + (clut & 63) * 16;
    for (int v = 0; v < 32; v++) {
        const uint16_t *row = vram + ((py + ty * 32 + v) & 511) * 1024;
        for (int u = 0; u < 32; u++) {
            int uu = tx * 32 + u, w;
            uint16_t c;
            if (depth == 0) w = row[(px + (uu >> 2)) & 1023], c = cl[w >> ((uu & 3) * 4) & 15];
            else if (depth == 1) w = row[(px + (uu >> 1)) & 1023], c = cl[w >> ((uu & 1) * 8) & 255];
            else c = row[(px + uu) & 1023];
            if ((tp & KEY_SUB) && (c & 0x7fff)) c = (uint16_t)((c & 0x8000) | twice[c & 0x7fff]);
            t[hello.tex_idx[v * 32 + u]] = lut[c] | opaque;
        }
    }
    int sx = (s % 3 & 1) * 256 + tx * 32, sy = (s % 3 >> 1) * 256 + ty * 32;
    memcpy(tex_mem[s / 3] + (sx >> 5) * 2048 + (sy >> 5) * 131072, t, 2048);
    st.tiles++;
}

/* the slot for (texture page, CLUT), its tiles under u0-u1, v0-v1 made ready */
static int use_slot(int tp, int clut, int u0, int u1, int v0, int v1)
{
    int depth = tp >> 7 & 3;
    uint32_t key = (uint32_t)(tp & (0x19f | KEY_OPAQUE | KEY_SUB)) | (depth < 2 ? (uint32_t)clut << 16 : 0);
    int s = last_slot;
    if (s < 0 || slot[s].key != key || !slot[s].used) {
        s = -1;
        for (int i = 0; i < nslot; i++)
            if (slot[i].used && slot[i].key == key) { s = i; break; }
        if (s < 0) {
            int old = 0;
            for (int i = 1; i < nslot; i++)
                if (slot[i].used < slot[old].used) old = i;
            if (slot[old].used) st.evicted++;
            /* one this frame's polygons use: those come out with this one's texels */
            if (slot[old].used == frame_no + 1) st.crowded++;
            s = old;
            slot[s].key = key, slot[s].valid = slot[s].need = 0, slot[s].pal_check = 1;
        }
        last_slot = s;
    }
    if (slot[s].used != frame_no + 1 && ++st.slots_now > st.slots_max) st.slots_max = st.slots_now;
    slot[s].used = frame_no + 1;
    if (u0 < 0) u0 = 0;
    if (v0 < 0) v0 = 0;
    if (u1 > 255) u1 = 255;
    if (v1 > 255) v1 = 255;
    for (int ty = v0 >> 5; ty <= v1 >> 5; ty++)
        for (int tx = u0 >> 5; tx <= u1 >> 5; tx++) slot[s].need |= 1ull << (ty * 8 + tx);
    return s;
}

/* the tiles this frame's polygons use, made from the video memory as it is
   now, at the frame's end (copies during the frame are in) */
static int tiles_pending(void)
{
    for (int s = 0; s < nslot; s++)
        if (slot[s].need && ((slot[s].need & ~slot[s].valid) || slot[s].pal_check)) return 1;
    return 0;
}
static void make_tiles(void)
{
    for (int s = 0; s < nslot; s++) {
        int tp = slot[s].key & 0xffff, clut = slot[s].key >> 16, depth = tp >> 7 & 3;
        if (slot[s].need && slot[s].pal_check && depth < 2) {
            const uint16_t *cl = gpu.vram + (clut >> 6 & 511) * 1024 + (clut & 63) * 16;
            size_t n = (depth ? 256 : 16) * 2;
            if (memcmp(slot[s].pal, cl, n)) {
                memcpy(slot[s].pal, cl, n);
                if (slot[s].valid) st.gone_slots++;
                slot[s].valid = 0;
            }
            slot[s].pal_check = 0;
        }
        uint64_t m = slot[s].need & ~slot[s].valid;
        slot[s].valid |= slot[s].need;
        slot[s].need = 0;
        for (int b = 0; m; b++, m >>= 1)
            if (m & 1) convert_tile(s, b & 7, b >> 3);
    }
}

static int overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void forget(int x, int y, int w, int h)
{
    for (int s = 0; s < nslot; s++) {
        if (!slot[s].used) continue;
        int tp = slot[s].key & 0xffff, clut = slot[s].key >> 16, depth = tp >> 7 & 3;
        int pw = depth == 0 ? 64 : depth == 1 ? 128 : 256;
        if (depth < 2 && overlap(x, y, w, h, (clut & 63) * 16, clut >> 6 & 511, depth ? 256 : 16, 1))
            slot[s].pal_check = 1;          /* looked at when the frame is sent (make_tiles) */
        if (!slot[s].valid) continue;
        int px = (tp & 15) * 64, py = (tp >> 4 & 1) * 256;
        if (!overlap(x, y, w, h, px, py, pw, 256)) continue;
        /* only the tiles under it: a texel is 1/4, 1/2 or 1 of a video memory pixel */
        int k = depth == 0 ? 4 : depth == 1 ? 2 : 1;
        int u0 = (x - px) * k, u1 = (x + w - px) * k - 1, v0 = y - py, v1 = y + h - py - 1;
        if (u0 < 0) u0 = 0;
        if (v0 < 0) v0 = 0;
        if (u1 > 255) u1 = 255;
        if (v1 > 255) v1 = 255;
        for (int ty = v0 >> 5; ty <= v1 >> 5; ty++)
            for (int tx = u0 >> 5; tx <= u1 >> 5; tx++) {
                st.gone_tiles += (slot[s].valid >> (ty * 8 + tx)) & 1;
                slot[s].valid &= ~(1ull << (ty * 8 + tx));
            }
    }
}

/* ---- sending frames ---- */
static int send_all(const void *b, size_t n)
{
    const uint8_t *p = b;
    while (n) {
        ssize_t r = send(sock, p, n, MSG_NOSIGNAL);
        if (r <= 0) return 0;
        p += r, n -= (size_t)r;
    }
    return 1;
}

static void stop(const char *why);
static void soft_draw(const struct p1gl_frame *f, int pic);
static int wait_for(uint32_t s);

/* the window address of picture p (its (0, 0)): tile column c of band b is at
   b * 131072 + c * 64 in rows of 4096 bytes */
static uint32_t pic_off(int p)
{
    uint32_t o = hello.pic_phys[p] - M2D_PHYS;
    return o / 131072 * 131072 + o % 131072 / 2048 * 64;
}
static uint32_t pic_addr(int p) { return 0x20000000u + M2D_PHYS + pic_off(p); }
/* the picture the next frame goes in: not on screen or about to be, not the one
   the last frame went in (it may yet be shown); the one that last had a frame of
   this place in the PS1's video memory if it can (what's there carries over,
   as in the PS1's own), else the longest unused */
static int pick_pic(void)
{
    if (!direct) return 0;
    int last = seq ? sent[(seq - 1) % NSENT].pic : -1;
    for (int tries = 0;; tries++) {
        int best = -1;
        for (int p = 0; p < hello.npic; p++) {
            if (p == last || retro_direct_busy(pic_addr(p))) continue;
            if (best < 0) best = p;
            else if ((pic_x[p] == tgt_x && pic_y[p] == tgt_y) != (pic_x[best] == tgt_x && pic_y[best] == tgt_y)) {
                if (pic_x[p] == tgt_x && pic_y[p] == tgt_y) best = p;
            } else if (pic_seq[p] < pic_seq[best]) best = p;
        }
        if (best >= 0) return best;
        /* all in use: the one about to be shown takes at the next vsync (8 ms) */
        if (tries == 0) st.pic_waits++;
        if (tries > 200) { st.pic_forced++; return last == 0 ? 1 : 0; }
        struct timespec ts = {0, 100000};
        nanosleep(&ts, NULL);
    }
}

/* the helper's replies come in order: one read (waiting up to ms), 1 if one came */
static int read_reply(int ms)
{
    struct pollfd p = {sock, POLLIN, 0};
    int r;
    do r = poll(&p, 1, ms); while (r < 0 && errno == EINTR);
    if (r == 0) return 0;
    if (r < 0) { stop("poll failed"); return -1; }
    struct p1gl_done d;
    size_t got = 0;
    while (got < sizeof d) {
        ssize_t n = recv(sock, (uint8_t *)&d + got, sizeof d - got, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { stop("the helper has gone"); return -1; }
        got += (size_t)n;
    }
    if (d.magic != P1GL_MAGIC) { stop("a wrong reply"); return -1; }
    int k = d.frame % NSENT;
    if (sent[k].seq == d.frame) sent[k].done = 1;
    seq_done = d.frame + 1;
    st.us += d.us;
    if (!st.cpu0) st.cpu0 = d.cpu_us ? d.cpu_us : 1;
    st.cpu1 = d.cpu_us;
    if (d.us > st.us_max) st.us_max = d.us;
    return 1;
}
static void drain(void)
{
    while (ps1gl_on && seq_done < seq && read_reply(0) > 0) {}
}
static int wait_for(uint32_t s)
{
    /* the helper sleeps in 10 ms ticks while the chip draws, unless told we wait */
    if (ps1gl_on && seq_done <= s && helper > 0 && read_reply(0) >= 0 && seq_done <= s) kill(helper, SIGUSR1), st.hurries++;
    while (ps1gl_on && seq_done <= s) {
        int r = read_reply(2000);
        if (r == 0) stop("the helper didn't answer in 2 s");
        if (r <= 0) return 0;
    }
    return ps1gl_on;
}


/* the video memory under the frame's area x0,y0-x1,y1 (the PS1's pixels) into
   picture p, scaled to its size, whole 32x32 tiles (partial ones read first) */
static void copy_in(int p, int x0, int y0, int x1, int y1, int ow, int oh)
{
    /* the frame's pixels px0-px1, py0-py1, at (vx, vy) in the picture */
    int px0 = x0 * vw / ow, py0 = y0 * vh / oh, px1 = (x1 * vw + ow - 1) / ow, py1 = (y1 * vh + oh - 1) / oh;
    if (px1 > vw) px1 = vw;
    if (py1 > vh) py1 = vh;
    int X0 = vx + px0, Y0 = vy + py0, X1 = vx + px1, Y1 = vy + py1;
    static uint16_t t[1024];
    const uint16_t *vram = gpu.vram;
    for (int ty = Y0 >> 5; ty * 32 < Y1; ty++)
        for (int tx = X0 >> 5; tx * 32 < X1; tx++) {
            uint8_t *dst = pic_mem[p] + tx * 2048 + ty * 131072;
            int whole = tx * 32 >= X0 && ty * 32 >= Y0 && tx * 32 + 32 <= X1 && ty * 32 + 32 <= Y1;
            if (!whole) memcpy(t, dst, 2048);
            for (int v = 0; v < 32; v++) {
                int Y = ty * 32 + v;
                if (Y < Y0 || Y >= Y1) continue;
                const uint16_t *row = vram + ((tgt_y + (Y - vy) * oh / vh) & 511) * 1024;
                for (int u = 0; u < 32; u++) {
                    int X = tx * 32 + u;
                    if (X < X0 || X >= X1) continue;
                    unsigned c = row[(tgt_x + (X - vx) * ow / vw) & 1023], g = c >> 5 & 31;
                    t[hello.pic_idx[v * 32 + u]] =
                        (uint16_t)((c & 31) << 11 | g << 6 | (g >> 4) << 5 | (c >> 10 & 31));
                }
            }
            memcpy(dst, t, 2048);
            copied_px += 1024;
        }
}
static void loads_in(int p, int ow, int oh)
{
    uint32_t n = load_gen - pic_gen[p];
    pic_gen[p] = load_gen;
    if (!n) return;
    int x0 = ow, y0 = oh, x1 = 0, y1 = 0;
    if (n > NLOAD) x0 = y0 = 0, x1 = ow, y1 = oh;
    else
        for (uint32_t i = load_gen - n; i != load_gen; i++) {
            int a = ld[i % NLOAD].x - tgt_x, b = ld[i % NLOAD].y - tgt_y;
            int c = a + ld[i % NLOAD].w, d = b + ld[i % NLOAD].h;
            if (a < 0) a = 0;
            if (b < 0) b = 0;
            if (c > ow) c = ow;
            if (d > oh) d = oh;
            if (a >= c || b >= d) continue;
            if (a < x0) x0 = a;
            if (b < y0) y0 = b;
            if (c > x1) x1 = c;
            if (d > y1) y1 = d;
        }
    if (x0 < x1 && y0 < y1) copy_in(p, x0, y0, x1, y1, ow, oh);
}

/* the images the game put in picture p's area since it was drawn: copied in
   (a still or "Now loading" put on show after the last frame: Soul Reaver's
   menus and Legends' loading came out half drawn or not at all when the
   video memory, which has none of GL's drawing, was shown instead; device,
   2026-12-14) */
static void loads_into(int p)
{
    int sx = tgt_x, sy = tgt_y, svx = vx, svy = vy, svw = vw, svh = vh;
    tgt_x = pic_x[p], tgt_y = pic_y[p], vx = pic_vx[p], vy = pic_vy[p], vw = pic_vw[p], vh = pic_vh[p];
    if (vw > 0 && vh > 0 && pic_ow[p] > 0 && pic_oh[p] > 0) loads_in(p, pic_ow[p], pic_oh[p]);
    tgt_x = sx, tgt_y = sy, vx = svx, vy = svy, vw = svw, vh = svh;
}

static void submit(void)
{
    if (!nv || !ps1gl_on) { nv = ncmd = 0; return; }
    /* this vertex buffer's last frame (two back) must be drawn */
    if (seq >= 2 && !wait_for(seq - 2)) return;
    /* and textures change only when the chip has finished with them: missing
       triangles on Legends' Servbots (device, 2026-12-14) */
    if (seq >= 1 && tiles_pending()) {
        if (seq_done < seq) st.tex_waits++;
        if (!wait_for(seq - 1)) return;
    }
    make_tiles();
    memcpy(vbo_mem[vbo_next], vbuf, (size_t)nv * sizeof *vbuf);
    int pic;
    {
        int ow = gpu.screen.hres > 0 ? gpu.screen.hres : 320, oh = gpu.screen.vres > 0 ? gpu.screen.vres : 240;
        if (direct) {                       /* drawn where the screen shows it, at its size */
            int a, b;
            retro_screen_rect(ow, oh, &vx, &vy, &a, &b);
            vw = a, vh = b;
        } else vx = vy = 0;
        pic = pick_pic();
        /* what the game loaded goes in once the frame before (maybe in this picture) is drawn */
        if (seq >= 1 && load_gen != pic_gen[pic] && !wait_for(seq - 1)) return;
        loads_in(pic, ow, oh);
    }
    struct p1gl_frame f = {P1GL_MAGIC, seq, (int16_t)vw, (int16_t)vh, (int16_t)gpu.screen.hres,
                           (int16_t)gpu.screen.vres, (uint16_t)vbo_next, (uint16_t)ncmd,
                           (int16_t)vx, (int16_t)vy, (uint16_t)pic, 0};
    if (f.ow <= 0 || f.oh <= 0) f.ow = 320, f.oh = 240;
    int k = seq % NSENT;
    sent[k].x = tgt_x, sent[k].y = tgt_y, sent[k].seq = seq, sent[k].done = 0, sent[k].loads = loads, sent[k].pic = pic;
    pic_seq[pic] = seq + 1, pic_x[pic] = tgt_x, pic_y[pic] = tgt_y;
    pic_ow[pic] = f.ow, pic_oh[pic] = f.oh, pic_vx[pic] = vx, pic_vy[pic] = vy, pic_vw[pic] = vw, pic_vh[pic] = vh;
    if (soft) {
        if (!dry && (int)frame_no >= soft_from) soft_draw(&f, pic);
        sent[k].done = 1;
        seq_done = seq + 1;
    } else if (!send_all(&f, sizeof f) || !send_all(cmds, (size_t)ncmd * sizeof *cmds)) {
        stop("sending failed");
        return;
    }
    st.sent_frames++;
    st.calls += (unsigned)ncmd;
    if ((unsigned)ncmd > st.calls_max) st.calls_max = (unsigned)ncmd;
    seq++;
    vbo_next ^= 1;
    nv = ncmd = 0;
}

/* ---- drawing commands ---- */
/* The PS1's subtract (B - F) has no GL ES 1.1 blend: the library has only
   glBlendFunc (no blend equation, no OES_blend_subtract). B x (1 - F) is the
   nearest, and B - F = B x (1 - F/B): on the dark-to-middling places
   shadows fall (B about 0.3-0.5), F doubled is close. Too dark on bright
   places, which shows less than a shadow gone (Legends' was invisible).
   Untextured: the vertex color doubled, here. Textured: the vertex color is
   already at most 1, so the texels are doubled instead (KEY_SUB slots). */
static void sub_color(p1gl_vertex *v, int n)
{
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 3; k++) v[i].c[k] = (uint8_t)(v[i].c[k] > 127 ? 255 : v[i].c[k] * 2);
}

static void push(p1gl_vertex *v, int n, int tex, int blend);
/* an untextured subtract, exactly, where the chip inverts (hello.invert):
   B - F = 1 - ((1 - B) + F), three passes of the same triangles (Legends'
   fades to black stopped at a third of the picture: device and qemu, 2026-12-14) */
static int sub_exact(p1gl_vertex *t, int n, int tex)
{
    if (!hello.invert) return 0;
    p1gl_vertex w[6];
    for (int i = 0; i < n; i++) w[i] = t[i], w[i].c[0] = w[i].c[1] = w[i].c[2] = w[i].c[3] = 255;
    push(w, n, tex, P1GL_INV);
    push(t, n, tex, P1GL_ADD);
    push(w, n, tex, P1GL_INV);
    st.sub_exact++;
    return 1;
}

static void push(p1gl_vertex *v, int n, int tex, int blend)
{
    if (nv + n > P1GL_VMAX) { st.dropped++; return; }
    if (!ncmd || cmds[ncmd - 1].tex != tex || cmds[ncmd - 1].blend != blend) {
        if (ncmd == P1GL_CMAX) { st.dropped++; return; }
        if (ncmd && cmds[ncmd - 1].tex != tex) st.tex_changes++;
        cmds[ncmd++] = (struct p1gl_cmd){(uint8_t)tex, (uint8_t)blend, 0, (uint32_t)nv, 0};
    }
    memcpy(vbuf + nv, v, (size_t)n * sizeof *v);
    nv += n;
    cmds[ncmd - 1].count += (uint32_t)n;
    st.verts += (unsigned)n;
}

/* is the drawing area a frame (not a small place drawn to be used as a texture)? */
static int area_is_frame(void)
{
    int w = gpu.screen.hres, h = gpu.screen.vres;
    if (w <= 0 || h <= 0) w = 320, h = 240;
    return da_x2 - da_x1 >= w - 16 && da_y2 - da_y1 >= h / 2 - 16;
}

/* before a drawing command: is the drawing area a frame, and if so, is it a
   new one? Decided here, not at E3 (E4, the area's size, comes after it). A
   move to a small place (a texture drawn on the fly, Legends does it each
   frame) doesn't end the frame being drawn; back to it, the frame goes on. */
static int frame_area(void)
{
    if (!area_is_frame()) {
        /* inside the frame being drawn: a clip window (Legends' mini-map), drawn unclipped for now */
        int sw = gpu.screen.hres > 0 ? gpu.screen.hres : 320, sh = gpu.screen.vres > 0 ? gpu.screen.vres : 240;
        if (da_x1 >= tgt_x && da_y1 >= tgt_y && da_x2 <= tgt_x + sw && da_y2 <= tgt_y + sh) {
            st.clipped++;
            return 1;
        }
        return 0;
    }
    if (da_x1 != tgt_x || da_y1 != tgt_y) {
        submit();
        tgt_x = da_x1, tgt_y = da_y1;
    }
    return 1;
}

static inline int sx11(uint32_t w) { return (int)(w << 21) >> 21; }

/* n (3 or 4) vertices from a polygon's words: p0 is the command word */
static void polygon(const uint32_t *p, int cmd)
{
    int textured = cmd & 4, quad = cmd & 8, shaded = cmd & 0x10, semi = cmd & 2, raw = cmd & 1;
    int nvx = quad ? 4 : 3, step = 1 + (textured ? 1 : 0) + (shaded ? 1 : 0);
    p1gl_vertex v[4];
    int u0 = 255, u1 = 0, v0 = 255, v1 = 0, tp = (int)(e1 & 0x9ff), clut = 0;
    uint32_t col = p[0];
    for (int i = 0; i < nvx; i++) {
        const uint32_t *q = p + (i == 0 ? 0 : i * step);
        if (shaded && i) col = q[0];
        uint32_t xy = q[1];
        v[i].x = (int16_t)(sx11(xy) + off_x - tgt_x), v[i].y = (int16_t)(sx11(xy >> 16) + off_y - tgt_y);
        int c[3] = {(int)(col & 255), (int)(col >> 8 & 255), (int)(col >> 16 & 255)};
        for (int k = 0; k < 3; k++) {
            if (textured) c[k] = raw ? 255 : c[k] * 2 > 255 ? 255 : c[k] * 2;
            v[i].c[k] = (uint8_t)c[k];
        }
        if (textured) {
            uint32_t uv = q[2];
            int u = (int)(uv & 255), vv = (int)(uv >> 8 & 255);
            if (i == 0) clut = (int)(uv >> 16);
            if (i == 1) tp = (int)(uv >> 16);
            v[i].u = (int16_t)u, v[i].v = (int16_t)vv;
            if (u < u0) u0 = u;
            if (u > u1) u1 = u;
            if (vv < v0) v0 = vv;
            if (vv > v1) v1 = vv;
        }
    }
    if (textured) e1 = (e1 & ~0x9ffu) | (uint32_t)(tp & 0x9ff);
    int mode = semi ? 1 + (tp >> 5 & 3) : P1GL_OPAQUE;
    if (mode == 1 + 2) mode = P1GL_SUB;                       /* the PS1's 2 is B - F */
    else if (mode == 1 + 3) mode = P1GL_QUARTER;
    else if (mode == 1 + 1) mode = P1GL_ADD;
    int a = mode == P1GL_AVG ? 128 : mode == P1GL_QUARTER ? 64 : 255;
    int tex = last_tex, ox = 0, oy = 0;
    if (textured) {
        int s = use_slot(tp | (mode == P1GL_SUB ? KEY_SUB : 0), clut, u0, u1, v0, v1);
        tex = s / 3, ox = (s % 3 & 1) * 256, oy = (s % 3 >> 1) * 256;
    } else ox = oy = 384, u0 = 0;
    for (int i = 0; i < nvx; i++) {
        v[i].c[3] = (uint8_t)a;
        if (textured) v[i].u = (int16_t)(v[i].u + ox), v[i].v = (int16_t)(v[i].v + oy);
        else v[i].u = (int16_t)ox, v[i].v = (int16_t)oy;
    }
    last_tex = tex;
    p1gl_vertex t[6] = {v[0], v[1], v[2], v[1], v[3], v[2]};
    if (mode == P1GL_SUB && !textured && sub_exact(t, quad ? 6 : 3, tex)) { st.prims++; return; }
    if (mode == P1GL_SUB && !textured) sub_color(t, quad ? 6 : 3);
    push(t, quad ? 6 : 3, tex, mode);
    st.prims++;
}

/* a rectangle: x, y, w, h in the frame's pixels; textured: u, v, the CLUT */
static void rect(int x, int y, int w, int h, uint32_t col, int textured, int semi, int raw, int u, int v, int clut,
                 int abs)
{
    if (w <= 0 || h <= 0) return;
    int tp = (int)(e1 & 0x9ff);
    int mode = semi ? 1 + (tp >> 5 & 3) : P1GL_OPAQUE;
    if (mode == 3) mode = P1GL_SUB;
    else if (mode == 4) mode = P1GL_QUARTER;
    else if (mode == 2) mode = P1GL_ADD;
    int a = mode == P1GL_AVG ? 128 : mode == P1GL_QUARTER ? 64 : 255;
    int c[3] = {(int)(col & 255), (int)(col >> 8 & 255), (int)(col >> 16 & 255)};
    int tex = last_tex, ox = 384, oy = 384, uw = 0, vh2 = 0;
    if (textured) {
        int s = use_slot(tp | (mode == P1GL_SUB ? KEY_SUB : 0), clut, u, u + w - 1, v, v + h - 1);
        tex = s / 3, ox = (s % 3 & 1) * 256 + u, oy = (s % 3 >> 1) * 256 + v, uw = w, vh2 = h;
        for (int k = 0; k < 3; k++) c[k] = raw ? 255 : c[k] * 2 > 255 ? 255 : c[k] * 2;
    }
    if (!abs) x += off_x, y += off_y;
    x -= tgt_x, y -= tgt_y;
    p1gl_vertex q[4];
    for (int i = 0; i < 4; i++) {
        int dx = i & 1, dy = i >> 1;
        q[i].x = (int16_t)(x + dx * w), q[i].y = (int16_t)(y + dy * h);
        q[i].u = (int16_t)(ox + dx * uw), q[i].v = (int16_t)(oy + dy * vh2);
        q[i].c[0] = (uint8_t)c[0], q[i].c[1] = (uint8_t)c[1], q[i].c[2] = (uint8_t)c[2], q[i].c[3] = (uint8_t)a;
    }
    last_tex = tex;
    p1gl_vertex t[6] = {q[0], q[1], q[2], q[1], q[3], q[2]};
    if (mode == P1GL_SUB && !textured && sub_exact(t, 6, tex)) { st.prims++; return; }
    if (mode == P1GL_SUB && !textured) sub_color(t, 6);
    push(t, 6, tex, mode);
    st.prims++;
}

/* pixels the game copied into the frame being drawn (a logo, a still, a
   movie frame): drawn where they are, in order with the polygons, from a slot
   that reads them as a 15-bit texture page */
static void load_quad(int x, int y, int w, int h)
{
    int x1 = x + w, y1 = y + h;
    if (x < da_x1) x = da_x1;
    if (y < da_y1) y = da_y1;
    if (x1 > da_x2) x1 = da_x2;
    if (y1 > da_y2) y1 = da_y2;
    for (int py = y; py < y1;) {
        int pe = (py & 256) + 256 < y1 ? (py & 256) + 256 : y1;
        for (int px = x; px < x1;) {
            int page = px >> 6, xe = page * 64 + 256 < x1 ? page * 64 + 256 : x1;
            int u0 = px - page * 64, v0 = py & 255, pw = xe - px, ph = pe - py;
            int s = use_slot(page | (py >> 8 & 1) << 4 | 2 << 7 | KEY_OPAQUE, 0, u0, u0 + pw - 1, v0, v0 + ph - 1);
            int ox = (s % 3 & 1) * 256 + u0, oy = (s % 3 >> 1) * 256 + v0;
            p1gl_vertex q[4];
            for (int i = 0; i < 4; i++) {
                int dx = i & 1, dy = i >> 1;
                q[i] = (p1gl_vertex){(int16_t)(px - tgt_x + dx * pw), (int16_t)(py - tgt_y + dy * ph),
                                     (int16_t)(ox + dx * pw), (int16_t)(oy + dy * ph), {255, 255, 255, 255}};
            }
            p1gl_vertex t[6] = {q[0], q[1], q[2], q[1], q[3], q[2]};
            last_tex = s / 3;
            push(t, 6, s / 3, P1GL_OPAQUE);
            st.load_quads++;
            px = xe;
        }
        py = pe;
    }
}

static void set_e(uint32_t w)
{
    switch (w >> 24) {
    case 0xE1: e1 = w; break;
    case 0xE3: da_x1 = (int)(w & 0x3ff), da_y1 = (int)(w >> 10 & 0x3ff); break;
    case 0xE4: da_x2 = (int)(w & 0x3ff) + 1, da_y2 = (int)(w >> 10 & 0x3ff) + 1; break;
    case 0xE5: off_x = sx11(w), off_y = sx11(w >> 11); break;
    }
}

/* PS1GL_TRACE=a,b (tests): what each picture from a to b came from */
static int trace_a = -1, trace_b = -1;
/* and on the device: a screenshot asks for the next two pictures, 600 lines
   at most (Legends' "Now loading" missing there and not under qemu,
   2026-12-14: what the game drew, to compare) */
int ps1gl_trace_req;
static int trace_left = -1;             /* lines left (-1: no limit) */
static int tracing(void)
{
    if ((int)frame_no < trace_a || (int)frame_no > trace_b || !trace_left) return 0;
    if (trace_left > 0) trace_left--;
    return 1;
}
#define TRACE(...) do { if (tracing()) fprintf(stderr, __VA_ARGS__), fflush(stderr); } while (0)

static int gl_do_cmd_list(uint32_t *list, int list_len, uint32_t *ex_regs, int *cycles_sum_out, int *cycles_last,
                          int *last_cmd)
{
    int sum = 0, cyc = *cycles_last;
    uint32_t cmd = 0, len;
    uint32_t *start = list, *end = list + list_len;
    for (; list < end; list += 1 + len) {
        cmd = list[0] >> 24;
        len = cmd_lengths[cmd];
        if (list + 1 + len > end) { cmd = (uint32_t)-1; break; }
        int frame = cmd == 0x02 || (cmd >= 0x20 && cmd < 0x80) ? frame_area() : 0;
        if (tracing()) {
            fprintf(stderr, "ps1gl %u:    ", frame_no);
            for (uint32_t i = 0; i <= len && i < 12; i++) fprintf(stderr, " %08x", list[i]);
            fprintf(stderr, "%s\n", frame || cmd >= 0xe0 ? "" : " (not a frame)");
        }
        switch (cmd) {
        case 0x02: {
            int x = (int)(list[1] & 0x3f0), y = (int)(list[1] >> 16 & 0x1ff);
            int w = (int)((list[2] & 0x3ff) + 15) & ~15, h = (int)(list[2] >> 16 & 0x1ff);
            int sw = gpu.screen.hres > 0 ? gpu.screen.hres : 320, sh = gpu.screen.vres > 0 ? gpu.screen.vres : 240;
            /* a screen-sized fill somewhere else: the next frame's clear, before its area is set */
            if (w >= sw - 16 && h >= sh / 2 - 16 && !overlap(x, y, w, h, tgt_x, tgt_y, sw, sh)) {
                submit();
                tgt_x = x, tgt_y = y;
                frame = 1;
            }
            if (frame && overlap(x, y, w, h, tgt_x, tgt_y, da_x2 - da_x1, da_y2 - da_y1))
                rect(x, y, w, h, list[0], 0, 0, 0, 0, 0, 0, 1);
            else st.skipped++;
            gput_sum(sum, cyc, gput_fill(w, h));
        } break;
        case 0x20 ... 0x3F:
            if (frame) polygon(list, (int)cmd);
            else st.skipped++;
            gput_sum(sum, cyc, cmd & 4 ? gput_poly_base_t() : gput_poly_base());
            break;
        case 0x40 ... 0x47: case 0x50 ... 0x57:
            st.lines++;
            gput_sum(sum, cyc, gput_line(0));
            break;
        case 0x48 ... 0x4F: case 0x58 ... 0x5F: {
            int g = cmd >= 0x58;
            uint32_t n = 1, *p = &list[2];
            for (;;) {
                p += g ? 2 : 1;
                n++;
                if (p >= end) { cmd = (uint32_t)-1; goto out; }
                if ((*p & 0xf000f000u) == 0x50005000u) break;
            }
            len += (n - 2) * (g ? 2 : 1);
            st.lines++;
            gput_sum(sum, cyc, gput_line(0));
        } break;
        case 0x60 ... 0x7F: {
            int textured = cmd & 4, size = cmd >> 3 & 3, w, h;
            uint32_t xy = list[1];
            if (size == 0) w = (int)(list[textured ? 3 : 2] & 0x3ff), h = (int)(list[textured ? 3 : 2] >> 16 & 0x1ff);
            else w = h = size == 1 ? 1 : size == 2 ? 8 : 16;
            if (frame) {
                uint32_t uv = textured ? list[2] : 0;
                rect(sx11(xy), sx11(xy >> 16), w, h, list[0], textured, cmd & 2, cmd & 1, (int)(uv & 255),
                     (int)(uv >> 8 & 255), (int)(uv >> 16), 0);
            } else st.skipped++;
            gput_sum(sum, cyc, gput_sprite(w, h));
        } break;
        case 0x1F: case 0x80 ... 0xDF:
            goto out;                   /* gpulib's */
        case 0xE1 ... 0xE6:
            ex_regs[cmd & 7] = list[0];
            set_e(list[0]);
            break;
        }
    }
out:
    ex_regs[1] = (ex_regs[1] & ~0x1ffu) | (e1 & 0x1ff);
    *cycles_sum_out += sum;
    *cycles_last = cyc;
    *last_cmd = (int)cmd;
    return (int)(list - start);
}

/* ---- the picture ---- */
static int pic_rows;                    /* GL's picture is rows of 32 inside each tile (hello.pic_idx) */
static void read_picture_1to1(int pic, uint8_t *dest, int dstride, int w, int h);
static void read_picture(int pic, uint8_t *dest, int dstride, int w, int h)
{
    if (w == vw && h == vh) { read_picture_1to1(pic, dest, dstride, w, h); return; }
    /* drawn smaller (vw x vh): read into the top left, then stretched in place
       from the bottom right (each pixel lands at or after where it's read) */
    read_picture_1to1(pic, dest, dstride, vw, vh);
    static uint16_t line[640];
    static int xmap[640];
    for (int x = 0; x < w; x++) xmap[x] = x * vw / w;
    for (int y = h - 1; y >= 0; y--) {
        const uint16_t *src = (const uint16_t *)(dest + (y * vh / h) * dstride);
        for (int x = 0; x < w; x++) line[x] = src[xmap[x]];
        memcpy(dest + y * dstride, line, (size_t)w * 2);
    }
}
static void read_picture_1to1(int pic, uint8_t *dest, int dstride, int w, int h)
{
    /* a whole tile at a time (the chip's memory isn't cached: read in bursts),
       then each pixel from its measured place in it */
    const uint8_t *base = pic_mem[pic];
    const uint16_t *idx = hello.pic_idx;
    static uint16_t t[1024];
    if (pic_rows) {                         /* rows of 32 in each tile (the Caanoo's): copied as they are */
        for (int y = 0; y < h; y++) {
            uint8_t *o = dest + y * dstride;
            const uint8_t *row = base + (y >> 5) * 131072 + (y & 31) * 64;
            for (int tx = 0; tx * 32 < w; tx++)
                memcpy(o + tx * 64, row + tx * 2048, (size_t)(w - tx * 32 < 32 ? w - tx * 32 : 32) * 2);
        }
        return;
    }
    for (int ty = 0; ty * 32 < h; ty++) {
        int rows = h - ty * 32 < 32 ? h - ty * 32 : 32;
        for (int tx = 0; tx * 32 < w; tx++) {
            int n = w - tx * 32 < 32 ? w - tx * 32 : 32;
            memcpy(t, base + tx * 2048 + ty * 131072, 2048);
            for (int v = 0; v < rows; v++) {
                uint16_t *o = (uint16_t *)(dest + (ty * 32 + v) * dstride) + tx * 32;
                const uint16_t *ix = idx + v * 32;
                for (int i = 0; i < n; i++) o[i] = t[ix[i]];
            }
        }
    }
}

static void log_stats(void)
{
    if (!st.frames) return;
    fprintf(stderr, "GPU renderer: %u pictures, %u frames drawn; a frame: %u polygons, %u draw calls (most %u), "
           "the helper %.1f ms (most %.1f); %u texture tiles made, %u slots reused; skipped: %u off the frame, "
           "%u lines, %u over the limits; %u pictures from video memory, %u KB copied in from it, %u copies drawn; "
           "%u image transfers (%u KB), which made %u tiles stale and changed %u palettes in use; "
           "%u waits before texture changes; %u pictures drawn over (the last one shown again); "
           "texture slots: %u in one frame at most, %u taken from polygons of the same frame; %u texture changes a frame; "
           "the helper's CPU %.1f ms a frame; direct display: %u pictures shown, %u waits for a free picture, "
           "%u drawn over one in use; %u waits for the helper; %u images kept for a picture, %u put in one on show; %u subtracts exact\n",
           st.frames, st.sent_frames, st.sent_frames ? st.prims / st.sent_frames : 0,
           st.sent_frames ? st.calls / st.sent_frames : 0, st.calls_max,
           st.sent_frames ? st.us / 1000.0 / st.sent_frames : 0, st.us_max / 1000.0, st.tiles, st.evicted,
           st.skipped, st.lines, st.dropped, st.soft_shown, copied_px * 2 / 1024, st.load_quads,
           st.loads_n, st.loads_px * 2 / 1024, st.gone_tiles, st.gone_slots, st.tex_waits, st.overwritten,
           st.slots_max, st.crowded, st.sent_frames ? st.tex_changes / st.sent_frames : 0, st.sent_frames > 1 ? (st.cpu1 - st.cpu0) / 1000.0 / (st.sent_frames - 1) : 0,
           st.direct_shown, st.pic_waits, st.pic_forced, st.hurries, st.loads_kept, st.loads_shown, st.sub_exact);
    copied_px = 0;
    memset(&st, 0, sizeof st);
    fflush(stderr);
}


static int vout(void *dest, int dstride, int w, int h, int bgr24)
{
    if (!ps1gl_on) return 0;
    frame_no++;
    if (ps1gl_trace_req > 0) {
        trace_a = (int)frame_no, trace_b = (int)frame_no + ps1gl_trace_req, trace_left = 600, ps1gl_trace_req = 0;
        fprintf(stderr, "GPU renderer: the next pictures' drawing, for the screenshot (direct %d, pictures %d %d %d %d "
                "for %u %u %u %u, last sent %u, done %u)\n", direct, pic_x[0] | pic_y[0] << 16, pic_x[1] | pic_y[1] << 16,
                pic_x[2] | pic_y[2] << 16, pic_x[3] | pic_y[3] << 16, pic_seq[0], pic_seq[1], pic_seq[2], pic_seq[3],
                seq, seq_done);
    }
    TRACE("ps1gl %u: shown %d,%d %dx%d%s; drawing at %d,%d (area %d,%d-%d,%d) %d vertices waiting; "
          "sent %u, loads %u, prims %u skipped %u\n", frame_no, gpu.screen.src_x, gpu.screen.src_y, w, h,
          bgr24 ? " 24-bit" : "", tgt_x, tgt_y, da_x1, da_y1, da_x2, da_y2, nv, seq, loads, st.prims, st.skipped);
    st.frames++;
    st.slots_now = 0;
    if (st.frames == 600) log_stats();
    /* wider or taller than GL's 320 x 240 (Spyro: 512 x 240) drawn smaller, and
       stretched back when read: Spyro showed nothing (device, 2026-12-14) */
    if (w > 640 || h > 512 || bgr24) {
        if (soft_said++ < 3) fprintf(stderr, "GPU renderer: picture %u is %dx%d%s: left to Unai\n", frame_no, w, h, bgr24 ? " 24-bit" : "");
        st.soft_shown++;
        return 0;
    }
    vw = w > 320 ? 320 : w, vh = h > 240 ? 240 : h;
    int x = gpu.screen.src_x, y = gpu.screen.src_y;
    if (nv && tgt_x == x && tgt_y == y) submit();
    if (!ps1gl_on) return 0;
    drain();
    /* the newest frame drawn for the area on show */
    int best = -1;
    for (int i = 0; i < NSENT; i++) {
        uint32_t s = seq - 1 - (uint32_t)i;
        if (seq < (uint32_t)i + 1) break;
        int k = s % NSENT;
        if (sent[k].seq == s && sent[k].x == x && sent[k].y == y) { best = k; break; }
    }
    /* the game put a picture there itself since (a movie, a still): into GL's */
    if (best >= 0 && loads != sent[best].loads) {
        int p = sent[best].pic;
        if (!wait_for(sent[best].seq)) return 0;
        if (pic_seq[p] == sent[best].seq + 1) {
            loads_into(p);
            sent[best].loads = loads;
            st.loads_shown++;
        }
    }
    /* none, or drawn over since: the video memory's */
    if (best < 0 || loads != sent[best].loads) {
        TRACE("ps1gl %u:   video memory's (%s)\n", frame_no, best < 0 ? "no frame drawn there" : "loaded since");
        /* why: Spyro showed none of its frames (device, 2026-12-14) */
        if (soft_said < 6 && frame_no > 300) {
            soft_said++;
            uint32_t l = seq ? (seq - 1) % NSENT : 0;
            fprintf(stderr, "GPU renderer: picture %u (%dx%d at %d,%d) from video memory: %s; the last frame sent was "
                    "for %d,%d, %u frames sent; drawing now at %d,%d (area %d,%d-%d,%d), %d vertices waiting\n",
                    frame_no, w, h, x, y, best < 0 ? "no frame drawn there" : "the game loaded an image there since",
                    seq ? sent[l].x : -1, seq ? sent[l].y : -1, seq, tgt_x, tgt_y, da_x1, da_y1, da_x2, da_y2, nv);
        }
        st.soft_shown++;
        return 0;
    }
    TRACE("ps1gl %u:   frame %u\n", frame_no, sent[best].seq);
    if (!wait_for(sent[best].seq)) return 0;
    /* the helper found it in neither picture, or a frame two on (the same picture)
       has been sent since: the last picture shown stays */
    int p = sent[best].pic;
    if (direct) {
        static uint32_t last_addr;
        static uint8_t *last_ptr;
        if (pic_seq[p] != sent[best].seq + 1) {     /* drawn over since: the last one again */
            st.overwritten++;
            if (!last_addr) return 0;
        } else {
            last_addr = pic_addr(p), last_ptr = soft ? pic_mem[p] : m2w + pic_off(p);
            st.direct_shown++;
        }
        retro_direct_addr = last_addr, retro_direct_ptr = last_ptr;
        return 1;
    }
    if (pic_seq[p] != sent[best].seq + 1) { st.overwritten++; return 1; }   /* a newer frame's in it */
    read_picture(p, dest, dstride, w, h);
    return 1;
}

/* ---- starting and stopping ---- */
static void stop(const char *why)
{
    if (!ps1gl_on) return;
    fprintf(stderr, "GPU renderer: stopped (%s); Unai draws from here on\n", why);
    log_stats();
    ps1gl_on = 0;
    ps1gl_vout = 0;
    if (sock >= 0) close(sock), sock = -1;
    if (helper > 0) {
        int stt;
        for (int i = 0; i < 100 && waitpid(helper, &stt, WNOHANG) == 0; i++) usleep(10000);
        if (waitpid(helper, &stt, WNOHANG) == 0) kill(helper, SIGKILL), waitpid(helper, &stt, 0);
        helper = 0;
    }
}

static int map_memory(void)
{
    if (soft) {
        m1d = calloc(1, M1D_BYTES), m2d = calloc(1, M2D_BYTES);
        if (!m1d || !m2d) return 0;
        hello.fmt = P1GL_FMT_RGBA5551;
        hello.vbo_phys[0] = M1D_PHYS + 0x100000, hello.vbo_phys[1] = M1D_PHYS + 0x200000;
        hello.ntex = P1GL_NTEX;             /* four across each 2 MB (16 bands of 32 rows) */
        for (int i = 0; i < P1GL_NTEX; i++)
            hello.tex_phys[i] = M2D_PHYS + 0x400000 + (uint32_t)(i / 4) * 0x200000 + (uint32_t)(i % 4) * 16 * 2048;
        hello.npic = P1GL_NPIC;
        hello.invert = !(getenv("PS1GL_SOFT_NOINV") && *getenv("PS1GL_SOFT_NOINV") == '1');
        for (int i = 0; i < P1GL_NPIC; i++) hello.pic_phys[i] = M2D_PHYS + (uint32_t)i * 0x100000;
        for (int k = 0; k < 1024; k++) hello.pic_idx[k] = hello.tex_idx[k] = p1gl_def_idx(k & 31, k >> 5);
        /* tests: PS1GL_SOFT_ORDER=1 another order inside a tile; =2 the Caanoo's
           (pictures in rows of 32, textures as guessed: device, 2026-12-14) */
        const char *ord = getenv("PS1GL_SOFT_ORDER");
        if (ord && *ord == '1')
            for (int k = 0; k < 1024; k++) {
                int x = k & 31, y = k >> 5;
                hello.pic_idx[k] = hello.tex_idx[k] = (uint16_t)((x & 3) | (y & 3) << 2 | (x >> 2) << 4 | (y >> 2) << 7);
            }
        if (ord && *ord == '2')
            for (int k = 0; k < 1024; k++) hello.pic_idx[k] = (uint16_t)k;
    } else {
        int fd = open("/dev/mem", O_RDWR | O_SYNC);
        if (fd < 0) return 0;
        m1d = mmap(0, M1D_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, M1D_PHYS);
        m2d = mmap(0, M2D_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, M2D_PHYS);
        m2w = mmap(0, M2D_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x20000000 + M2D_PHYS);
        if (m2w == MAP_FAILED) m2w = NULL;
        close(fd);
        if (m1d == MAP_FAILED || m2d == MAP_FAILED) return 0;
    }
    for (int i = 0; i < 2; i++) vbo_mem[i] = (p1gl_vertex *)(m1d + (hello.vbo_phys[i] - M1D_PHYS));
    if (hello.npic < 1 || hello.npic > P1GL_NPIC) return 0;
    for (int i = 0; i < hello.npic; i++) {
        if (hello.pic_phys[i] < M2D_PHYS || hello.pic_phys[i] - M2D_PHYS + 8 * 131072 > M2D_BYTES) return 0;
        pic_mem[i] = m2d + (hello.pic_phys[i] - M2D_PHYS);
    }
    if (hello.ntex < 8 || hello.ntex > P1GL_NTEX) return 0;
    for (int i = 0; i < hello.ntex; i++) tex_mem[i] = m2d + (hello.tex_phys[i] - M2D_PHYS);
    nslot = hello.ntex * 3;
    return 1;
}

static void start(void)
{
    const char *e = getenv("PS1GL_SOFT"), *tr = getenv("PS1GL_TRACE");
    if (tr) sscanf(tr, "%d,%d", &trace_a, &trace_b);
    soft = e && (*e == '1' || *e == '2');
    dry = e && *e == '2';
    soft_from = getenv("PS1GL_SOFT_FROM") ? atoi(getenv("PS1GL_SOFT_FROM")) : 0;
    long t0 = (long)time(0);
    if (!soft) {
        char exe[256], path[300], arg[16];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (n <= 0) { fprintf(stderr, "GPU renderer: where am I? (%d)\n", errno); return; }
        exe[n] = 0;
        char *slash = strrchr(exe, '/');
        if (slash) *slash = 0;
        snprintf(path, sizeof path, "%s/ps1gpu.bin", slash ? exe : ".");
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) { fprintf(stderr, "GPU renderer: no socket (%d)\n", errno); return; }
        snprintf(arg, sizeof arg, "%d", sv[1]);
        fflush(stderr);
        helper = vfork();
        if (helper == 0) {
            close(sv[0]);
            execl(path, "ps1gpu.bin", arg, (char *)0);
            _exit(127);
        }
        close(sv[1]);
        fcntl(sv[0], F_SETFD, FD_CLOEXEC);   /* a restart (exec) mustn't keep the helper waiting */
        if (helper < 0) { close(sv[0]); fprintf(stderr, "GPU renderer: no helper (%d)\n", errno); return; }
        sock = sv[0];
        ps1gl_on = 1;                   /* for stop() */
        struct pollfd p = {sock, POLLIN, 0};
        size_t got = 0;
        while (got < sizeof hello) {
            if (poll(&p, 1, 10000) <= 0) { stop("the helper didn't start in 10 s"); return; }
            ssize_t r = recv(sock, (uint8_t *)&hello + got, sizeof hello - got, 0);
            if (r <= 0) { stop("the helper ended"); return; }
            got += (size_t)r;
        }
        if (hello.magic != P1GL_MAGIC || !hello.ok) { hello.msg[79] = 0; stop(hello.msg); return; }
    }
    if (!map_memory()) { ps1gl_on = 1; stop("the chip's memory won't map"); return; }
    make_lut(hello.fmt);
    white_quarters();
    pic_rows = 1;
    for (int k = 0; k < 1024; k++) pic_rows &= hello.pic_idx[k] == k;
    /* shown straight from GL's pictures: the device's display controller reads
       the 2D memory in rows of 32 a tile (as GL draws it), with three pictures
       or more; PS1GL_DIRECT=0 reads them back instead. Tests: PS1GL_SOFT_DIRECT=1 */
    {
        const char *d = getenv("PS1GL_DIRECT"), *sd = getenv("PS1GL_SOFT_DIRECT");
        direct = pic_rows && hello.npic >= 3 &&
                 (soft ? sd && *sd == '1' : m2w && retro_direct_ok() && ps1gl_want == 1 && !(d && *d == '0'));
    }
    memset(slot, 0, sizeof slot);
    memset(sent, 0, sizeof sent);
    seq = seq_done = vbo_next = 0;
    memset(pic_gen, 0, sizeof pic_gen), memset(pic_seq, 0, sizeof pic_seq);
    nv = ncmd = 0;
    ps1gl_on = 1;
    ps1gl_vout = vout;
    fprintf(stderr, "GPU renderer: on (%s); textures %s, %d of them; vertex buffers at %08x %08x; %d pictures, "
           "%s; subtract %s; %ld s\n", soft ? "software stand-in, for tests" : "helper ps1gpu.bin",
           hello.fmt == P1GL_FMT_ARGB1555 ? "ARGB1555" : "RGBA5551", hello.ntex, (unsigned)hello.vbo_phys[0],
           (unsigned)hello.vbo_phys[1], hello.npic,
           direct ? "shown by the display itself (direct)" : "read back for the screen",
           hello.invert ? "exact (three passes)" : "approximated", (long)time(0) - t0);
}

/* ---- gpulib's calls ---- */
int renderer_init(void)
{
    int r = unai_renderer_init();
    if (ps1gl_want && !ps1gl_on) start();
    return r;
}
void renderer_finish(void)
{
    stop("the game ended");
    unai_renderer_finish();
}
void renderer_notify_screen_change(const struct psx_gpu_screen *screen) { unai_renderer_notify_screen_change(screen); }
int renderer_do_cmd_list(uint32_t *list, int count, uint32_t *ex_regs, int *cycles_sum, int *cycles_last, int *last_cmd)
{
    if (ps1gl_on) return gl_do_cmd_list(list, count, ex_regs, cycles_sum, cycles_last, last_cmd);
    return unai_renderer_do_cmd_list(list, count, ex_regs, cycles_sum, cycles_last, last_cmd);
}
void renderer_sync_ecmds(uint32_t *ecmds)
{
    if (ps1gl_on)
        for (int i = 1; i <= 6; i++) set_e(ecmds[i]);
    unai_renderer_sync_ecmds(ecmds);
}
void renderer_update_caches(int x, int y, int w, int h, int state_changed)
{
    if (ps1gl_on) {
        st.loads_n++, st.loads_px += (unsigned)(w * h);
        forget(x, y, w, h);
        int sw = gpu.screen.hres > 0 ? gpu.screen.hres : 320, sh = gpu.screen.vres > 0 ? gpu.screen.vres : 240;
        if (overlap(x, y, w, h, gpu.screen.src_x, gpu.screen.src_y, sw, sh)) loads++;
        TRACE("ps1gl %u:     load %d,%d %dx%d\n", frame_no, x, y, w, h);
        if (w >= 1024 && h >= 512) {
            /* all of it (a save state loaded): the next frames start from it */
            ld[load_gen % NLOAD].x = x, ld[load_gen % NLOAD].y = y, ld[load_gen % NLOAD].w = w, ld[load_gen % NLOAD].h = h;
            load_gen++;
        } else if (overlap(x, y, w, h, da_x1, da_y1, da_x2 - da_x1, da_y2 - da_y1) && frame_area())
            load_quad(x, y, w, h);
        else {
            /* not in the frame being drawn: kept, for the next frame there (or the
               one on show) to start from, if it's on a picture's area or the screen's */
            int near = overlap(x, y, w, h, gpu.screen.src_x, gpu.screen.src_y, sw, sh);
            for (int i = 0; i < hello.npic && !near; i++)
                near = pic_seq[i] && overlap(x, y, w, h, pic_x[i], pic_y[i], pic_ow[i], pic_oh[i]);
            if (near) {
                ld[load_gen % NLOAD].x = x, ld[load_gen % NLOAD].y = y, ld[load_gen % NLOAD].w = w, ld[load_gen % NLOAD].h = h;
                load_gen++;
                st.loads_kept++;
            }
        }
    }
    unai_renderer_update_caches(x, y, w, h, state_changed);
}
void renderer_flush_queues(void) { unai_renderer_flush_queues(); }
void renderer_set_interlace(int enable, int is_odd) { unai_renderer_set_interlace(enable, is_odd); }
void renderer_set_config(const struct rearmed_cbs *config) { unai_renderer_set_config(config); }

/* a pixel's place in a tiled surface 2048 wide (textures, GL's pictures): idx is
   the order inside a tile, as the helper measured it (hello) */
static uint32_t tofs(const uint16_t *idx, int x, int y)
{
    return 2u * ((uint32_t)idx[(y & 31) * 32 + (x & 31)] | (uint32_t)(x >> 5) << 10 | (uint32_t)(y >> 5) << 16);
}

/* ---- the software stand-in for the chip (PS1GL_SOFT=1, tests) ----
   What the helper's GL calls would draw, roughly: triangles in the frame's
   pixels scaled to the picture, nearest texels, modulated, alpha-tested,
   blended; into GL's tiled 565 picture. Slow, but qemu has time. */
static void soft_tri(uint8_t *pic, const p1gl_vertex *a, const p1gl_vertex *b, const p1gl_vertex *c, int tex,
                     int blend, const struct p1gl_frame *f)
{
    float sx = (float)f->vw / f->ow, sy = (float)f->vh / f->oh;
    float x0 = a->x * sx, y0 = a->y * sy, x1 = b->x * sx, y1 = b->y * sy, x2 = c->x * sx, y2 = c->y * sy;
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (area == 0) return;
    int minx = (int)(x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2)), maxx = (int)(x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2)) + 1;
    int miny = (int)(y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2)), maxy = (int)(y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2)) + 1;
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > f->vw) maxx = f->vw;
    if (maxy > f->vh) maxy = f->vh;
    for (int y = miny; y < maxy; y++)
        for (int x = minx; x < maxx; x++) {
            /* off the center a little: a pixel on an edge two triangles share goes to one of them, as in GL */
            float px = x + 0.5f + 1.0f / 1024, py = y + 0.5f + 1.0f / 4096;
            float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area;
            float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            int u = (int)(w0 * a->u + w1 * b->u + w2 * c->u), v = (int)(w0 * a->v + w1 * b->v + w2 * c->v);
            if (u < 0) u = 0;
            if (v < 0) v = 0;
            if (u > 511) u = 511;
            if (v > 511) v = 511;
            uint16_t t = *(uint16_t *)(tex_mem[tex] + tofs(hello.tex_idx, u, v));
            if (!(t & 1)) continue;                     /* the alpha test */
            float col[4];
            for (int k = 0; k < 4; k++) col[k] = (w0 * a->c[k] + w1 * b->c[k] + w2 * c->c[k]) / 255.0f;
            float r = (t >> 11 & 31) / 31.0f * col[0], g = (t >> 6 & 31) / 31.0f * col[1], bl = (t >> 1 & 31) / 31.0f * col[2];
            uint16_t *d = (uint16_t *)(pic + tofs(hello.pic_idx, x + f->vx, y + f->vy));
            float dr = (*d >> 11) / 31.0f, dg = (*d >> 5 & 63) / 63.0f, db = (*d & 31) / 31.0f, al = col[3];
            switch (blend) {
            case P1GL_AVG: r = r * al + dr * (1 - al), g = g * al + dg * (1 - al), bl = bl * al + db * (1 - al); break;
            case P1GL_ADD: r += dr, g += dg, bl += db; break;
            case P1GL_SUB: r = dr * (1 - r), g = dg * (1 - g), bl = db * (1 - bl); break;
            case P1GL_QUARTER: r = r * al + dr, g = g * al + dg, bl = bl * al + db; break;
            case P1GL_INV: r *= 1 - dr, g *= 1 - dg, bl *= 1 - db; break;
            }
            if (r > 1) r = 1;
            if (g > 1) g = 1;
            if (bl > 1) bl = 1;
            *d = (uint16_t)((int)(r * 31 + 0.5f) << 11 | (int)(g * 63 + 0.5f) << 5 | (int)(bl * 31 + 0.5f));
        }
}
static void soft_draw(const struct p1gl_frame *f, int pic)
{
    static int16_t rect[P1GL_NPIC][4];      /* as the helper: the place moved, all of it black */
    if (rect[pic][0] != f->vx || rect[pic][1] != f->vy || rect[pic][2] != f->vw || rect[pic][3] != f->vh) {
        rect[pic][0] = f->vx, rect[pic][1] = f->vy, rect[pic][2] = f->vw, rect[pic][3] = f->vh;
        for (int t = 0; t < 80; t++) memset(pic_mem[pic] + (t / 10) * 131072 + (t % 10) * 2048, 0, 2048);
    }
    for (int i = 0; i < ncmd; i++)
        for (uint32_t k = 0; k + 2 < cmds[i].count; k += 3) {
            const p1gl_vertex *v = vbo_mem[f->vbo] + cmds[i].first + k;
            soft_tri(pic_mem[pic], v, v + 1, v + 2, cmds[i].tex, cmds[i].blend, f);
        }
}
