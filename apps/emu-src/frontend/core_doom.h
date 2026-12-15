/* PrBoom (Doom): what the frontend needs to know about its core. Included by
 * retro.c after Setting and the K_ keys are defined. libretro's PrBoom plays the
 * Doom engine's games from their WAD files: Doom (doom.wad, doom1.wad, doomu.wad),
 * Doom II (doom2.wad), Final Doom (tnt.wad, plutonia.wad), Freedoom, Chex Quest
 * (chex.wad) and Heretic, and add-on WADs (PWADs: started from the game list,
 * the core finds the IWAD they need in the same folder). Built from
 * cores/build_prboom.sh: plain C, 320x200 in 16-bit color, music by its emulated
 * Adlib (OPL2) chip. 35 frames a second by default, Doom's own tic rate: the
 * core's own default (its prboom.cfg, "uncapped_framerate" 3) is 60, drawing
 * frames between the tics, nearly twice the work; the Frame rate setting sets
 * it at each start (core_started), as the core's own menu does.
 * Its own data file, prboom.wad (menus, fonts), is built into the core ("adding
 * prboom.wad (embedded)" in the log): nothing to ship beside doom.bin.
 * On the device (2026-12-13, 780 MHz, Doom's demo and E1M1-E1M2): 14-22 ms of
 * work a frame on average, of 28.6; drawing about 35%, the Adlib music 14%,
 * the picture to the screen 15%. At 533 that would be about 28 ms: 780 was
 * the default (as the PS1's); 740 since 780 crashed and rebooted the user's
 * Caanoo (DESIGN_RULES.md).
 *
 * Music through a soundfont (the user's request, 2026-12-13): the Music
 * setting picks the Adlib or a soundfont, from BENCO MIDI's folder
 * (apps/bencomidi/, its TimGM6mb.sf2) and midi/soundfonts/, the two places
 * BENCO MIDI takes them from. The core's "libretro" MIDI player sends its
 * music as MIDI bytes (fix_prboom.py times each event within the frame's
 * sound); they wait in mq[] and core_mix plays them through BENCO MIDI's
 * synth (apps/midi-src/src/synth.c, integer math) at the device's sound rate,
 * added to the core's sound (the effects) after the resampler. The soundfont
 * loads at the start, before the WAD (retro_init asks for the MIDI
 * interface): no soundfont, too big for the memory, or one that won't load,
 * and it is the Adlib. */
#include <dirent.h>
#include "synth.h"
#define CORE_SYS "doom"          /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "Doom (PrBoom)"
#define CORE_ROMS_LINE1 "Put doom.wad, doom2.wad, chex.wad"
#define CORE_ROMS_LINE2 "(any .wad) in roms/doom/ on the SD card"
#define CORE_EXTS "wad"
/* Reset game starts the player again on the same WAD: PrBoom's retro_reset is
   only Doom's End Game (the user, 2026-12-14: "should reset the entire core") */
#define CORE_RESET_RESTARTS

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_RATE, S_CACHE, S_MUSIC, S_CLOCK, S_TURN, S_VIEW, S_N };
/* the soundfonts found (core_init): the Music setting's names after "Adlib" */
/* 4: with the Adlib before and Off after, the 6 names a setting can have */
#define MAX_FONTS 4
static char font_names[MAX_FONTS][16], font_paths[MAX_FONTS][512];
/* not const: the Music row's count and default come from the soundfonts found */
static Setting settings_def[S_N] = {
    /* Doom draws 320x200 for a 4:3 screen: Full (320x240) is its real shape; 1:1
       and Fit keep the square pixels (320x200 with bars) */
    {"scale", "Screen size", "Full is Doom's own shape; 1:1 has bars", 3, 0, {"1:1", "Fit", "Full"}},
    {"smooth", "Smoothing", "Blends the stretched rows of Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* the core has no frameskip: not shown (retro.c reads it) */
    {"frameskip", "Frameskip", "", 2, 0, {"Auto", "Off"}},
    {"rate", "Frame rate", "60 is smoother but twice the work. Next start", 2, 0, {"35", "60"}},
    /* the core's cache for pictures and sounds (prboom-purge_limit): big maps
       stutter less with more. Doom II's WAD is 14 MB and read whole as well */
    {"cache", "Cache size", "Big maps stutter less with more. Next start", 3, 1, {"8 MB", "16 MB", "24 MB"}},
    /* Off after the soundfonts, so a saved Adlib or soundfont keeps its number.
       Off: no music made at all (the core's own "off" player), the effects
       stay; as the old standalone Chex Quest port plays (2026-12-13) */
    {"music", "Music", "Adlib, a soundfont, or Off (faster). Next start", 2, 0,
     {"Adlib", "Off"}},
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 4, {"533", "600", "650", "700", "740", "780"}},
    /* the stick turns as Doom's arrow keys: slowly for the first 6 tics, then
       123 degrees a second (246 running); faster multiplies both */
    {"turn", "Turn speed", "How fast the stick turns: Doom's own, or faster", 3, 0, {"Doom's", "1.5x", "2x"}},
    /* the 3D view, in a black border (fix_prboom.py): Doom's old screen sizes
       9 and 8. 90% to start with (the user, 2026-12-13: big rooms were slow) */
    {"view", "View size", "Smaller is less to draw: faster in big rooms", 3, 1, {"100%", "90%", "80%"}},
};
static const int emu_rows[] = {S_VIEW, S_RATE, S_CACHE, S_MUSIC, S_CLOCK, -1};
static const int rows_after_buttons[] = {S_TURN, -1};

/* the core's "Classic" pad (gp_classic in its libretro.c): B strafe (held), A use,
   X fire, Y run, L and R strafe left and right, L2 and R2 the weapons, L3 always
   run on and off, R3 a quick turn, Select the map, Start the menu. In the menus
   A and X choose, B goes back. */
enum { ACT_NONE, ACT_FIRE, ACT_USE, ACT_RUN, ACT_STRAFE, ACT_STRAFE_L, ACT_STRAFE_R,
       ACT_WPN_NEXT, ACT_WPN_PREV, ACT_AUTORUN, ACT_TURN180, ACT_MAP, ACT_MENU, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "Fire", "Use", "Run", "Strafe (hold)",
    "Strafe left", "Strafe right", "Next weapon", "Last weapon", "Always run", "Turn around",
    "Map", "Menu"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_A,
    RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_L,
    RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_R2, RETRO_DEVICE_ID_JOYPAD_L2,
    RETRO_DEVICE_ID_JOYPAD_L3, RETRO_DEVICE_ID_JOYPAD_R3, RETRO_DEVICE_ID_JOYPAD_SELECT,
    RETRO_DEVICE_ID_JOYPAD_START};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II: B (right) fires, Y (bottom) uses
   doors and switches, A (left) runs while held, X (top) changes weapon; the
   shoulders strafe; HELP I is Doom's menu, HELP II the map. The stick moves and
   turns. */
#define MAP_VERSION 1
static const int map_def[8] = {ACT_RUN, ACT_FIRE, ACT_WPN_NEXT, ACT_USE, ACT_STRAFE_L, ACT_STRAFE_R,
    ACT_MENU, ACT_MAP};

static int set[S_N];

static const char *option(const char *key)
{
    static const char *const fixed[][2] = {
        {"prboom-resolution", "320x200"}, {"prboom-render_threads", "OFF"},
        {"prboom-color_format", "16bits"}, {"prboom-hdr_emissive", "off"},
        {"prboom-mouse_on", "disabled"}, {"prboom-wall_decals", "disabled"},
        {"prboom-dynlight_wall_falloff", "disabled"}, {"prboom-find_recursive_on", "disabled"},
        {"prboom-rumble", "disabled"}, {"prboom-mmap_wads", "disabled"},
        {"prboom-analog_deadzone", "15"}, {"prboom-complevel", "-1"},
        {"prboom-sound_samplerate", "32000"},   /* its lowest: the frontend resamples */
    };
    static const char *const cache[3] = {"8", "16", "24"};
    if (!strcmp(key, "prboom-purge_limit")) return cache[set[S_CACHE]];
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++)
        if (!strcmp(fixed[i][0], key)) return fixed[i][1];
    return NULL;
}

/* the size the picture is drawn at, for 320x200: 1:1 and Fit 320x200 (it fills
   the width already), Full 320x240 (Doom's 4:3) */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    if (mode == 2) *ow = SCR_W, *oh = SCR_H;
    else if (mode == 0 || w > SCR_W || h > SCR_H) *ow = w, *oh = h;
    else if (w * SCR_H <= h * SCR_W) *ow = (w * SCR_H / h) & ~3, *oh = SCR_H;
    else *ow = SCR_W, *oh = h * SCR_W / w;
}

static int core_more_sound(int frames) { (void)frames; return 0; }
static void core_pc_sample(void) {}
static void core_pc_report(void) {}
static void core_patch_rom(void *data, size_t size, const char *dir) { (void)data, (void)size, (void)dir; }
/* the core's frame rate (its "uncapped_framerate": 0 is 35 frames a second, 3 is
   60), set as its own menu does: it tells the frontend the new timing */
extern int movement_smooth;
void M_ChangeFramerate(void);

/* ---- the soundfont music (see the top) */
static tsf *mfont;                          /* the soundfont, NULL: the Adlib */
static Player *mpl;
static int mpl_rate;
static struct { uint32_t t; uint8_t b[3], n; } mq[1024];   /* this frame's events; t: us */
static int mq_n;
static uint32_t mq_t;                       /* the time of the last byte, in the frame */
static uint8_t mcur[3], mcur_n, mcur_want, msysex;
static uint32_t mcur_t;
static int16_t mtmp[512 * 2];
static unsigned long long mstat_frames, mstat_events, mstat_dropped, mstat_late;
static double mstat_s, mstat_max;           /* the synth's time, since the last report */
static int mstat_n;

static int font_cmp(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }
/* the .sf2 files in dir, sorted, into the list (up to MAX_FONTS in all) */
static void fonts_from(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) return;
    char found[32][256];
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < 32) {
        size_t l = strlen(de->d_name);
        if (de->d_name[0] != '.' && l > 4 && l < 256 && !strcasecmp(de->d_name + l - 4, ".sf2"))
            snprintf(found[n++], 256, "%.250s", de->d_name);
    }
    closedir(d);
    qsort(found, (size_t)n, sizeof found[0], font_cmp);
    for (int i = 0; i < n && settings_def[S_MUSIC].n - 1 <= MAX_FONTS; i++) {
        int k = settings_def[S_MUSIC].n - 2;
        snprintf(font_paths[k], sizeof font_paths[k], "%.250s/%.250s", dir, found[i]);
        char name[256];
        snprintf(name, sizeof name, "%.250s", found[i]);
        name[strlen(name) - 4] = 0;
        if (strlen(name) > 15) strcpy(name + 12, "...");
        snprintf(font_names[k], sizeof font_names[k], "%s", name);
        settings_def[S_MUSIC].names[k + 1] = font_names[k];
        settings_def[S_MUSIC].names[k + 2] = "Off";
        settings_def[S_MUSIC].n++;
    }
}
/* Chex Quest's words and monsters (chex.exe's changes): Simon Howard's
   chex.deh, shipped in the app folder's doom/ ("You may do anything you like
   with this file"; frontend/chex/). The core uses one beside chex.wad first. */
const char *caanoo_chex_deh;
static char chex_deh_path[300];

/* before the settings are read: the soundfonts there are, in BENCO MIDI's
   folder first (its own), then midi/soundfonts/; a soundfont by default.
   And the app's chex.deh. */
#define CORE_HAS_INIT
static void core_init(void)
{
    snprintf(chex_deh_path, sizeof chex_deh_path, "%s/doom/chex.deh", app_dir);
    if (access(chex_deh_path, R_OK) == 0) caanoo_chex_deh = chex_deh_path;
    char dir[320];
    snprintf(dir, sizeof dir, "%s/apps/bencomidi", root_dir);
    fonts_from(dir);
    snprintf(dir, sizeof dir, "%s/midi/soundfonts", root_dir);
    fonts_from(dir);
    settings_def[S_MUSIC].def = settings_def[S_MUSIC].n > 2;
    logf_("soundfonts: %d\n", settings_def[S_MUSIC].n - 2);
}

/* memory a soundfont may use: free plus page cache (as BENCO MIDI) */
static long long mem_avail(void)
{
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[128];
    long kb;
    long long total = 0;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "MemFree: %ld", &kb) == 1 || sscanf(line, "Cached: %ld", &kb) == 1 ||
            sscanf(line, "Buffers: %ld", &kb) == 1)
            total += kb;
    fclose(f);
    return total * 1024;
}
/* room left for the WAD (Doom II's: 14 MB), the core's cache (up to 24) and
   the rest of the core */
#define DOOM_ROOM (48LL << 20)
static void load_progress(long done, long total);   /* retro.c: the loading bar */

static void font_load(void)
{
    int k = set[S_MUSIC] - 1;
    if (k < 0 || k >= settings_def[S_MUSIC].n - 2) return;     /* the Adlib, or Off */
    const char *path = font_paths[k];
    struct stat st;
    long long avail = mem_avail();
    if (stat(path, &st) != 0) { logf_("soundfont %s: not there; the Adlib\n", path); return; }
    if (avail > 0 && (long long)st.st_size + DOOM_ROOM > avail) {
        logf_("soundfont %s: %lld MB, memory free %lld MB: too big; the Adlib\n", path,
              (long long)st.st_size >> 20, avail >> 20);
        return;
    }
    char err[128];
    double t0 = now_s();
    mfont = synth_load(path, test_frames ? NULL : load_progress, err, sizeof err);
    load_progress(0, 0);
    if (!mfont) { logf_("soundfont %s: %s; the Adlib\n", path, err); return; }
    mpl_rate = (int)out_rate;
    mpl = player_new(mfont, mpl_rate, 64);
    if (!mpl) { synth_free(mfont), mfont = NULL; logf_("soundfont: out of memory; the Adlib\n"); return; }
    player_set_limit(mpl, 48);
    logf_("soundfont %s: %d presets, %lld KB, loaded in %.1f s\n", path, synth_preset_count(mfont),
          (long long)st.st_size >> 10, now_s() - t0);
}

/* the core's MIDI out: bytes into whole messages, each at its time in the frame */
static bool midi_in_on(void) { return false; }
static bool midi_out_on(void) { return mpl != NULL; }
static bool midi_read(uint8_t *b) { (void)b; return false; }
static bool midi_flush(void) { return true; }
static bool midi_write(uint8_t b, uint32_t delta_us)
{
    mq_t += delta_us;
    if (b >= 0xF8) return true;                     /* real time: nothing to do */
    if (b >= 0x80) {
        msysex = b == 0xF0, mcur_n = 0, mcur_want = 0;
        if (b >= 0xF0) return true;                 /* system exclusive and common: skipped */
        int ty = b & 0xF0;
        mcur[0] = b, mcur_n = 1, mcur_t = mq_t;
        mcur_want = ty == 0xC0 || ty == 0xD0 ? 2 : 3;
        return true;
    }
    if (msysex || !mcur_want) return true;
    mcur[mcur_n++] = b;
    if (mcur_n < mcur_want) return true;
    if (mq_n < (int)(sizeof mq / sizeof mq[0])) {
        mq[mq_n].t = mcur_t, mq[mq_n].n = mcur_want;
        memcpy(mq[mq_n].b, mcur, 3);
        mq_n++;
    } else {
        player_midi(mpl, mcur, mcur_want);          /* a full queue: at once */
        mstat_dropped++;
    }
    mstat_events++;
    mcur_n = 1, mcur_t = mq_t;                      /* running status */
    return true;
}
static struct retro_midi_interface midi_iface = {midi_in_on, midi_out_on, midi_read, midi_write, midi_flush};

#define CORE_HAS_ENV
static bool core_environment(unsigned cmd, void *data)
{
    if (cmd != RETRO_ENVIRONMENT_GET_MIDI_INTERFACE) return false;
    if (!mfont) font_load();
    if (data) *(struct retro_midi_interface *)data = midi_iface;
    return true;
}

/* the music added to the effects: as is up to 20000, then bent smoothly
   towards full scale, as the core's own mix (fix_prboom.py): a hard clamp
   was the "crunchy" sound */
static inline int16_t soft_limit(int a)
{
    const unsigned knee = 20000, r = 32767 - knee;
    if (a >= -(int)knee && a <= (int)knee) return (int16_t)a;
    unsigned x = (unsigned)(a > 0 ? a : -a) - knee;
    if (x > 300000) x = 300000;
    x = knee + r * x / (r + x);
    return (int16_t)(a > 0 ? (int)x : -(int)x);
}
static unsigned long long mstat_limited;

static void music_report(void)
{
    if (!mpl || !mstat_n) return;
    logf_("soundfont music: %.1f ms a frame (most %.1f), %d voices now; %llu frames, %llu events "
          "(%llu past their frame's end, %llu not queued), at %d Hz; %llu samples limited\n",
          mstat_s * 1000 / mstat_n, mstat_max * 1000, player_voices(mpl), mstat_frames,
          mstat_events, mstat_late, mstat_dropped, mpl_rate, mstat_limited);
    mstat_s = 0, mstat_max = 0, mstat_n = 0;
}
/* at the end of a run: the music since the last report (a short run has none) */
#define CORE_HAS_END
static void core_end(void) { music_report(); }

static void mix_render(int16_t *buf, int frames)
{
    while (frames > 0) {
        int n = frames > 512 ? 512 : frames;
        player_render(mpl, mtmp, n, 256);
        for (int i = 0; i < 2 * n; i++) {
            int v = buf[i] + mtmp[i];
            if (v > 20000 || v < -20000) mstat_limited++;
            buf[i] = soft_limit(v);
        }
        buf += 2 * n, frames -= n;
    }
}
/* after each frame: the frame's sound (at the device's rate, out_rate) gets the
   music, each event at its place in it */
#define CORE_HAS_MIX
static void core_mix(int16_t *buf, int frames)
{
    if (!mpl) return;
    double t0 = now_s();
    if (abs((int)out_rate - mpl_rate) > mpl_rate / 200) {      /* the device's real rate */
        mpl_rate = (int)out_rate;
        player_set_rate(mpl, mpl_rate);
    }
    int done = 0;
    for (int i = 0; i < mq_n; i++) {
        int at = (int)((unsigned long long)mq[i].t * (unsigned)mpl_rate / 1000000u);
        if (at > frames) at = frames, mstat_late++;
        if (at > done) mix_render(buf + 2 * done, at - done), done = at;
        player_midi(mpl, mq[i].b, mq[i].n);
    }
    if (frames > done) mix_render(buf + 2 * done, frames - done);
    mq_n = 0, mq_t = 0, mcur_t = 0;
    double dt = now_s() - t0;
    mstat_s += dt, mstat_n++;
    if (dt > mstat_max) mstat_max = dt;
    if (++mstat_frames == 350 || mstat_frames % 2100 == 0) music_report();   /* 10 s in, then each minute */
}

/* the core's music player: "libretro" (4 in this build, no Fluidsynth) with a
   soundfont, else the Adlib (1); the Music setting's Off, Off (0). Set at each
   start and when the settings close: Doom's own menu (its own Off too) only
   changes it until then, and the core's saved prboom.cfg can't keep it off */
extern int midi_player;
void S_RestartMusic(void);
extern int angleturn[3];                    /* fixed_t: Doom's turn speeds, a frame */
extern int caanoo_view_shrink;               /* the view 0, 1 or 2 steps smaller (fix_prboom.py) */
extern int screenblocks;                     /* the status bar shown (0) or not (1) */
void R_SetViewSize(int blocks);
static void core_started(void)
{
    if (caanoo_view_shrink != set[S_VIEW]) {
        caanoo_view_shrink = set[S_VIEW];
        R_SetViewSize(screenblocks);        /* the core sizes the view again before the next frame */
        logf_("view size %s\n", settings_def[S_VIEW].names[set[S_VIEW]]);
    }
    movement_smooth = set[S_RATE] ? 3 : 0;
    M_ChangeFramerate();                    /* also Doom's own turn speeds (fix_prboom.py) */
    for (int i = 0; i < 3; i++) angleturn[i] = angleturn[i] * (2 + set[S_TURN]) / 2;
    static int turn_logged = -1;
    if (turn_logged != angleturn[0])
        logf_("turn speeds a frame: %d, running %d, slow start %d (65536 a full turn)\n",
              angleturn[0], angleturn[1], angleturn[2]), turn_logged = angleturn[0];
    int off = set[S_MUSIC] == settings_def[S_MUSIC].n - 1;
    int want = off ? 0 : mpl ? 4 : 1;
    static int music_logged = -1;
    if (music_logged != want) logf_("music: %s\n", off ? "off" : mpl ? "the soundfont" : "the Adlib"), music_logged = want;
    if (midi_player != want) {
        midi_player = want;
        S_RestartMusic();
    }
}
static const char *core_load_hint(void) { return NULL; }
/* Strife (strife1.wad, the demo strife0.wad, its voices.wad) is a game of its
   own on Doom's engine: its levels are MAP01-MAP34, so the core takes it for
   Doom II and fails on the monsters and sprites Doom has and Strife doesn't.
   Known by its name, its ENDOOM screen (ENDSTRF) or, in an IWAD, its global
   conversations (SCRIPT00) */
#define CORE_HAS_REFUSE
static const char *core_refuse(const char *rom)
{
    static const char why[] = "This player can't run Strife.";
    const char *b = strrchr(rom, '/');
    b = b ? b + 1 : rom;
    if (!strcasecmp(b, "strife1.wad") || !strcasecmp(b, "strife0.wad") || !strcasecmp(b, "voices.wad"))
        return why;
    FILE *f = fopen(rom, "rb");
    if (!f) return NULL;
    unsigned char h[12];
    int found = 0;
    if (fread(h, 1, 12, f) == 12 && (!memcmp(h, "IWAD", 4) || !memcmp(h, "PWAD", 4))) {
        int iwad = !memcmp(h, "IWAD", 4);
        int32_t n = (int32_t)(h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24);
        int32_t off = (int32_t)(h[8] | h[9] << 8 | h[10] << 16 | (uint32_t)h[11] << 24);
        unsigned char e[16];
        if (n > 0 && n < 100000 && off > 0 && fseek(f, off, SEEK_SET) == 0)
            for (int32_t i = 0; i < n && !found && fread(e, 1, 16, f) == 16; i++)
                found = !strncmp((char *)e + 8, "ENDSTRF", 8) || (iwad && !strncmp((char *)e + 8, "SCRIPT00", 8));
    }
    fclose(f);
    return found ? why : NULL;
}
