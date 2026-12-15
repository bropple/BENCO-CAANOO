/* A tiny GBA program for testing the emulator (ours: no copyrighted ROM needed).
 * Mode 3: eight color bars, a white box the d-pad moves (A makes it red), a frame
 * counter as a growing bar at the bottom, and a square-wave tone whose pitch
 * follows the box. */
typedef unsigned short u16;
typedef unsigned int u32;
#define REG16(a) (*(volatile u16 *)(a))
#define VRAM ((volatile u16 *)0x06000000)
#define RGB(r, g, b) ((r) | (g) << 5 | (b) << 10)

static const u16 bars[8] = {RGB(31, 31, 31), RGB(31, 31, 0), RGB(0, 31, 31), RGB(0, 31, 0),
                            RGB(31, 0, 31), RGB(31, 0, 0), RGB(0, 0, 31), RGB(0, 0, 0)};

static void unbox(int x, int y)                       /* put the bars back under the box */
{
    for (int j = y; j < y + 20; j++)
        for (int i = x; i < x + 20; i++) VRAM[j * 240 + i] = bars[i / 30];
}

static void box(int x, int y, int w, int h, u16 c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) VRAM[j * 240 + i] = c;
}

void game_main(void)
{
    REG16(0x04000000) = 0x0403;                       /* mode 3, BG2 on */
    REG16(0x04000084) = 0x0080;                       /* sound on */
    REG16(0x04000080) = 0x1177;                       /* PSG volume 7, channel 1 left and right */
    REG16(0x04000082) = 0x0002;                       /* PSG at full mix */
    REG16(0x04000062) = 0xf080;                       /* channel 1: volume 15, 50% duty */
    for (int i = 0; i < 8; i++) box(i * 30, 0, 30, 140, bars[i]);
    int x = 110, y = 70, frame = 0;
    for (;;) {
        while (REG16(0x04000006) >= 160) {}           /* wait for the end of vblank ... */
        while (REG16(0x04000006) < 160) {}            /* ... and the start of the next */
        u16 k = ~REG16(0x04000130) & 0x3ff;           /* keys, pressed = 1 */
        unbox(x, y);
        if (k & 0x10) x += 2;                         /* right */
        if (k & 0x20) x -= 2;                         /* left */
        if (k & 0x40) y -= 2;                         /* up */
        if (k & 0x80) y += 2;                         /* down */
        if (x < 0) x = 0;
        if (x > 220) x = 220;
        if (y < 0) y = 0;
        if (y > 120) y = 120;
        box(x, y, 20, 20, (k & 1) ? RGB(31, 0, 0) : RGB(31, 31, 31));
        frame++;
        box(0, 150, (frame / 4) % 240, 10, RGB(0, 31, 0));
        box((frame / 4) % 240, 150, 240 - (frame / 4) % 240, 10, RGB(4, 4, 4));
        int hz = 220 + x * 4;
        REG16(0x04000064) = 0x8000 | (2048 - 131072 / hz);   /* restart the tone at the new pitch */
    }
}
