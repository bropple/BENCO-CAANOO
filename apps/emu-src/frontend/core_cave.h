/* NXEngine (Cave Story): what the frontend needs to know about its core. Included
 * by retro.c after Setting and the K_ keys are defined. libretro's NXEngine is a
 * rewrite of Cave Story's engine (Pixel's freeware game, 2004); it plays the
 * game's own files: Doukutsu.exe (the stage table, music, sounds and a few
 * pictures are read from it) and the data/ folder beside it. Built from
 * cores/build_nxengine.sh: C++, 320x240 in 16-bit color at 60 frames a second,
 * sound at 22050 Hz: the Caanoo's own screen and sound, nothing to scale or
 * resample.
 *
 * A game is a folder in roms/cave/ with Doukutsu.exe in it (CORE_EXTS starts
 * with "/": retro.c's folder games), named by the folder: "Cave Story", "Cave
 * Story 4E"... Data mods (new scripts, maps and pictures, and the stage table
 * in their Doukutsu.exe; no code changes) play too: fix_nxengine.py lets the
 * core read files the original game doesn't have. Each game saves in its own
 * folder, saves/cave/<folder>/ (the game's profile.dat: Cave Story saves at
 * its own save points; the core has no save states). */
#define CORE_SYS "cave"          /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "Cave Story (NXEngine)"
#define CORE_ROMS_LINE1 "Put a Cave Story folder (Doukutsu.exe"
#define CORE_ROMS_LINE2 "and data/) in roms/cave/ on the SD card"
#define CORE_EXTS "/Doukutsu.exe"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_CLOCK, S_N };
static const Setting settings_def[S_N] = {
    /* 320x240, the screen's size: one choice each, not shown */
    {"scale", "Screen size", "", 1, 0, {"1:1"}},
    {"smooth", "Smoothing", "", 1, 0, {"Off"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* the core has no frameskip: not shown (retro.c reads it) */
    {"frameskip", "Frameskip", "", 2, 0, {"Auto", "Off"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 0, {"533", "600", "650", "700", "740", "780"}},
};
static const int emu_rows[] = {S_CLOCK, -1};
static const int rows_after_buttons[] = {-1};

/* NXEngine's pad (its libretro.cpp): B jump, A fire, L and R the weapons, X the
   map system, Start the inventory, Select its options */
enum { ACT_NONE, ACT_JUMP, ACT_FIRE, ACT_PREV, ACT_NEXT, ACT_MAP, ACT_ITEMS, ACT_OPTIONS, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "Jump", "Fire", "Weapon back", "Weapon next",
    "Map", "Inventory", "Options"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A,
    RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_X,
    RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: B and Y the two main buttons, as in
   the other systems (B jump, Y fire); A the inventory, X the map; L and R the
   weapons; HELP I the inventory too, HELP II the options */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_ITEMS, ACT_JUMP, ACT_MAP, ACT_FIRE, ACT_PREV, ACT_NEXT,
    ACT_ITEMS, ACT_OPTIONS};

static int set[S_N];

static const char *option(const char *key) { (void)key; return NULL; }

/* 320x240 as it is */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    (void)mode;
    *ow = w, *oh = h;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
/* NXEngine sets up its buttons only when told the pad's kind, as RetroArch
   does after loading (without it, no button did anything: 2026-12-13) */
static void core_started(void) { retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD); }
static const char *core_load_hint(void) { return "It needs Doukutsu.exe and its data/ folder."; }
