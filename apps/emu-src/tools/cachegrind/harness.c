/* runs the core N frames for cachegrind: Start at 100, then right held (+B) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "libretro.h"
static int frame;
static uint8_t out[320 * 240 * 3];
static bool env(unsigned cmd, void *data) {
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY || cmd == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY) { *(const char **)data = "."; return true; }
    if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *v = data;
        if (!strcmp(v->key, "fceumm_sndquality")) { v->value = "Low"; return true; }
        if (!strcmp(v->key, "fceumm_sndrate_hint")) { v->value = "32KHz"; return true; }
        if (!strcmp(v->key, "fceumm_overscan")) { v->value = "enabled"; return true; }
        return false;
    }
    return false;
}
/* the frontend's share, roughly: 565 to packed 24-bit */
static void video(const void *d, unsigned w, unsigned h, size_t pitch) {
    if (!d) return;
    for (unsigned y = 0; y < h && y < 240; y++) {
        const uint16_t *s = (const uint16_t *)((const uint8_t *)d + y * pitch);
        uint8_t *o = out + y * 320 * 3;
        for (unsigned x = 0; x < w && x < 320; x++, o += 3) { uint16_t p = s[x]; o[0] = p << 3; o[1] = p >> 3; o[2] = p >> 8; }
    }
}
static void audio(int16_t l, int16_t r) {}
static size_t audio_b(const int16_t *d, size_t n) { return n; }
static void poll(void) {}
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    if (port) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_START) return frame >= 100 && frame < 106;
    if (id == RETRO_DEVICE_ID_JOYPAD_RIGHT || id == RETRO_DEVICE_ID_JOYPAD_Y) return frame > 200;
    if (id == RETRO_DEVICE_ID_JOYPAD_A) return frame > 200 && (frame / 40) % 2;
    return 0;
}
int main(int argc, char **argv) {
    retro_set_environment(env); retro_set_video_refresh(video); retro_set_audio_sample(audio);
    retro_set_audio_sample_batch(audio_b); retro_set_input_poll(poll); retro_set_input_state(state);
    retro_init();
    FILE *f = fopen(argv[1], "rb"); static uint8_t rom[1 << 20]; size_t n = fread(rom, 1, sizeof rom, f); fclose(f);
    struct retro_game_info gi = {argv[1], rom, n, NULL};
    if (!retro_load_game(&gi)) return 1;
    int frames = atoi(argv[2]);
    for (frame = 0; frame < frames; frame++) retro_run();
    uint32_t h = 2166136261u; for (size_t i = 0; i < sizeof out; i++) h = (h ^ out[i]) * 16777619u;
    printf("picture %08x\n", h);
    return 0;
}
