/* gpSP (GBA): what the frontend needs to know about its core. Included by retro.c
 * after Setting and the K_ keys are defined. */
#define CORE_SYS "gba"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "GBA (gpSP)"
#define CORE_ROMS_LINE1 "Put .gba files in"
#define CORE_ROMS_LINE2 "roms/gba/ on the SD card"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_BLEND, S_COLOR, S_BIOS, S_TURBO, S_CLOCK, S_N };
static const Setting settings_def[S_N] = {
    {"scale", "Screen size", "1:1 sharpest; Fit fills the width; Full all", 3, 0, {"1:1", "Fit", "Full"}},
    {"smooth", "Smoothing", "Blends the doubled pixels of Fit and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    {"frameskip", "Frameskip", "Auto skips only when behind and it helps", 5, 0,
     {"Auto", "Off", "Skip 1", "Skip 2", "Skip 3"}},
    {"blend", "Frame blending", "Mixes frames: needed by a few (F-Zero, Boktai)", 2, 0, {"Off", "On"}},
    {"color", "Color correction", "Colors as on a real GBA screen", 2, 0, {"Off", "On"}},
    {"bios", "BIOS", "Yours: bios/gba_bios.bin on the SD. Next start", 3, 0, {"Auto", "Built-in", "Yours"}},
    {"turbo", "Turbo speed", "Presses per second of Turbo A and Turbo B", 4, 0, {"15/s", "10/s", "7/s", "5/s"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
static const int emu_rows[] = {S_FSKIP, S_BLEND, S_COLOR, S_BIOS, S_CLOCK, -1};
static const int rows_after_buttons[] = {S_TURBO, -1};

enum { ACT_NONE, ACT_A, ACT_B, ACT_TA, ACT_TB, ACT_L, ACT_R, ACT_START, ACT_SELECT, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "A", "B", "Turbo A", "Turbo B", "L", "R", "Start", "Select"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y,   /* gpSP: X is Turbo A, Y Turbo B */
    RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II (the user's layout, 2026-12-10) */
static const int map_def[8] = {ACT_TA, ACT_A, ACT_TB, ACT_B, ACT_L, ACT_R, ACT_START, ACT_SELECT};
#define MAP_VERSION 1

static int set[S_N];

/* core options from the settings */
/* Finding a game's busy-wait loop (for gba_over.h's idle_loop_target_pc): with
   RETRO_GBA_PC=1 (tests only) the interpreter runs instead of the recompiler, and
   the profiler's ticks record the GBA program counter (gpSP's reg[15]); the most
   common addresses are logged at the end. */
extern uint32_t reg[64];
static uint32_t gba_pcs[16384];
static volatile int gba_npc;
static int gba_pc_on = -1;
static void core_pc_sample(void)
{
    if (gba_pc_on && gba_npc < 16384) gba_pcs[gba_npc++] = reg[15];
}
static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}
static void core_pc_report(void)
{
    if (!gba_pc_on || !gba_npc) return;
    int n = gba_npc;
    qsort(gba_pcs, n, 4, cmp_u32);
    uint32_t top[24] = {0}, cnt[24] = {0};
    for (int i = 0; i < n;) {
        int j = i;
        while (j < n && gba_pcs[j] == gba_pcs[i]) j++;
        for (int k = 0; k < 24; k++)
            if ((uint32_t)(j - i) > cnt[k]) {
                memmove(top + k + 1, top + k, (23 - k) * 4), memmove(cnt + k + 1, cnt + k, (23 - k) * 4);
                top[k] = gba_pcs[i], cnt[k] = j - i;
                break;
            }
        i = j;
    }
    logf_("GBA pc samples %d:", n);
    for (int k = 0; k < 24 && cnt[k]; k++) logf_(" %08x:%u", top[k], cnt[k]);
    logf_("\n");
}

static int core_more_sound(int frames) { (void)frames; return 0; }   /* gpSP: silence instead */

static const char *option(const char *key)
{
    if (gba_pc_on < 0) gba_pc_on = getenv("RETRO_GBA_PC") != NULL;
    if (gba_pc_on && !strcmp(key, "gpsp_drc")) return "disabled";
    static const char *const fixed[][2] = {
        {"gpsp_boot_mode", "game"}, {"gpsp_drc", "enabled"}, {"gpsp_sound_rate", "32768"},
        {"gpsp_sprlim", "disabled"}, {"gpsp_rtc", "auto"}, {"gpsp_rtc_time_source", "local"},
        {"gpsp_rumble", "disabled"}, {"gpsp_serial", "disabled"}, {"gpsp_frameskip_threshold", "33"},
    };
    static const char *const onoff[2] = {"disabled", "enabled"};
    static const char *const bios[3] = {"auto", "builtin", "official"};
    static const char *const turbo[4] = {"4", "6", "8", "12"};
    static const char *const skip[5] = {"auto", "disabled", "fixed_interval", "fixed_interval", "fixed_interval"};
    static const char *const interval[5] = {"1", "1", "1", "2", "3"};
    if (!strcmp(key, "gpsp_bios")) return bios[set[S_BIOS]];
    if (!strcmp(key, "gpsp_frameskip")) return skip[set[S_FSKIP]];
    if (!strcmp(key, "gpsp_frameskip_interval")) return interval[set[S_FSKIP]];
    if (!strcmp(key, "gpsp_color_correction")) return onoff[set[S_COLOR]];
    if (!strcmp(key, "gpsp_frame_mixing")) return onoff[set[S_BLEND]];
    if (!strcmp(key, "gpsp_turbo_period")) return turbo[set[S_TURBO]];
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at, for a w x h frame: 1:1, Fit (the width, right
   shape), Full (320x240) */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    *ow = mode == 0 ? w : SCR_W;
    *oh = mode == 0 ? h : mode == 1 ? h * 4 / 3 : SCR_H;
}

/* a hint when the game won't load */
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
/* after a game is loaded, reset or a state loaded */
static void core_started(void) {}

static const char *core_load_hint(void)
{
    return set[S_BIOS] == 2 ? "Is bios/gba_bios.bin on the SD card?" : NULL;
}
