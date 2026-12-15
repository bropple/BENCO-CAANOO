/* PCSX ReARMed (PS1): what the frontend needs to know about its core. Included by
 * retro.c after Setting and the K_ keys are defined. The core reads the disc
 * itself (need_fullpath) through the frontend's file functions; a real BIOS
 * (scph1001.bin and the like) from bios/ when there is one, else its own (HLE). */
#define CORE_SYS "ps1"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "PS1 (PCSX ReARMed)"
#define CORE_ROMS_LINE1 "Put .cue+.bin, .img+.ccd, .chd or"
#define CORE_ROMS_LINE2 ".pbp games in roms/ps1/ on the SD"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_PSXCLOCK, S_REVERB, S_SKIPLINE, S_HACKS, S_BIOS, S_CLOCK, S_INTERP,
       S_RENDER, S_N };
static const Setting settings_def[S_N] = {
    /* a PS1 picture is meant for a 4:3 TV whatever its width (256 to 640): Full
       is the right shape */
    {"scale", "Screen size", "Full: the shape a TV showed; 1:1 pixels as made", 2, 1, {"Full", "1:1"}},
    {"smooth", "Smoothing", "Blends stretched pixels", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    {"frameskip", "Frameskip", "Auto skips only when behind and it helps", 5, 0,
     {"Auto", "Off", "Skip 1", "Skip 2", "Skip 3"}},
    /* the core's cycle multiplier: fewer PS1 CPU cycles a frame is less work; the
       user ran r14 at 24-35% (its saved settings, DESIGN_RULES.md) */
    {"psxclock", "PS1 CPU speed", "Lower is faster; too low and games break", 5, 0,
     {"Auto (57%)", "50%", "45%", "40%", "33%"}},
    {"reverb", "Sound reverb", "Off is faster; the echo some music has", 2, 1, {"Off", "On"}},
    {"skipline", "Skip lines", "Draws every 2nd line: faster, stripy", 2, 0, {"Off", "On"}},
    {"hacks", "Speed hacks", "Recompiler shortcuts: faster, can break games", 2, 0, {"Off", "On"}},
    {"bios", "BIOS", "Yours: scph*.bin in bios/ on the SD. Next start", 2, 0, {"Auto", "Built-in"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 4, {"533", "600", "650", "700", "740", "780"}},
    /* the SPU's interpolation of pitched samples: Off (the core's own default on
       ARMv5) sounded harsh to the user ("overdriven", Mega Man X5, 2026-12-13);
       Simple to start with */
    {"interp", "Sound smoothing", "Off is fastest but harsh; Gaussian as a PS1", 4, 1,
     {"Off", "Simple", "Gaussian", "Cubic"}},
    /* the 3D chip draws (emu-src/ps1gpu, stage 1, 2026-12-14): for games to
       try one at a time, so a game's own settings (Software for the rest) */
    /* GPU (copy): the picture read back and copied to the screen, as before
       direct display (2026-12-14), in case the display can't show GL's own */
    {"renderer", "Renderer", "GPU: the 3D chip draws. A test. Next start", 3, 0,
     {"Software", "GPU (test)", "GPU (copy)"}},
};
static const int emu_rows[] = {S_RENDER, S_FSKIP, S_PSXCLOCK, S_INTERP, S_REVERB, S_SKIPLINE, S_HACKS, S_BIOS, S_CLOCK, -1};
static const int rows_after_buttons[] = {-1};

/* libretro's PS1 pad: B is Cross, A Circle, Y Square, X Triangle */
enum { ACT_NONE, ACT_CROSS, ACT_CIRCLE, ACT_SQUARE, ACT_TRIANGLE, ACT_L1, ACT_R1, ACT_L2, ACT_R2,
       ACT_START, ACT_SELECT, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "Cross", "Circle", "Square", "Triangle",
    "L1", "R1", "L2", "R2", "Start", "Select"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A,
    RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_L,
    RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_R2,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II, by position: the Caanoo's diamond is X
   top, A left, B right, Y bottom; the PS1's Triangle top, Square left, Circle
   right, Cross bottom. L2 and R2 have no button of their own: map them in
   Buttons when a game needs them. */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_SQUARE, ACT_CIRCLE, ACT_TRIANGLE, ACT_CROSS, ACT_L1, ACT_R1,
                               ACT_START, ACT_SELECT};

static int set[S_N];

static const char *option(const char *key)
{
    static const char *const fixed[][2] = {
        {"pcsx_rearmed_region", "auto"}, {"pcsx_rearmed_show_bios_bootlogo", "disabled"},
        {"pcsx_rearmed_memcard1", "libretro"},      /* card 1: the frontend's .srm */
        {"pcsx_rearmed_memcard2", "none"},
        {"pcsx_rearmed_drc", "enabled"}, {"pcsx_rearmed_drc_thread", "disabled"},
        {"pcsx_rearmed_gpu_thread_rendering", "disabled"}, {"pcsx_rearmed_spu_thread", "disabled"},
        {"pcsx_rearmed_rgb32_output", "disabled"},  /* RGB565, what the frontend draws */
        {"pcsx_rearmed_scale_hires", "enabled"},    /* 512 and 640 wide: halved */
        {"pcsx_rearmed_dithering", "disabled"},
        {"pcsx_rearmed_frameskip_threshold", "33"},
        {"pcsx_rearmed_display_fps_v2", "disabled"}, {"pcsx_rearmed_display_info", "disabled"},
        {"pcsx_rearmed_vibration", "disabled"}, {"pcsx_rearmed_multitap", "disabled"},
        {"pcsx_rearmed_gpu_unai_old_renderer", "disabled"},
        {"pcsx_rearmed_gpu_unai_blending", "enabled"}, {"pcsx_rearmed_gpu_unai_lighting", "enabled"},
        {"pcsx_rearmed_gpu_unai_fast_lighting", "enabled"},
    };
    static const char *const onoff[2] = {"disabled", "enabled"};
    static const char *const skip[5] = {"auto", "disabled", "fixed_interval", "fixed_interval", "fixed_interval"};
    static const char *const interval[5] = {"1", "1", "1", "2", "3"};
    static const char *const clock[5] = {"auto", "50", "45", "40", "33"};
    if (!strcmp(key, "pcsx_rearmed_frameskip_type")) return skip[set[S_FSKIP]];
    if (!strcmp(key, "pcsx_rearmed_frameskip_interval")) return interval[set[S_FSKIP]];
    if (!strcmp(key, "pcsx_rearmed_psxclock")) return clock[set[S_PSXCLOCK]];
    if (!strcmp(key, "pcsx_rearmed_spu_reverb")) return onoff[set[S_REVERB]];
    static const char *const interp[4] = {"off", "simple", "gaussian", "cubic"};
    if (!strcmp(key, "pcsx_rearmed_spu_interpolation")) return interp[set[S_INTERP]];
    if (!strcmp(key, "pcsx_rearmed_gpu_unai_skipline")) return onoff[set[S_SKIPLINE]];
    if (!strcmp(key, "pcsx_rearmed_bios")) return set[S_BIOS] ? "HLE" : "auto";
    if (!strcmp(key, "pcsx_rearmed_nosmccheck") || !strcmp(key, "pcsx_rearmed_gteregsunneeded") ||
        !strcmp(key, "pcsx_rearmed_nogteflags"))
        return onoff[set[S_HACKS]];
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at: Full (320x240, the TV's 4:3 shape), 1:1
   (the pixels as the game made them; wider than the screen is squeezed, 480
   lines halved) */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    *ow = mode == 0 ? SCR_W : w;
    *oh = mode == 0 ? SCR_H : h > SCR_H ? h / 2 : h;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
static void core_started(void) {}

/* the GPU renderer (emu-src/ps1gpu/ps1gl.c) starts with the game: told here,
   the last thing before it loads */
#define CORE_HAS_REFUSE
extern int ps1gl_want;
static const char *core_refuse(const char *rom)
{
    (void)rom;
    ps1gl_want = set[S_RENDER];             /* 1 direct display, 2 read back */
    return NULL;
}

static const char *core_load_hint(void)
{
    return set[S_BIOS] == 0 ? "Some games need a BIOS: scph1001.bin in bios/" : NULL;
}
