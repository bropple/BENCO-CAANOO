/* The PS1 emulator's GPU renderer: what the emulator (ps1.bin: musl, static)
 * and its GPU helper (ps1gpu.bin: the firmware's glibc and GPH's OpenGL ES
 * library, which only loads into a glibc program) say to each other.
 *
 * They talk over a socket pair, in these structures. Everything big goes
 * through the 3D chip's own memory, which both map from /dev/mem:
 *   - vertices: two buffer objects in the 1D memory (the helper made them
 *     with glBufferData and found them; the emulator writes each frame's
 *     vertices into one while the chip draws from the other);
 *   - textures: up to P1GL_NTEX textures of 512x512 in the 2D memory, written by the
 *     emulator in the chip's own tiled layout (DESIGN_RULES.md, GPU tests 2,
 *     7 and 10);
 *   - GL's pictures: one per GL surface (up to P1GL_NPIC), never swapped
 *     (swapping went round more pictures than two, and each swap waited for
 *     the display's beat: device, 2026-12-14). The emulator says which to draw
 *     each frame into, and shows it with the display layer itself (or reads
 *     it, GPU test 8).
 * So a frame's message is only its draw calls: a texture, a blend mode and a
 * run of vertices each (GPU tests 11 and 12: a draw call is cheap, a change
 * of texture or blending between calls isn't).
 */
#ifndef P1GL_H
#define P1GL_H
#include <stdint.h>

#define P1GL_MAGIC 0x4c473150u      /* "P1GL" */
#define P1GL_NTEX 32                /* at most, of P1GL_TEX x P1GL_TEX (hello.ntex: made) */
#define P1GL_TEX 512
#define P1GL_VMAX 32768             /* vertices a frame */
#define P1GL_CMAX 2048              /* draw calls a frame */
#define P1GL_NPIC 4                 /* GL surfaces (pictures), at most */

/* 12 bytes, interleaved: position (the frame's pixels), texel (in the texture;
   the helper's texture matrix makes it 1/512), color (RGBA) */
typedef struct { int16_t x, y, u, v; uint8_t c[4]; } p1gl_vertex;

/* the texel format the chip keeps for GL_RGBA / GL_UNSIGNED_SHORT_5_5_5_1 */
enum { P1GL_FMT_RGBA5551, P1GL_FMT_ARGB1555 };

struct p1gl_hello {                 /* helper -> emulator, once */
    uint32_t magic;
    int32_t ok;
    int32_t fmt;
    uint32_t vbo_phys[2];           /* P1GL_VMAX vertices each */
    int32_t ntex;                   /* textures made (8 at least) */
    uint32_t tex_phys[P1GL_NTEX];   /* texel (0, 0) of each, a tile's start */
    int32_t npic;                   /* GL surfaces made, each with its own picture */
    uint32_t pic_phys[P1GL_NPIC];   /* each one's picture: its (0, 0)'s tile */
    int32_t invert;                 /* P1GL_INV draws 1 - B (tested at the start) */
    char msg[80];
    /* inside a 32x32 tile, pixel or texel (x, y)'s 16-bit place: [y * 32 + x], as
       measured by the helper at its start (the tiles themselves: 2 KB each along
       x, 128 KB a band of 32 rows) */
    uint16_t pic_idx[1024], tex_idx[1024];
};
/* the tile order GPU test 2 found for textures (the helper's starting guess) */
static inline uint16_t p1gl_def_idx(int x, int y)
{
    return (uint16_t)((x & 1) | (y & 1) << 1 | (x >> 1 & 15) << 2 | (y >> 1 & 15) << 6);
}

/* blend modes: the PS1's four, and none; and INV, white drawn as 1 - B (for
   B - F = 1 - ((1 - B) + F), three passes: INV, ADD, INV) */
enum { P1GL_OPAQUE, P1GL_AVG, P1GL_ADD, P1GL_SUB, P1GL_QUARTER, P1GL_INV };

struct p1gl_frame {                 /* emulator -> helper, each frame; ncmd p1gl_cmd follow */
    uint32_t magic, frame;
    int16_t vw, vh;                 /* the picture's size (at most 320 x 240) */
    int16_t ow, oh;                 /* the PS1 pixels it shows */
    uint16_t vbo, ncmd;
    int16_t vx, vy;                 /* its top left in GL's 320 x 240 (the rest: black) */
    uint16_t pic, pad;              /* the surface to draw it in */
};
struct p1gl_cmd { uint8_t tex, blend; uint16_t pad; uint32_t first, count; };

struct p1gl_done {                  /* helper -> emulator: frame drawn (swapped) */
    uint32_t magic, frame, pic, us;     /* pic: 0; us: the frame's time in the helper */
    uint32_t cpu_us;                    /* the helper's CPU time so far */
};
#endif
