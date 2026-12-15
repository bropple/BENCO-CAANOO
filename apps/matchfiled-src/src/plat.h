/* The Caanoo side: framebuffer, buttons and stick, sound, time.
 *
 * Environment variables point each one elsewhere for testing on a PC under
 * qemu-arm (see test.sh):
 *   MF_FB=file      frames go to this file (320x240, 3 bytes B,G,R) instead of /dev/fb0
 *   MF_EV=file      input events come from this file instead of /dev/input/event1
 *   MF_DSP=file     sound goes to this file (16-bit mono) instead of /dev/dsp
 *   MF_TEST=N       run exactly N frames, one game step each, no waiting; an
 *                   event's seconds field is the frame it arrives on
 *   MF_SHOTS=a,b,c  with MF_DUMP=dir: save those frames as dir/frame_NNNNN.ppm
 *   MF_SEED=n       fixed random seed
 *   USBIN_KBD/USBIN_PAD=file  a USB keyboard's / pad's events (common/usbin.h)
 */
#ifndef PLAT_H
#define PLAT_H
#include "rt.h"

#define SCR_W 320
#define SCR_H 240

enum {
    BTN_A = 1, BTN_B = 2, BTN_X = 4, BTN_Y = 8, BTN_L = 16, BTN_R = 32,
    BTN_HOME = 64, BTN_HELP = 128,
};

typedef struct {
    u32 held;       /* buttons down now */
    u32 pressed;    /* went down since the last poll */
    int sx, sy;     /* stick, about 34..255, centre about 128 */
} Input;

extern int test_frames;     /* MF_TEST, 0 when playing for real */
extern int audio_rate;      /* samples per second, 0 if there is no sound */

int plat_init(void);                         /* 0 on success */
void plat_input(Input *in, int frame);
void plat_present(const u32 *pix, int frame);/* 0x00RRGGBB, SCR_W x SCR_H */
void plat_audio(void (*gen)(s16 *out, int n));
void plat_close(void);
u32 plat_seed(void);
void log_s(const char *s);
void log_i(const char *s, long v);

#endif
