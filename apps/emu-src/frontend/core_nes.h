/* QuickNES (NES): what the frontend needs to know about its core. Included by
 * retro.c after Setting and the K_ keys are defined. Chosen for speed: Super Mario
 * Bros. 3 took 18-19 ms a frame in FCEUmm at 533 MHz (16.6 is full speed; device,
 * 2026-12-13) and QuickNES runs 2.4x fewer instructions (cachegrind). It plays
 * about 60 mappers, the common ones; for anything else (a mapper it lacks, Disk
 * System .fds, UNIF .unf) this program hands the game to nes_fceumm.bin
 * (core_fceumm.h, CORE_FALLBACK), which shares these settings. The core reads the
 * game from memory (no need_fullpath). */
#define CORE_SYS "nes"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "NES"
#define CORE_ROMS_LINE1 "Put .nes or .fds files in"
#define CORE_ROMS_LINE2 "roms/nes/ on the SD card"
#define CORE_FALLBACK "nes_fceumm.bin"   /* games this core can't load */
#define CORE_FALLBACK_EXT "fds|unf|unif" /* and these, without trying */

/* the same settings, in the same order, as core_fceumm.h: one settings file */
enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_OVERSCAN, S_PALETTE, S_SPRITES, S_TURBO, S_CLOCK, S_N };
static const Setting settings_def[S_N] = {
    /* Full by default, as the SNES: 256 -> 320 has a quick row in retro.c; 8:7
       takes the general one (qemu, Super Mario Bros.: the top of the profile) */
    {"scale", "Screen size", "1:1 sharpest; 8:7 square pixels; Full as on a TV", 3, 0, {"1:1", "8:7", "Full"}},
    {"smooth", "Smoothing", "Blends the doubled pixels of 8:7 and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* the frontend tells the core not to draw (GET_AUDIO_VIDEO_ENABLE): QuickNES
       then skips its picture altogether, the PPU's drawing too */
    {"frameskip", "Frameskip", "Auto skips only when behind and it helps", 4, 0,
     {"Auto", "Off", "Skip 1", "Skip 2"}},
    {"overscan", "Hide edges", "Hides the top and bottom 8 lines, as TVs did", 2, 1, {"Off", "On"}},
    {"palette", "Colors", "The NES's colors: a few ways to see them", 4, 0,
     {"Default", "Real", "Wii VC", "Soft"}},
    {"sprites", "No flicker", "Lifts the 8-sprites-a-line limit: can glitch", 2, 0, {"Off", "On"}},
    {"turbo", "Turbo speed", "Presses per second of Turbo A and Turbo B", 4, 0, {"15/s", "10/s", "5/s", "4/s"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
static const int emu_rows[] = {S_FSKIP, S_OVERSCAN, S_PALETTE, S_SPRITES, S_CLOCK, -1};
static const int rows_after_buttons[] = {S_TURBO, -1};

/* QuickNES, as FCEUmm: libretro's X is Turbo A, Y Turbo B */
enum { ACT_NONE, ACT_A, ACT_B, ACT_TA, ACT_TB, ACT_START, ACT_SELECT, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "A", "B", "Turbo A", "Turbo B", "Start", "Select"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: as the GBA's (the user's layout,
   2026-12-10): B and Y the NES's A and B, A and X their turbo; L and R too */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_TA, ACT_A, ACT_TB, ACT_B, ACT_TB, ACT_TA, ACT_START, ACT_SELECT};

static int set[S_N];

static const char *option(const char *key)
{
    static const char *const fixed[][2] = {
        {"quicknes_aspect_ratio_par", "PAR"}, {"quicknes_use_overscan_h", "enabled"},
        {"quicknes_audio_samplerate", "32000"}, {"quicknes_audio_nonlinear", "linear"},
        {"quicknes_audio_eq", "nes"}, {"quicknes_turbo_enable", "player 1"},
        {"quicknes_up_down_allowed", "disabled"},
    };
    static const char *const onoff[2] = {"disabled", "enabled"};
    static const char *const pal[4] = {"default", "asqrealc", "nintendo-vc", "unsaturated-final"};
    /* QuickNES flips the button every width frames: 60/4, 60/6, 60/12, 60/16 a second */
    static const char *const turbo[4] = {"2", "3", "6", "8"};
    if (!strcmp(key, "quicknes_use_overscan_v")) return onoff[!set[S_OVERSCAN]];
    if (!strcmp(key, "quicknes_palette")) return pal[set[S_PALETTE]];
    if (!strcmp(key, "quicknes_no_sprite_limit")) return onoff[set[S_SPRITES]];
    if (!strcmp(key, "quicknes_turbo_pulse_width")) return turbo[set[S_TURBO]];
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at: 1:1, 8:7 (the NES's square-pixel shape),
   Full (320x240, the shape a TV gave it) */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    *ow = mode == 0 ? w : mode == 1 ? (w * 8 / 7) & ~3 : SCR_W;
    *oh = mode == 2 ? SCR_H : h;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
static void core_started(void) {}
static const char *core_load_hint(void) { return "Its mapper isn't supported"; }
