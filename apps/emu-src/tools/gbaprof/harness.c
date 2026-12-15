/* gpSP's interpreter on the PC, counting which GBA addresses run: for finding
   a game's idle loop (gba_over.h) and its hot code. Built by gbaprof.sh.
     run ROM FRAMES [FROM TO]
   Env: INPUT="START:100-105 A:400-405 ..." holds buttons over frame ranges;
        SHOTS="600 1200" writes shot-<frame>.ppm in the current folder;
        DUMP=1 writes iwram.bin and ewram.bin there at the end; TOP=n lists n
        addresses (default 60); DUMPAT="2400 2401" writes iwram-<frame>.bin after
        those frames.
   Prints, per 60 frames, GBA instructions a frame; then the addresses that ran
   most in frames FROM..TO (default: all). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "libretro.h"

static int frame, from = 0, to = 1 << 30;
static uint64_t instr;                      /* instructions this frame */
#define HN (1u << 21)
static uint32_t hk[HN], hc[HN];

#ifdef DRC
/* the ARM build, with the recompiler (run under qemu): no per-instruction
   counts, but how often its RAM translations are thrown away, and how much
   code it translates */
extern uint32_t flush_ram_count;
extern uint8_t *ram_translation_ptr, *rom_translation_ptr;
/* linked with --wrap: every jump whose target the recompiled code had to look up */
static uint32_t lookups[3];
uint8_t *__real_block_lookup_address_arm(uint32_t pc), *__real_block_lookup_address_thumb(uint32_t pc);
uint8_t *__real_block_lookup_address_dual(uint32_t pc);
uint8_t *__wrap_block_lookup_address_arm(uint32_t pc) { lookups[0]++; return __real_block_lookup_address_arm(pc); }
uint8_t *__wrap_block_lookup_address_thumb(uint32_t pc) { lookups[1]++; return __real_block_lookup_address_thumb(pc); }
uint8_t *__wrap_block_lookup_address_dual(uint32_t pc) { lookups[2]++; return __real_block_lookup_address_dual(pc); }
#endif
void gbaprof_hit(uint32_t pc)               /* called by the patched cpu.cc */
{
    instr++;
    if (frame < from || frame >= to) return;
    uint32_t i = (pc * 2654435761u) >> 11;
    for (;; i = (i + 1) & (HN - 1)) {
        if (hk[i] == pc) { hc[i]++; return; }
        if (!hk[i]) { hk[i] = pc; hc[i] = 1; return; }
    }
}

static bool env(unsigned cmd, void *data)
{
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY || cmd == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY) {
        *(const char **)data = "."; return true;
    }
    if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *v = data;
        if (!strcmp(v->key, "gpsp_bios")) { v->value = "builtin"; return true; }
#ifdef DRC
        if (!strcmp(v->key, "gpsp_drc")) { v->value = "enabled"; return true; }
#else
        if (!strcmp(v->key, "gpsp_drc")) { v->value = "disabled"; return true; }
#endif
        return false;
    }
    return false;
}

static const void *last; static unsigned lw, lh; static size_t lp;
static void video(const void *d, unsigned w, unsigned h, size_t pitch) { if (d) last = d, lw = w, lh = h, lp = pitch; }
static void shot(int f)
{
    if (!last) return;
    char name[64]; snprintf(name, sizeof name, "shot-%05d.ppm", f);
    FILE *o = fopen(name, "wb"); if (!o) return;
    fprintf(o, "P6\n%u %u\n255\n", lw, lh);
    for (unsigned y = 0; y < lh; y++) {
        const uint16_t *s = (const uint16_t *)((const uint8_t *)last + y * lp);
        for (unsigned x = 0; x < lw; x++) {
            uint8_t c[3] = { (uint8_t)((s[x] >> 8) & 0xf8), (uint8_t)((s[x] >> 3) & 0xfc), (uint8_t)(s[x] << 3) };
            fwrite(c, 1, 3, o);
        }
    }
    fclose(o);
}
static void audio(int16_t l, int16_t r) { (void)l, (void)r; }
static size_t audio_b(const int16_t *d, size_t n) { (void)d; return n; }
static void poll(void) {}

static const char *const bnames[] = {"B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT",
                                     "A", "X", "L", "R"};
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    (void)dev, (void)idx;
    if (port || id > 11) return 0;
    const char *in = getenv("INPUT");
    if (!in) return 0;
    char buf[1024]; snprintf(buf, sizeof buf, "%s", in);
    for (char *t = strtok(buf, " "); t; t = strtok(NULL, " ")) {
        char n[16]; int a, b;
        if (sscanf(t, "%15[A-Z]:%d-%d", n, &a, &b) == 3 && !strcmp(n, bnames[id]) && frame >= a && frame <= b)
            return 1;
    }
    return 0;
}

extern uint8_t iwram[], ewram[];             /* gpSP's: IWRAM's data at +0x8000, EWRAM's at 0 */
static void dump(const char *name, const uint8_t *p, size_t n)
{
    FILE *o = fopen(name, "wb");
    if (o) fwrite(p, 1, n, o), fclose(o);
}

static int cmp(const void *a, const void *b)
{
    uint32_t x = hc[*(const uint32_t *)a], y = hc[*(const uint32_t *)b];
    return x < y ? 1 : x > y ? -1 : 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "run ROM FRAMES [FROM TO]\n"); return 1; }
    int frames = atoi(argv[2]);
    if (argc > 4) from = atoi(argv[3]), to = atoi(argv[4]);
    retro_set_environment(env); retro_set_video_refresh(video); retro_set_audio_sample(audio);
    retro_set_audio_sample_batch(audio_b); retro_set_input_poll(poll); retro_set_input_state(state);
    retro_init();
    struct retro_game_info gi = {argv[1], NULL, 0, NULL};
    if (!retro_load_game(&gi)) { fprintf(stderr, "load failed\n"); return 1; }
    const char *shots = getenv("SHOTS");
    uint64_t sum = 0, maxf = 0, window = 0;
#ifdef DRC
    uint32_t fl0 = flush_ram_count; uint8_t *ram0 = ram_translation_ptr, *rom0 = rom_translation_ptr;
    long ram_bytes = 0, rom_bytes = 0; int ram_flushed = 0;
#endif
    for (frame = 0; frame < frames; frame++) {
        instr = 0;
#ifdef DRC
        uint32_t fl = flush_ram_count; uint8_t *ra = ram_translation_ptr, *ro = rom_translation_ptr;
#endif
        retro_run();
#ifdef DRC
        /* bytes translated this frame: from where the pointer was, or from the
           start of the cache if it was flushed */
        if (flush_ram_count == fl) ram_bytes += ram_translation_ptr - ra;
        else ram_flushed = 1;
        rom_bytes += rom_translation_ptr >= ro ? rom_translation_ptr - ro : 0;
        if ((frame + 1) % 60 == 0) {
            printf("frames %5d-%5d: %4u RAM flushes, RAM code %6ld bytes, ROM code %6ld bytes translated%s;"
                   " lookups a frame: ARM %u, Thumb %u, either %u\n",
                   frame - 59, frame, flush_ram_count - fl0, ram_bytes, rom_bytes,
                   ram_flushed ? " (and more in frames that flushed)" : "",
                   lookups[0] / 60, lookups[1] / 60, lookups[2] / 60);
            lookups[0] = lookups[1] = lookups[2] = 0;
            fl0 = flush_ram_count, ram_bytes = rom_bytes = 0, ram_flushed = 0;
            (void)ram0, (void)rom0;
        }
#endif
        sum += instr; if (instr > maxf) maxf = instr;
        if (frame >= from && frame < to) window += instr;
        if ((frame + 1) % 60 == 0 && instr) {
            printf("frames %5d-%5d: %7llu instructions a frame, %7llu most\n", frame - 59, frame,
                   (unsigned long long)(sum / 60), (unsigned long long)maxf);
            sum = maxf = 0;
        }
        {   /* DUMPAT="2400 2401": IWRAM after those frames */
            const char *d = getenv("DUMPAT");
            char key[16], padded[1100];
            snprintf(key, sizeof key, " %d ", frame);
            snprintf(padded, sizeof padded, " %s ", d ? d : "");
            if (d && strstr(padded, key)) {
                char name[32]; snprintf(name, sizeof name, "iwram-%05d.bin", frame);
                dump(name, iwram + 0x8000, 0x8000);
            }
        }
        if (shots) {
            char key[16]; snprintf(key, sizeof key, " %d ", frame);
            char padded[1100]; snprintf(padded, sizeof padded, " %s ", shots);
            if (strstr(padded, key)) shot(frame);
        }
    }
    if (getenv("DUMP")) dump("iwram.bin", iwram + 0x8000, 0x8000), dump("ewram.bin", ewram, 0x40000);
    static uint32_t idx[HN]; uint32_t n = 0;
    for (uint32_t i = 0; i < HN; i++) if (hk[i]) idx[n++] = i;
    qsort(idx, n, sizeof *idx, cmp);
    printf("top addresses, frames %d-%d (%llu instructions, %u addresses):\n", from,
           to < frames ? to : frames, (unsigned long long)window, n);
    int top = getenv("TOP") ? atoi(getenv("TOP")) : 60;
    for (uint32_t i = 0; i < n && i < (uint32_t)top; i++)
        printf("  %08x %10u  %5.2f%%\n", hk[idx[i]], hc[idx[i]], 100.0 * hc[idx[i]] / (window ? window : 1));
    return 0;
}
