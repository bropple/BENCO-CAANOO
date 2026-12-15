/* PicoDrive (Sega): what the frontend needs to know about its core. Included by
 * retro.c after Setting and the K_ keys are defined. One core, two programs:
 * md.bin (-DCORE_MD: Mega Drive/Genesis) and sms.bin (-DCORE_SMS: Master System,
 * Game Gear, SG-1000; the core tells them apart by the file's extension). Built
 * from cores/build_picodrive.sh with its "miyoo" platform: the 68000 (Cyclone)
 * and Z80 (DrZ80) in ARM assembly, as notaz wrote it for the GP2X. With
 * LOW_MEMORY the core opens the game itself (need_fullpath), through the
 * frontend's file functions, so the loading bar still moves. Sega CD and 32X
 * are left out of the lists (the user wants the Genesis and Master System). */
#ifdef CORE_SMS
#define CORE_SYS "sms"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "Master System (PicoDrive)"
#define CORE_ROMS_LINE1 "Put .sms or .gg files in"
#define CORE_ROMS_LINE2 "roms/sms/ on the SD card"
#define CORE_EXTS "sms|gg|sg"
#else
#define CORE_SYS "md"
#define CORE_TITLE "Genesis (PicoDrive)"
#define CORE_ROMS_LINE1 "Put .md, .gen or .bin files in"
#define CORE_ROMS_LINE2 "roms/md/ on the SD card"
#define CORE_EXTS "md|gen|smd|bin"
#endif

#ifdef CORE_SMS
enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_REGION, S_FM, S_GHOST, S_SPRLIM, S_SOUND, S_CLOCK, S_N };
#else
enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_REGION, S_PAD, S_RENDER, S_SPRLIM, S_SOUND, S_CLOCK, S_N };
#endif
static const Setting settings_def[S_N] = {
    /* Fit: as large as fits with the core's own pixels' shape (the Genesis's
       320x224 already fills the width; a Game Gear 160x144 becomes 266x240).
       Full: 320x240, a TV's 4:3 (the Master System's 256x192 is 4:3 already) */
    {"scale", "Screen size", "1:1 sharpest; Fit keeps the shape; Full as on a TV", 3, 0, {"1:1", "Fit", "Full"}},
    {"smooth", "Smoothing", "Blends the stretched pixels of Fit and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* the core's own "auto": it skips while the frontend says the sound is short
       (audio_status_cb), and the frontend's Auto says so only where skipping pays */
    {"frameskip", "Frameskip", "Auto skips only when behind and it helps", 2, 0, {"Auto", "Off"}},
    {"region", "Region", "Auto by the game; Europe runs at 50 Hz. Next start", 4, 0,
     {"Auto", "US", "Japan", "Europe"}},
#ifdef CORE_SMS
    {"fm", "FM sound", "The Japanese FM unit: some games sound richer", 2, 0, {"Off", "On"}},
    {"ghost", "LCD ghosting", "Game Gear: blends frames, as its slow screen did", 3, 0, {"Off", "Weak", "Normal"}},
#else
    {"pad", "Controller", "6 buttons adds X, Y, Z and Mode; a few games mind", 2, 0, {"3 buttons", "6 buttons"}},
    /* Good: one pass a line; Fast: the whole frame at once, wrong in games that
       change colors or sprites mid-frame; Accurate: the most exact, slowest */
    {"renderer", "Drawing", "Fast is quicker; some games draw wrong", 3, 1, {"Accurate", "Good", "Fast"}},
#endif
    {"sprlim", "No flicker", "Lifts the sprites-a-line limit: can glitch", 2, 0, {"Off", "On"}},
    /* the core's rate: 22050 is the Caanoo's own (no resampling); 44100 is the
       core's default, a little cleaner and slower */
    {"sound", "Sound quality", "Higher is cleaner but slower. Next start", 2, 0, {"22 kHz", "44 kHz"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
#ifdef CORE_SMS
static const int emu_rows[] = {S_FSKIP, S_REGION, S_FM, S_GHOST, S_SPRLIM, S_SOUND, S_CLOCK, -1};
#else
static const int emu_rows[] = {S_FSKIP, S_REGION, S_PAD, S_RENDER, S_SPRLIM, S_SOUND, S_CLOCK, -1};
#endif
static const int rows_after_buttons[] = {-1};

/* the core's pad (retro_pico_map in its libretro.c): libretro B, A, Y are the
   Genesis's B, C, A; X, L, R its Y, X, Z; Select is Mode. On a Master System
   libretro B is button 1, A button 2, Start Pause (Game Gear: Start). */
#ifdef CORE_SMS
enum { ACT_NONE, ACT_1, ACT_2, ACT_START, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "1", "2", "Start/Pause"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A,
    RETRO_DEVICE_ID_JOYPAD_START};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: Y (bottom) and B (right) are 1 and 2,
   as a Master System pad held sideways; A and X the same again; L and R too */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_1, ACT_2, ACT_2, ACT_1, ACT_1, ACT_2, ACT_START, ACT_START};
#else
enum { ACT_NONE, ACT_A, ACT_B, ACT_C, ACT_X, ACT_Y, ACT_Z, ACT_START, ACT_MODE, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "A", "B", "C", "X", "Y", "Z", "Start", "Mode"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_X,
    RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: the Genesis's A, B, C in a row, left to
   right, round the bottom of the Caanoo's diamond (A left, Y bottom, B right); X
   (top) is Y, L and R are X and Z: they do something with 6 buttons */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_A, ACT_C, ACT_Y, ACT_B, ACT_X, ACT_Z, ACT_START, ACT_MODE};
#endif

static int set[S_N];

static const char *option(const char *key)
{
    static const char *const fixed[][2] = {
        {"picodrive_input2", "3 button pad"}, {"picodrive_ramcart", "disabled"},
        {"picodrive_aspect", "PAR"}, {"picodrive_smstype", "Auto"}, {"picodrive_smsmapper", "Auto"},
        {"picodrive_smstms", "SMS"}, {"picodrive_fm_filter", "off"}, {"picodrive_fmchip", "ym2612"},
        {"picodrive_audio_filter", "disabled"}, {"picodrive_drc", "enabled"},
        {"picodrive_frameskip_threshold", "33"}, {"picodrive_overclk68k", "disabled"},
    };
    static const char *const onoff[2] = {"disabled", "enabled"};
    static const char *const region[4] = {"Auto", "US", "Japan NTSC", "Europe"};
    static const char *const rate[2] = {"22050", "44100"};
    if (!strcmp(key, "picodrive_frameskip")) return set[S_FSKIP] ? "disabled" : "auto";
    if (!strcmp(key, "picodrive_region")) return region[set[S_REGION]];
    if (!strcmp(key, "picodrive_sprlim")) return onoff[set[S_SPRLIM]];
    if (!strcmp(key, "picodrive_sound_rate")) return rate[set[S_SOUND]];
#ifdef CORE_SMS
    static const char *const ghost[3] = {"off", "weak", "normal"};
    if (!strcmp(key, "picodrive_smsfm")) return set[S_FM] ? "on" : "off";
    if (!strcmp(key, "picodrive_ggghost")) return ghost[set[S_GHOST]];
    if (!strcmp(key, "picodrive_input1")) return "3 button pad";
    if (!strcmp(key, "picodrive_renderer")) return "good";
#else
    static const char *const render[3] = {"accurate", "good", "fast"};
    if (!strcmp(key, "picodrive_input1")) return set[S_PAD] ? "6 button pad" : "3 button pad";
    if (!strcmp(key, "picodrive_renderer")) return render[set[S_RENDER]];
    if (!strcmp(key, "picodrive_smsfm")) return "off";
    if (!strcmp(key, "picodrive_ggghost")) return "off";
#endif
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at: 1:1; Fit, as large as fits with its shape;
   Full, 320x240 */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    if (mode == 0) *ow = w, *oh = h;
    else if (mode == 2) *ow = SCR_W, *oh = SCR_H;
    else if (w * SCR_H <= h * SCR_W) *ow = (w * SCR_H / h) & ~3, *oh = SCR_H;   /* taller than 4:3 */
    else *ow = SCR_W, *oh = h * SCR_W / w;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
static void core_started(void) {}
static const char *core_load_hint(void) { return NULL; }
