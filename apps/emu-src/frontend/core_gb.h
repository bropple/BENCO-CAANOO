/* Gambatte (Game Boy, Game Boy Color): what the frontend needs to know about its
 * core. Included by retro.c after Setting and the K_ keys are defined. A boot ROM
 * from bios/ (gb_bios.bin, gbc_bios.bin) plays its logo when there is one. */
#define CORE_SYS "gb"            /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "Game Boy (Gambatte)"
#define CORE_ROMS_LINE1 "Put .gb or .gbc files in"
#define CORE_ROMS_LINE2 "roms/gb/ on the SD card"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_COLORS, S_CORRECT, S_BLEND, S_TURBO, S_CLOCK, S_N };
static const Setting settings_def[S_N] = {
    /* 160x144: 1:1 is small; Fit is the largest that keeps its shape (266x240) */
    {"scale", "Screen size", "1:1 sharpest; Fit keeps the shape; Full all", 3, 0, {"1:1", "Fit", "Full"}},
    {"smooth", "Smoothing", "Blends the stretched pixels of Fit and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* the core has no frameskip and needs none: not shown (retro.c reads it) */
    {"frameskip", "Frameskip", "", 2, 0, {"Auto", "Off"}},
    {"colors", "Game Boy colors", "Original Game Boy games: green, gray or GBC's", 3, 0,
     {"Green", "Gray", "GBC"}},
    {"correct", "Color correction", "GBC colors as on its own screen", 2, 1, {"Off", "On"}},
    {"blend", "Frame blending", "Mixes frames, as the slow LCD did: some flicker", 2, 0, {"Off", "On"}},
    {"turbo", "Turbo speed", "Presses per second of Turbo A and Turbo B", 4, 0, {"15/s", "10/s", "7/s", "5/s"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
static const int emu_rows[] = {S_COLORS, S_CORRECT, S_BLEND, S_CLOCK, -1};
static const int rows_after_buttons[] = {S_TURBO, -1};

/* Gambatte: libretro's X is Turbo A, Y Turbo B */
enum { ACT_NONE, ACT_A, ACT_B, ACT_TA, ACT_TB, ACT_START, ACT_SELECT, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "A", "B", "Turbo A", "Turbo B", "Start", "Select"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: as the GBA's (the user's layout,
   2026-12-10): B and Y the Game Boy's A and B, A and X their turbo; L and R too */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_TA, ACT_A, ACT_TB, ACT_B, ACT_TB, ACT_TA, ACT_START, ACT_SELECT};

static int set[S_N];

static const char *option(const char *key)
{
    static const char *const fixed[][2] = {
        {"gambatte_gb_hwmode", "Auto"}, {"gambatte_gb_bootloader", "enabled"},
        {"gambatte_gbc_color_correction_mode", "fast"}, {"gambatte_gbc_frontlight_position", "central"},
        {"gambatte_dark_filter_level", "0"}, {"gambatte_audio_resampler", "cc"},
        {"gambatte_up_down_allowed", "disabled"}, {"gambatte_rumble_level", "0"},
        {"gambatte_gb_link_mode", "Not Connected"}, {"gambatte_show_gb_link_settings", "disabled"},
    };
    static const char *const colorize[3] = {"internal", "internal", "auto"};
    static const char *const palette[3] = {"GB - DMG", "GB - Pocket", "GB - DMG"};
    static const char *const turbo[4] = {"4", "6", "8", "12"};   /* frames a press */
    if (!strcmp(key, "gambatte_gb_colorization")) return colorize[set[S_COLORS]];
    if (!strcmp(key, "gambatte_gb_internal_palette")) return palette[set[S_COLORS]];
    if (!strcmp(key, "gambatte_gbc_color_correction")) return set[S_CORRECT] ? "GBC only" : "disabled";
    if (!strcmp(key, "gambatte_mix_frames")) return set[S_BLEND] ? "mix" : "disabled";
    if (!strcmp(key, "gambatte_turbo_period")) return turbo[set[S_TURBO]];
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at, for a 160x144 frame: 1:1, Fit (as large as
   fits with its shape: 266x240), Full (320x240) */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    *ow = mode == 0 ? w : mode == 1 ? (w * SCR_H / h) & ~3 : SCR_W;
    *oh = mode == 0 ? h : SCR_H;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
static void core_started(void) {}
static const char *core_load_hint(void) { return NULL; }
