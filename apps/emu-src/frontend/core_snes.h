/* Snes9x 2002 (SNES): what the frontend needs to know about its core. Included by
 * retro.c after Setting and the K_ keys are defined. */
#define CORE_SYS "snes"           /* roms/, saves/ and settings_*.cfg names */
#define CORE_TITLE "SNES (Snes9x 2002)"
#define CORE_ROMS_LINE1 "Put .sfc or .smc files in"
#define CORE_ROMS_LINE2 "roms/snes/ on the SD card"

enum { S_SCALE, S_SMOOTH, S_FPS, S_SYNC, S_FSKIP, S_TRANS, S_FILTER, S_SNDHACK, S_SLOWDOWN, S_HACKS, S_CLOCK,
       S_SNDRATE, S_ECHO, S_SNDSMOOTH, S_N };
static const Setting settings_def[S_N] = {
    {"scale", "Screen size", "1:1 sharpest; 8:7 square pixels; Full as on a TV", 3, 0, {"1:1", "8:7", "Full"}},
    {"smooth", "Smoothing", "Blends the doubled pixels of 8:7 and Full", 2, 0, {"Off", "On"}},
    {"fps", "Show FPS", "Frames drawn per second, top left", 2, 0, {"Off", "On"}},
    {"sync", "Screen sync", "No tearing; On also sets the screen's rate", 3, 0, {"On", "Swap only", "Off"}},
    /* Auto by default again: it now times itself and skips only where that pays
       (retro.c, cost_draw): little in Mega Man 7's miniboss (5%), a lot in Plok
       (30%) (device, 2026-12-12) */
    {"frameskip", "Frameskip", "Auto skips only when behind and it helps", 5, 0,
     {"Auto", "Off", "Skip 1", "Skip 2", "Skip 3"}},
    {"transparency", "Transparency", "Off is faster, but see-through things go wrong", 2, 0, {"On", "Off"}},
    {"filter", "Sound filter", "Softens the treble, like a real SNES", 2, 0, {"Off", "On"}},
    /* PocketSNES's "Audio Performance hack" (core_started). On by default since
       2026-12-13: with Fast sound and 740 MHz, Mega Man 7's miniboss ran at 55-60
       frames a second (the user, device) */
    {"soundhack", "Fast sound CPU", "Faster; a few games' sound may go wrong", 2, 1, {"Off", "On"}},
    {"slowdown", "Less slowdown", "Faster SNES CPU: costs Caanoo speed. Next start", 3, 0,
     {"Off", "Some", "Max"}},
    {"hacks", "Speed hacks", "From bios/snesadvance.dat on the SD. Next start", 2, 0, {"On", "Off"}},
    /* 740 by default since 2026-12-13, as the PS1 and Doom (the user's choice) */
    {"cpu", "CPU speed", "Caanoo MHz. Too fast can freeze it. Next start", 6, 4, {"533", "600", "650", "700", "740", "780"}},
    /* "Fast sound" (2026-12-13, the user's choice of the cheap tricks offered)
       was these three at once; split 2026-12-14 (Final Fantasy II goes wrong
       with it: which part?). The defaults are Fast sound's. The core mixes at
       22050 Hz (the Caanoo's rate; no resampling), set as a game loads: next
       start. Echo and sample smoothing (S9xFastSound, added by
       cores/fix_snes_asm.py) change at once. An old "fastsound" is all three
       (core_old_setting). */
    {"sndrate", "Sound rate", "22 kHz mixes fewer samples (SNES: 32). Next start", 2, 1, {"32 kHz", "22 kHz"}},
    {"echo", "Echo", "The SNES's reverb. Off is a bit faster", 2, 1, {"On", "Off"}},
    {"sndsmooth", "Sound smoothing", "Smooths samples between their points. Off: faster", 2, 1, {"On", "Off"}},
};
static const int emu_rows[] = {S_FSKIP, S_TRANS, S_FILTER, S_SNDRATE, S_ECHO, S_SNDSMOOTH, S_SNDHACK, S_SLOWDOWN,
                               S_HACKS, S_CLOCK, -1};
static const int rows_after_buttons[] = {-1};

enum { ACT_NONE, ACT_A, ACT_B, ACT_X, ACT_Y, ACT_L, ACT_R, ACT_START, ACT_SELECT, ACT_N };
static const char *const act_names[ACT_N] = {"Nothing", "A", "B", "X", "Y", "L", "R", "Start", "Select"};
static const int act_retro[ACT_N] = {-1, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
    RETRO_DEVICE_ID_JOYPAD_X, RETRO_DEVICE_ID_JOYPAD_Y,
    RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT};
/* Caanoo A, B, X, Y, L, R, HELP I, HELP II, by position: the Caanoo's diamond is X
   top, A left, B right, Y bottom; the SNES's X top, Y left, A right, B bottom (user,
   2026-12-12). Version 1 guessed the Wiz's layout: a settings.cfg still holding that
   is moved to this one. */
#define MAP_VERSION 2
static const int map_def[8] = {ACT_Y, ACT_A, ACT_X, ACT_B, ACT_L, ACT_R, ACT_START, ACT_SELECT};
static const int map_old_def[8] = {ACT_Y, ACT_A, ACT_B, ACT_X, ACT_L, ACT_R, ACT_START, ACT_SELECT};

static int set[S_N];

/* settings files from before the split: fastsound=1 is 22 kHz, no echo, no
   smoothing; 0 is the SNES's own sound */
#define CORE_HAS_OLDSET
static int core_old_setting(const char *k, const char *v)
{
    if (strcmp(k, "fastsound")) return 0;
    int on = atoi(v) != 0;
    set[S_SNDRATE] = set[S_ECHO] = set[S_SNDSMOOTH] = on;
    return 1;
}

static const char *option(const char *key)
{
    static const char *const skip[5] = {"auto", "disabled", "fixed_interval", "fixed_interval", "fixed_interval"};
    static const char *const interval[5] = {"1", "1", "1", "2", "3"};
    static const char *const slow[3] = {"disabled", "compatible", "max"};
    if (!strcmp(key, "snes9x2002_frameskip")) return skip[set[S_FSKIP]];
    if (!strcmp(key, "snes9x2002_frameskip_interval")) return interval[set[S_FSKIP]];
    if (!strcmp(key, "snes9x2002_frameskip_threshold")) return "33";
    if (!strcmp(key, "snes9x2002_transparency")) return set[S_TRANS] ? "disabled" : "enabled";
    if (!strcmp(key, "snes9x2002_low_pass_filter")) return set[S_FILTER] ? "enabled" : "disabled";
    if (!strcmp(key, "snes9x2002_low_pass_range")) return "60";
    if (!strcmp(key, "snes9x2002_overclock_cycles")) return slow[set[S_SLOWDOWN]];
    if (!strcmp(key, "snes9x2002_fast_sound")) return set[S_SNDRATE] ? "enabled" : "disabled";   /* the rate */
    return NULL;
}

/* the size the picture is drawn at. Hi-res (512 wide) and interlaced (448 high)
   frames count as half that. 1:1; 8:7: the SNES's square-pixel shape, 292 x 224;
   Full: 320x240, the shape a TV gave it (4:3). */
static void core_screen(int w, int h, int mode, int *ow, int *oh)
{
    int bw = w > SCR_W ? w / 2 : w, bh = h > SCR_H ? h / 2 : h;
    *ow = mode == 0 ? bw : mode == 1 ? (bw * 8 / 7) & ~3 : SCR_W;
    *oh = mode == 2 ? SCR_H : bh;
}

static const char *core_load_hint(void) { return NULL; }
/* More sound when the emulation is behind: the SNES sound chip's mixer (Snes9x's
   own S9xMixSamples, what retro_run calls each frame) asked for more, so the
   notes play on and the game only runs a little slower, as PocketSNES does,
   instead of gaps of silence (crackle). The chip's voices run a little ahead of
   the emulated time; the music's next notes come when the game gets there.
   Returns 1: it made some. */
extern void S9xMixSamples(signed short *buffer, int sample_count);
static int core_more_sound(int frames)
{
    static int16_t b[512 * 2];             /* the mixer's limit is 882 frames a call */
    while (frames > 0) {
        int k = frames < 512 ? frames : 512;
        S9xMixSamples(b, k * 2);
        audio_batch(b, (size_t)k);
        frames -= k;
    }
    return 1;
}
static void core_pc_sample(void) {}
static void core_pc_report(void) {}

/* Speed hacks: snesadvance.dat (SNES Advance's list, as PocketSNES used it on the
 * Caanoo; the user's own copy, in bios/ on the SD card). One game a line:
 *   CRC32 of the ROM without its 512-byte header|title|...|addr=value,addr=value
 * addr: an offset into the ROM (no header), value: the bytes, in hex, in order.
 * Most patches turn a game's busy-wait loop (e.g. Mega Man 7 (U): LDA $00D4; BEQ -5
 * at 0xA8) into opcode 42 (WDM) + the branch: Snes9x then skips to the next event
 * instead of running the loop (cpuops.c Op42); others are NOPs (EA). */
static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    while (n--) c = t[(c ^ *p++) & 0xff] ^ (c >> 8);
    return ~c;
}

/* after a game is loaded, reset or a state loaded, and when the settings
   close: PocketSNES's "Audio Performance hack" (notaz's; cores/fix_snes_asm.py,
   S9xSoundHack). The sound CPU runs once a scanline instead of between every
   main-CPU instruction. A state load sets the core back to the normal way. */
extern void S9xSoundHack(int on);
extern void S9xFastSound(int no_echo, int no_smoothing);
static void core_started(void)
{
    static int rate = -1, echo = -1, smooth = -1;
    if (rate < 0) rate = set[S_SNDRATE], logf_("sound rate %s\n", rate ? "22050 Hz" : "32040 Hz (the SNES's)");
    if (set[S_ECHO] != echo || set[S_SNDSMOOTH] != smooth)
        logf_("echo %s, sound smoothing %s\n", set[S_ECHO] ? "off" : "on", set[S_SNDSMOOTH] ? "off" : "on");
    echo = set[S_ECHO], smooth = set[S_SNDSMOOTH];
    S9xFastSound(set[S_ECHO], set[S_SNDSMOOTH]);
    static int last = -1;
    S9xSoundHack(set[S_SNDHACK]);
    if (set[S_SNDHACK] != last) logf_("fast sound CPU %s\n", set[S_SNDHACK] ? "on" : "off");
    last = set[S_SNDHACK];
}

static void core_patch_rom(void *data, size_t size, const char *dir)
{
    if (set[S_HACKS] != 0 || !data || size < 0x8000) return;
    size_t head = size % 1024 == 512 ? 512 : 0;
    uint8_t *rom = (uint8_t *)data + head;
    size_t n = size - head;
    char path[300], want[16], line[4096];
    snprintf(path, sizeof path, "%s/snesadvance.dat", dir);
    FILE *f = fopen(path, "r");
    if (!f) { logf_("speed hacks: no %s\n", path); return; }
    snprintf(want, sizeof want, "%08X|", crc32_of(rom, n));
    int found = 0, applied = 0, bad = 0;
    while (fgets(line, sizeof line, f)) {
        if (strncasecmp(line, want, 9)) continue;
        found = 1;
        char *last = strrchr(line, '|');
        if (!last) break;
        for (char *p = last + 1; *p;) {
            char *eq = strchr(p, '='), *end = strchr(p, ',');
            if (!end) end = p + strlen(p);
            if (eq && eq < end) {
                unsigned long a = strtoul(p, NULL, 16);
                char *v = eq + 1;
                int digits = 0;
                while (v + digits < end && isxdigit((unsigned char)v[digits])) digits++;
                if (digits && digits % 2 == 0 && a + digits / 2 <= n) {
                    for (int k = 0; k < digits; k += 2) {
                        char hx[3] = {v[k], v[k + 1], 0};
                        rom[a + k / 2] = (uint8_t)strtoul(hx, NULL, 16);
                    }
                    applied++;
                } else bad++;
            }
            p = *end ? end + 1 : end;
        }
        break;
    }
    fclose(f);
    if (!found) logf_("speed hacks: none listed for this game (CRC %.8s)\n", want);
    else logf_("speed hacks: %d applied%s\n", applied, bad ? ", some unreadable" : "");
}
