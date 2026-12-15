/* FCEUmm (NES, Famicom, Famicom Disk System): the NES's second core, for the games
 * QuickNES (core_nes.h, nes.bin) can't play: nes.bin hands them to this program,
 * nes_fceumm.bin. Its settings are QuickNES's, the same file. Included by retro.c
 * after Setting and the K_ keys are defined. The core reads the game itself
 * (need_fullpath) through the frontend's file functions; Famicom Disk System
 * games need the user's disksys.rom in bios/. */
#define CORE_SYS "nes"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "NES (FCEUmm)"
#define CORE_LIST_BIN "nes.bin"  /* the game list is QuickNES's: back to it */
#define CORE_ROMS_LINE1 "Put .nes or .fds files in"
#define CORE_ROMS_LINE2 "roms/nes/ on the SD card"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_OVERSCAN, S_PALETTE, S_SPRITES, S_TURBO, S_CLOCK, S_N };
static const Setting settings_def[S_N] = {
    /* Full by default, as the SNES: 256 -> 320 has a quick row in retro.c; 8:7
       takes the general one (qemu, Super Mario Bros.: the top of the profile) */
    {"scale", "Screen size", "1:1 sharpest; 8:7 square pixels; Full as on a TV", 3, 0, {"1:1", "8:7", "Full"}},
    {"smooth", "Smoothing", "Blends the doubled pixels of 8:7 and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* QuickNES's (core_nes.h), not shown: this core's skip saves too little */
    {"frameskip", "Frameskip", "", 4, 0, {"Auto", "Off", "Skip 1", "Skip 2"}},
    {"overscan", "Hide edges", "Hides the top and bottom 8 lines, as TVs did", 2, 1, {"Off", "On"}},
    {"palette", "Colors", "The NES's colors: a few ways to see them", 4, 0,
     {"Default", "Real", "Wii VC", "Soft"}},
    {"sprites", "No flicker", "Lifts the 8-sprites-a-line limit: can glitch", 2, 0, {"Off", "On"}},
    {"turbo", "Turbo speed", "Presses per second of Turbo A and Turbo B", 4, 0, {"15/s", "10/s", "5/s", "4/s"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
static const int emu_rows[] = {S_OVERSCAN, S_PALETTE, S_SPRITES, S_CLOCK, -1};
static const int rows_after_buttons[] = {S_TURBO, -1};

/* FCEUmm: libretro's X is Turbo A, Y Turbo B (with turbo on, below) */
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
        {"fceumm_region", "Auto"}, {"fceumm_aspect", "8:7 PAR"}, {"fceumm_ntsc_filter", "disabled"},
        {"fceumm_hdpacks", "disabled"}, {"fceumm_sndquality", "Low"}, {"fceumm_sndrate_hint", "32KHz"},
        {"fceumm_turbo_enable", "Player 1"}, {"fceumm_game_genie", "disabled"},
        {"fceumm_overscan_h_left", "0"}, {"fceumm_overscan_h_right", "0"},
        {"fceumm_overclocking", "disabled"}, {"fceumm_ramstate", "fill $ff"},
        {"fceumm_up_down_allowed", "disabled"},
    };
    static const char *const onoff[2] = {"disabled", "enabled"};
    static const char *const edge[2] = {"0", "8"};
    static const char *const pal[4] = {"default", "asqrealc", "wii-vc", "unsaturated-final"};
    /* FCEUmm presses once every delay + 1 frames: 60/4, 60/6, 60/11, 60/16 a second */
    static const char *const turbo[4] = {"3", "5", "10", "15"};
    if (!strcmp(key, "fceumm_overscan")) return onoff[set[S_OVERSCAN]];
    if (!strcmp(key, "fceumm_overscan_v_top") || !strcmp(key, "fceumm_overscan_v_bottom"))
        return edge[set[S_OVERSCAN]];
    if (!strcmp(key, "fceumm_palette")) return pal[set[S_PALETTE]];
    if (!strcmp(key, "fceumm_nospritelimit")) return onoff[set[S_SPRITES]];
    if (!strcmp(key, "fceumm_turbo_delay")) return turbo[set[S_TURBO]];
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
static const char *core_load_hint(void) { return "Disk System games need bios/disksys.rom"; }
