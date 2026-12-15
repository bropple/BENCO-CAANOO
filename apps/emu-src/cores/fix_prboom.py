#!/usr/bin/env python3
"""Changes to a copy of libretro PrBoom's sources for the Caanoo. build_prboom.sh
runs it on build/prboom/src after each rsync; the clone in cores/prboom stays
as cloned.

  python3 -I fix_prboom.py path/to/prboom/src

The Adlib music's resampler in integers (src/opl.c). Since 2026-06 the core
emulates the OPL2 chip at its own 49716 Hz and resamples each output sample
with a 32-tap windowed-sinc filter in float (libretro-prboom 821bd08, de0180a,
83fddbe). The Caanoo has no FPU: every float operation is a library call, and
under qemu that filter took over half of the program's time (OPL_Resample_Frame
19%, __aeabi_fadd 15%, __aeabi_l2f 12%, 2026-12-13, Doom's demo, music on).
Here the same filter's coefficients are kept in Q15 as well, and the sum is
64-bit integer multiply-adds (SMLAL); the gain is Q16. The float path stays for
the core's float output lane, which this frontend doesn't use. The table is
still built in double, once, when the music starts.

The MIDI output's timing (src/libretro_midiout.c). It sends a chunk's events
(a frame's: 914 samples at 32 kHz and 35 frames a second) with delta_us 0, so
a frontend synth can only start them all together: up to 29 ms off. Here each
write carries the time since the one before, counted from the chunk's start,
so a frame's deltas add up to where each event falls in that frame's sound
(2026-12-13, for the Doom player's soundfont music, frontend/core_doom.h).

The keyboard (and d-pad, and so the Caanoo's stick) turn speed (src/g_game.c).
G_ScaleMovementToFramerate, run by M_ChangeFramerate (its menu, and the
frontend at each start), sets angleturn to 320/640/160 x 35/fps: half of
Doom's own 640/1280/320 a tic, at 35 frames a second and at 60 (TryRunTics
builds a ticcmd each frame and adds the frames' turns up). Turning was 61
degrees a second walking where Doom's is 123 (the user: "way too low",
2026-12-13). Here it is Doom's own, x 35/fps.

Chex Quest (the user, 2026-12-13: "the chapters are still DOOM, and the
pickups say bullets"). Its chex.wad carries a PWAD header but is a whole game;
libretro.c plays such a file over doom.wad whenever doom.wad is in the folder
(it plays it alone only when no IWAD is found). Here a PWAD with everything a
game needs (PLAYPAL, COLORMAP, PNAMES, TEXTURE1, STBAR, GENMIDI, ENDOOM: an
add-on that brings its own palette doesn't bring the Adlib's instruments and
the DOS end screen) is played alone. With chex.wad as the IWAD, chex_quest is
set (d_main.c) and the game is Chex Quest's, as Chocolate Doom plays it: no
episode menu (New Game goes to the skill), and it ends after E1M5. Its words
and monsters' behavior were in chex.exe, not the WAD: they come from chex.deh
(Chocolate Doom's patch, from idgames: utils/exe_edit/patches/chexdeh.zip),
which libretro.c loads from beside chex.wad by name; with none there, the
one the frontend names (caanoo_chex_deh: the app's own copy). Its readme
lists what a patch can't do and chex.exe did: the episode menu, the end
after E1M5 (both above), and monsters drop no ammo (p_inter.c; the warp
cheat and the map names of E2-E4 don't matter here). chex2.wad (Chex Quest 2,
no palette of its own) is played over chex.wad, not doom.wad, with the same
rules and chex.deh. chex3.wad (Chex Quest 3, made for ZDoom: three episodes,
its own MAPINFO and LANGUAGE, which the core reads) is played alone and gets
chex.deh too, as ZDoom builds it on Chex Quest's definitions (the pickups
said "Picked up a clip"); its own LANGUAGE strings are put back after the
patch (d_main.c), so they keep the last word. Its level names already start
"E1M1: ", so the automap doesn't add the map's name again (hu_stuff.c).
Its monsters drop nothing, as Chex Quest's.

A smaller view (r_main.c): this core keeps only two view sizes, the whole
width with or without the status bar. caanoo_view_shrink (the frontend's
View size) makes it 90% or 80% of that, centered in a black border, as
Doom's screen sizes 9 and 8 were: less to draw in big rooms.

The sound's clipping (libretro/libretro_sound.c). The effects are added at
full volume (a full-scale sample at volume 127 is full scale by itself) and
the sum clamped: under qemu, Chex Quest's demos clipped 127,000 samples a
minute with the Adlib music (the user: "the music gets a bit crunchy",
2026-12-13). Here the sum goes through a soft limiter instead: unchanged up
to 20000, then bending smoothly towards full scale; the Adlib's own output
(src/opl.c, loud enough to clip alone) too. Then none reached full scale.
"""
import sys

FIXES = [  # (what, old, new): each old must occur exactly once
    ("the Q15 table",
     "static float        opl_rs_tab[OPL_RS_NP][OPL_RS_NTAPS];\n",
     "static float        opl_rs_tab[OPL_RS_NP][OPL_RS_NTAPS];\n"
     "static int32_t      opl_rs_tabq[OPL_RS_NP][OPL_RS_NTAPS]; /* the same, Q15 (caanoo fix) */\n"),
    ("filling it",
     "                opl_rs_tab[p][t] = (float)((double)opl_rs_tab[p][t] * inv);\n"
     "        }\n"
     "    }\n"
     "}\n",
     "                opl_rs_tab[p][t] = (float)((double)opl_rs_tab[p][t] * inv);\n"
     "        }\n"
     "    }\n"
     "    /* Q15, rounded: the integer resampler's coefficients (caanoo fix) */\n"
     "    for (p = 0; p < OPL_RS_NP; p++)\n"
     "        for (t = 0; t < OPL_RS_NTAPS; t++)\n"
     "        {\n"
     "            double v = (double)opl_rs_tab[p][t] * 32768.0;\n"
     "            opl_rs_tabq[p][t] = (int32_t)(v < 0 ? v - 0.5 : v + 0.5);\n"
     "        }\n"
     "}\n"),
    ("the resampler in integers",
     "static float OPL_Resample_Frame (void)\n{",
     "static int64_t OPL_Resample_FrameQ (void)\n{"),
    ("its filter sum",
     "        const float *k = opl_rs_tab[(opl_rs_frac >> OPL_RS_PSHIFT) & (OPL_RS_NP - 1)];\n"
     "        int   base = ridx - (OPL_RS_NZ - 1);\n"
     "        float acc  = 0.0f;\n"
     "        int   t;\n"
     "\n"
     "        for (t = 0; t < OPL_RS_NTAPS; t++)\n"
     "        {\n"
     "            int j = base + t;\n"
     "            // zero-pad history before the stream start (startup transient)\n"
     "            if (j >= 0)\n"
     "                acc += (float)opl_nsrc[j] * k[t];\n"
     "        }\n"
     "\n"
     "        opl_rs_frac += opl_rs_step;\n"
     "        return acc;\n"
     "    }\n"
     "}\n",
     "        const int32_t *k = opl_rs_tabq[(opl_rs_frac >> OPL_RS_PSHIFT) & (OPL_RS_NP - 1)];\n"
     "        int     base = ridx - (OPL_RS_NZ - 1);\n"
     "        int64_t acc  = 0;                       /* Q15 (caanoo fix) */\n"
     "        int     t;\n"
     "\n"
     "        for (t = 0; t < OPL_RS_NTAPS; t++)\n"
     "        {\n"
     "            int j = base + t;\n"
     "            // zero-pad history before the stream start (startup transient)\n"
     "            if (j >= 0)\n"
     "                acc += (int64_t)opl_nsrc[j] * k[t];\n"
     "        }\n"
     "\n"
     "        opl_rs_frac += opl_rs_step;\n"
     "        return acc;\n"
     "    }\n"
     "}\n"
     "\n"
     "/* the float lane's view of the same (caanoo fix) */\n"
     "static float OPL_Resample_Frame (void)\n"
     "{\n"
     "    return (float)OPL_Resample_FrameQ () * (1.0f / 32768.0f);\n"
     "}\n"),
    ("the int16 output in integers",
     "    float  gain = (float) mus_opl_gain * (1.0f / 50.0f);\n"
     "\n"
     "    // Pull `buffer_len` output frames through the resampler and quantize\n"
     "    // once, writing stereo (the OPL is mono; both channels carry the same\n"
     "    // sample).\n"
     "\n"
     "    while (buffer_len > 0)\n"
     "    {\n"
     "        float acc = OPL_Resample_Frame () * gain;\n"
     "        int   s   = (int)(acc < 0.0f ? acc - 0.5f : acc + 0.5f);\n",
     "    /* gain in Q16 (50 = unity): Q15 sample * Q16 gain, rounded (caanoo fix) */\n"
     "    int64_t gain = ((int64_t)mus_opl_gain << 16) / 50;\n"
     "\n"
     "    // Pull `buffer_len` output frames through the resampler and quantize\n"
     "    // once, writing stereo (the OPL is mono; both channels carry the same\n"
     "    // sample).\n"
     "\n"
     "    while (buffer_len > 0)\n"
     "    {\n"
     "        int64_t acc = OPL_Resample_FrameQ () * gain;\n"
     "        int64_t s   = (acc + ((int64_t)1 << 30)) >> 31;\n"),
    ("its clamp, soft",
     "        if (s > 32767)        s = 32767;\n"
     "        else if (s < -32768)  s = -32768;\n"
     "        out[0] = (short) s;\n",
     "        /* soft, as the effects' mix (caanoo fix): as is up to 20000, then\n"
     "         * bent smoothly towards full scale */\n"
     "        if (s > 20000 || s < -20000)\n"
     "        {\n"
     "            unsigned x = (unsigned)(s > 0 ? s : -s) - 20000u;\n"
     "            if (x > 300000u)\n"
     "                x = 300000u;\n"
     "            x = 20000u + 12767u * x / (12767u + x);\n"
     "            s = s > 0 ? (int64_t)x : -(int64_t)x;\n"
     "        }\n"
     "        out[0] = (short) s;\n"),
]

MIDI_FIXES = [
    ("the timed write",
     "static int                 lm_soundrate = 0;\n",
     "static int                 lm_soundrate = 0;\n"
     "\n"
     "/* Each event's time, sent as the write's delta_us (caanoo fix). The music is\n"
     " * rendered once a frame, with the frame's sound: lm_last is where the last\n"
     " * event fell in this frame's chunk (samples), 0 at the chunk's start, so the\n"
     " * deltas of a frame add up to each event's place in its sound. Writes made\n"
     " * outside lm_render carry 0. */\n"
     "static unsigned lm_last, lm_pending_us;\n"
     "static unsigned lm_us(unsigned smp)\n"
     "{\n"
     "   return lm_soundrate > 0 ? (unsigned)((unsigned long long)smp * 1000000u / (unsigned)lm_soundrate) : 0;\n"
     "}\n"
     "static void lm_at(unsigned t)\n"
     "{\n"
     "   if (t < lm_last)\n"
     "      t = lm_last;\n"
     "   lm_pending_us += lm_us(t) - lm_us(lm_last);\n"
     "   lm_last = t;\n"
     "}\n"
     "static int lm_write(unsigned char byte)\n"
     "{\n"
     "   unsigned d = lm_pending_us;\n"
     "   lm_pending_us = 0;\n"
     "   return I_LibretroMidiWrite(byte, d);\n"
     "}\n"
     "#define I_LibretroMidiWrite(b, d) lm_write(b)\n"),
    ("the chunk's start",
     "   memset(vdest, 0, (size_t)length * 2 * sizeof(int16_t));\n",
     "   memset(vdest, 0, (size_t)length * 2 * sizeof(int16_t));\n"
     "   lm_last = 0, lm_pending_us = 0;           /* (caanoo fix) */\n"),
    ("each event at its sample",
     "         lm_apply_event(ev);\n"
     "         emitted = 1;\n",
     "         lm_at(samplesdone);                     /* (caanoo fix) */\n"
     "         lm_apply_event(ev);\n"
     "         emitted = 1;\n"),
]

TURN_FIXES = [
    ("Doom's own turn speeds",
     "  angleturn[0] = (320  * TICRATE) / tic_vars.fps;\n"
     "  angleturn[1] = (640 * TICRATE) / tic_vars.fps;\n"
     "  angleturn[2] = (160  * TICRATE) / tic_vars.fps;\n",
     "  /* Doom's own speeds a tic, shared out over the frames (caanoo fix) */\n"
     "  angleturn[0] = (640  * TICRATE) / tic_vars.fps;\n"
     "  angleturn[1] = (1280 * TICRATE) / tic_vars.fps;\n"
     "  angleturn[2] = (320  * TICRATE) / tic_vars.fps;\n"),
]

WHOLE_FIXES = [
    ("a whole game's lumps",
     "static bool wad_contains_playpal(const char *path, const wadinfo_t *header)\n",
     "/* (caanoo fix) the frontend's own chex.deh, used when none is beside chex.wad */\n"
     "extern const char *caanoo_chex_deh;\n"
     "/* (caanoo fix) chex.deh under chex3.wad: its LANGUAGE strings go back on top */\n"
     "int caanoo_base_deh;\n"
     "\n"
     "/* (caanoo fix) every lump a whole game needs: a PWAD-headed IWAD (chex.wad) */\n"
     "static bool wad_is_whole_game(const char *path, const wadinfo_t *header)\n"
     "{\n"
     "   static const char *const need[] = {\"PLAYPAL\", \"COLORMAP\", \"PNAMES\", \"TEXTURE1\",\n"
     "      \"STBAR\", \"GENMIDI\", \"ENDOOM\"};\n"
     "   unsigned have = 0, all = (1u << (sizeof need / sizeof need[0])) - 1;\n"
     "   int numlumps = LONG(header->numlumps), infotableofs = LONG(header->infotableofs), i;\n"
     "   size_t k;\n"
     "   filelump_t lump;\n"
     "   RFILE *fp;\n"
     "   if (numlumps <= 0 || infotableofs <= 0)\n"
     "      return false;\n"
     "   fp = filestream_open(path, RETRO_VFS_FILE_ACCESS_READ, RETRO_VFS_FILE_ACCESS_HINT_NONE);\n"
     "   if (!fp)\n"
     "      return false;\n"
     "   if (filestream_seek(fp, infotableofs, SEEK_SET) == 0)\n"
     "      for (i = 0; i < numlumps && have != all; i++)\n"
     "      {\n"
     "         if (rfread(&lump, sizeof(lump), 1, fp) != 1)\n"
     "            break;\n"
     "         for (k = 0; k < sizeof need / sizeof need[0]; k++)\n"
     "            if (!strncmp(lump.name, need[k], 8) || (strlen(need[k]) < 8 && !strncmp(lump.name, need[k], strlen(need[k]))\n"
     "                && (lump.name[strlen(need[k])] == 0 || lump.name[strlen(need[k])] == ' ')))\n"
     "               have |= 1u << k;\n"
     "      }\n"
     "   filestream_close(fp);\n"
     "   return have == all;\n"
     "}\n"
     "\n"
     "static bool wad_contains_playpal(const char *path, const wadinfo_t *header)\n"),
    ("not paired with an IWAD",
     "            pwad_map_kind_t kind = scan_pwad_map_kind(info->path, &header);\n"
     "            char *iwad_match = (kind != PWAD_MAP_NONE)\n",
     "            pwad_map_kind_t kind = scan_pwad_map_kind(info->path, &header);\n"
     "            bool whole = wad_is_whole_game(info->path, &header);   /* (caanoo fix) */\n"
     "            /* (caanoo fix) Chex Quest 2 has no palette: its game is chex.wad */\n"
     "            char *chex_iwad = !strcasecmp(g_basename, \"chex2.wad\")\n"
     "                              ? FindFileInDir(g_wad_dir, \"chex\", \".wad\") : NULL;\n"
     "            char *iwad_match = chex_iwad ? chex_iwad : (kind != PWAD_MAP_NONE && !whole)\n"),
    ("the frontend's chex.deh",
     "            argv[argc++] = strdup(\"-deh\");\n"
     "            argv[argc++] = deh;  /* already heap from FindFileInDir */\n"
     "         }\n",
     "            argv[argc++] = strdup(\"-deh\");\n"
     "            argv[argc++] = deh;  /* already heap from FindFileInDir */\n"
     "         }\n"
     "         else if (!strcasecmp(g_basename, \"chex.wad\") || !strcasecmp(g_basename, \"chex2.wad\")\n"
     "                  || !strcasecmp(g_basename, \"chex3.wad\"))\n"
     "         {   /* (caanoo fix) Chex Quest's chex.deh: beside the WAD, else the frontend's */\n"
     "            deh = FindFileInDir(g_wad_dir, \"chex\", \".deh\");\n"
     "            if (!deh && caanoo_chex_deh && caanoo_chex_deh[0])\n"
     "               deh = strdup(caanoo_chex_deh);\n"
     "            if (deh)\n"
     "            {\n"
     "               argv[argc++] = strdup(\"-deh\");\n"
     "               argv[argc++] = deh;\n"
     "               caanoo_base_deh = !strcasecmp(g_basename, \"chex3.wad\");\n"
     "            }\n"
     "         }\n"),
    ("nor by the other probe",
     "            if (!iwad_match && kind != PWAD_MAP_HERETIC)\n",
     "            if (!iwad_match && !whole && kind != PWAD_MAP_HERETIC)\n"),
]

CHEX_MAIN_FIXES = [
    ("chex_quest",
     "static bool IdentifyVersion (void)\n{\n",
     "int chex_quest;   /* (caanoo fix) the IWAD is chex.wad: Chex Quest's rules */\n"
     "\n"
     "static bool IdentifyVersion (void)\n{\n"),
    ("set from the IWAD's name",
     "      case shareware:\n"
     "        gamemission = doom;\n"
     "        break;\n",
     "      case shareware:\n"
     "        gamemission = doom;\n"
     "        i = strlen(iwad);   /* (caanoo fix) */\n"
     "        chex_quest = i >= 8 && !strncasecmp(iwad + i - 8, \"chex.wad\", 8);\n"
     "        if (chex_quest)\n"
     "          lprintf(LO_INFO, \"IdentifyVersion: Chex Quest (one episode, ends after E1M5)\\n\");\n"
     "        break;\n"),
]

CHEX3_MAIN_FIXES = [
    ("the WAD's own strings over the base patch",
     "      // during the beta we have debug output to dehout.txt\n"
     "      ProcessDehFile(file,D_dehout(),0);\n"
     "    }\n"
     "  }\n",
     "      // during the beta we have debug output to dehout.txt\n"
     "      ProcessDehFile(file,D_dehout(),0);\n"
     "    }\n"
     "  }\n"
     "  {   /* (caanoo fix) chex3.wad: chex.deh was its base; its own strings win */\n"
     "    extern int caanoo_base_deh;\n"
     "    if (caanoo_base_deh)\n"
     "      U_ZLanguageApplyStrings();\n"
     "  }\n"),
]

VIEW_FIXES = [
    ("the view size it is asked for",
     "  viewwidth = scaledviewwidth;\n",
     "  {   /* (caanoo fix) a smaller view (the frontend's View size, 0 to 2 steps):\n"
     "       Doom's old screen sizes 9 and 8 (90%, 80%), centered in a black\n"
     "       border, R_RenderPlayerView draws it; less to draw */\n"
     "    extern int caanoo_view_shrink, caanoo_view_x, caanoo_view_y, caanoo_view_h;\n"
     "    int k = 10 - (caanoo_view_shrink > 0 && caanoo_view_shrink < 5 ? caanoo_view_shrink : 0);\n"
     "    caanoo_view_h = viewheight;\n"
     "    scaledviewwidth = (SCREENWIDTH * k / 10) & ~3;\n"
     "    viewheight = (viewheight * k / 10) & ~1;\n"
     "    caanoo_view_x = (SCREENWIDTH - scaledviewwidth) / 2;\n"
     "    caanoo_view_y = (caanoo_view_h - viewheight) / 2;\n"
     "  }\n"
     "  viewwidth = scaledviewwidth;\n"),
    ("the smaller view drawn in its place",
     "void R_RenderPlayerView (player_t* player)\n"
     "{\n",
     "/* (caanoo fix) the smaller view: the border black, the view drawn through\n"
     "   a moved origin (everything the renderer draws is relative to it) */\n"
     "int caanoo_view_shrink, caanoo_view_x, caanoo_view_y, caanoo_view_h;\n"
     "static void R_RenderPlayerView_whole (player_t* player);\n"
     "void R_RenderPlayerView (player_t* player)\n"
     "{\n"
     "  unsigned short *tl = drawvars.short_topleft;\n"
     "  unsigned int *tli = drawvars.int_topleft;\n"
     "  int x = caanoo_view_x, y = caanoo_view_y, w = viewwidth, h = viewheight;\n"
     "  if (setsizeneeded)\n"
     "  {\n"
     "    R_RenderPlayerView_whole (player);\n"
     "    return;\n"
     "  }\n"
     "  if (x || y)\n"
     "  {\n"
     "    int off = y * SURFACE_SHORT_PITCH + x;\n"
     "    V_FillRect(0, 0, SCREENWIDTH, y, 0);\n"
     "    V_FillRect(0, y + h, SCREENWIDTH, caanoo_view_h - y - h, 0);\n"
     "    V_FillRect(0, y, x, h, 0);\n"
     "    V_FillRect(x + w, y, SCREENWIDTH - x - w, h, 0);\n"
     "    drawvars.short_topleft = tl + off;\n"
     "    drawvars.int_topleft = tli + off;\n"
     "  }\n"
     "  R_RenderPlayerView_whole (player);\n"
     "  drawvars.short_topleft = tl;\n"
     "  drawvars.int_topleft = tli;\n"
     "}\n"
     "\n"
     "static void R_RenderPlayerView_whole (player_t* player)\n"
     "{\n"),
]

# "no status bar" was read from the view's height: the height before the
# smaller view now (caanoo_view_h)
FULL_ST_FIXES = [
    ("the status bar from the whole view",
     "        ST_Drawer(\n"
     "            ((viewheight != SCREENHEIGHT)\n",
     "        ST_Drawer(\n"
     "            ((caanoo_view_h != SCREENHEIGHT)  /* (caanoo fix) not the smaller view's */\n"),
    ("its declaration",
     "void D_Display (void)\n",
     "extern int caanoo_view_h;   /* (caanoo fix) r_main.c */\n"
     "void D_Display (void)\n"),
]
FULL_HU_FIXES = [
    ("the full-screen HUD from the whole view",
     "    viewheight==SCREENHEIGHT &&      // fullscreen mode is active\n",
     "    caanoo_view_h==SCREENHEIGHT &&   // fullscreen mode is active (caanoo fix: not the smaller view's)\n"),
    ("its declaration",
     "#include \"r_main.h\"\n",
     "#include \"r_main.h\"\n"
     "extern int caanoo_view_h;   /* (caanoo fix) r_main.c */\n"),
]
FULL_PSP_FIXES = [
    ("Heretic's weapon height from the whole view",
     "   if (raven && viewheight == SCREENHEIGHT)\n",
     "   if (raven && caanoo_view_h == SCREENHEIGHT)   /* (caanoo fix) not the smaller view's */\n"),
    ("its declaration",
     "#include \"r_main.h\"\n",
     "#include \"r_main.h\"\n"
     "extern int caanoo_view_h;   /* (caanoo fix) r_main.c */\n"),
]

HU_FIXES = [
    ("no map name twice",
     "    s = gamemapinfo->mapname;\n"
     "    while (*s)\n"
     "      HUlib_addCharToTextLine(&w_title, *(s++));\n"
     "\n"
     "    HUlib_addCharToTextLine(&w_title, ':');\n"
     "    HUlib_addCharToTextLine(&w_title, ' ');\n",
     "    s = gamemapinfo->mapname;\n"
     "    /* (caanoo fix) a level name that starts with the map's own (chex3.wad's\n"
     "     * \"E1M1: Landing Zone\") is shown as it is */\n"
     "    if (!(gamemapinfo->levelname\n"
     "          && !strncasecmp(gamemapinfo->levelname, s, strlen(s))\n"
     "          && gamemapinfo->levelname[strlen(s)] == ':'))\n"
     "    {\n"
     "    while (*s)\n"
     "      HUlib_addCharToTextLine(&w_title, *(s++));\n"
     "\n"
     "    HUlib_addCharToTextLine(&w_title, ':');\n"
     "    HUlib_addCharToTextLine(&w_title, ' ');\n"
     "    }\n"),
]

CHEX_MENU_FIXES = [
    ("no episode menu",
     "    if (gamemode != commercial)\n"
     "      NewDef.prevMenu = &EpiDef;\n"
     "  }\n",
     "    if (gamemode != commercial)\n"
     "      NewDef.prevMenu = &EpiDef;\n"
     "  }\n"
     "  {   /* (caanoo fix) Chex Quest has one episode: New Game goes to the skill */\n"
     "    extern int chex_quest;\n"
     "    if (chex_quest)\n"
     "      EpiDef.numitems = 0, NewDef.prevMenu = &MainDef;\n"
     "  }\n"),
]

CHEX_INTER_FIXES = [
    ("no ammo from monsters",
     "  if (!raven && target->info->droppeditem != MT_NULL)\n",
     "  {   /* (caanoo fix) Chex Quest's monsters drop nothing (chex.exe), nor\n"
     "       Chex Quest 3's (ZDoom's Chex monsters, which it builds on) */\n"
     "    extern int chex_quest, caanoo_base_deh;\n"
     "    if (chex_quest || caanoo_base_deh)\n"
     "      return;\n"
     "  }\n"
     "  if (!raven && target->info->droppeditem != MT_NULL)\n"),
]

CHEX_GAME_FIXES = [
    ("it ends after E1M5",
     "  if (gamemode != commercial) // kilough 2/7/98\n"
     "    switch(gamemap)\n",
     "  {   /* (caanoo fix) Chex Quest ends after E1M5, as chex.exe (Chocolate Doom) */\n"
     "    extern int chex_quest;\n"
     "    if (chex_quest && gamemap == 5)\n"
     "    {\n"
     "      gameaction = ga_victory;\n"
     "      return;\n"
     "    }\n"
     "  }\n"
     "  if (gamemode != commercial) // kilough 2/7/98\n"
     "    switch(gamemap)\n"),
]

SOUND_FIXES = [
    ("a soft limiter",
     "static void mix_chunk_s16(int16_t *out, int chunk,\n",
     "/* (caanoo fix) the mix's sum: as is up to SOFT_KNEE, then bent smoothly\n"
     " * towards full scale (never reached), in place of a hard clamp */\n"
     "#define SOFT_KNEE 20000\n"
     "static inline int16_t soft_limit(int a)\n"
     "{\n"
     "   const unsigned r = 32767 - SOFT_KNEE;   /* r * x fits 32 bits: x <= 300000 */\n"
     "   unsigned x;\n"
     "   if (a >= -SOFT_KNEE && a <= SOFT_KNEE)\n"
     "      return (int16_t)a;\n"
     "   x = (unsigned)(a > 0 ? a : -a) - SOFT_KNEE;\n"
     "   if (x > 300000)\n"
     "      x = 300000;\n"
     "   x = SOFT_KNEE + r * x / (r + x);\n"
     "   return (int16_t)(a > 0 ? (int)x : -(int)x);\n"
     "}\n"
     "\n"
     "static void mix_chunk_s16(int16_t *out, int chunk,\n"),
    ("used for the effects' sum",
     "#define MIX_STORE0(a)      (out[0] = (int16_t)((a) >  0x7fff ?  0x7fff : \\\n"
     "                                               ((a) < -0x8000 ? -0x8000 : (a))))\n"
     "#define MIX_STORE1(a)      (out[1] = (int16_t)((a) >  0x7fff ?  0x7fff : \\\n"
     "                                               ((a) < -0x8000 ? -0x8000 : (a))))\n",
     "#define MIX_STORE0(a)      (out[0] = soft_limit(a))   /* (caanoo fix) */\n"
     "#define MIX_STORE1(a)      (out[1] = soft_limit(a))\n"),
]

def fix(path, fixes, done):
    s = open(path).read()
    if "(caanoo fix)" in s:
        return                                 # already changed
    for what, old, new in fixes:
        if s.count(old) != 1:
            sys.exit("fix_prboom: %s: %s isn't the code this fix expects (found %d times)"
                     % (what, path, s.count(old)))
        s = s.replace(old, new)
    open(path, "w").write(s)
    print("fix_prboom: " + done)

src = sys.argv[1]
fix(src + "/src/opl.c", FIXES, "the Adlib resampler in integers")
fix(src + "/src/libretro_midiout.c", MIDI_FIXES, "MIDI output with each event's time")
fix(src + "/src/g_game.c", TURN_FIXES + CHEX_GAME_FIXES, "Doom's own turn speed; Chex Quest's end")
fix(src + "/libretro/libretro.c", WHOLE_FIXES, "a PWAD that is a whole game played alone")
# (one call a file: fix() leaves a file it has changed already)
fix(src + "/src/d_main.c", CHEX_MAIN_FIXES + CHEX3_MAIN_FIXES + FULL_ST_FIXES,
    "Chex Quest known by its IWAD; Chex Quest 3's strings on top; the status bar from the whole view")
fix(src + "/src/hu_stuff.c", HU_FIXES + FULL_HU_FIXES,
    "no map name twice on the automap; the full-screen HUD from the whole view")
fix(src + "/src/r_main.c", VIEW_FIXES, "a smaller view")
fix(src + "/src/r_things.c", FULL_PSP_FIXES, "Heretic's weapon from the whole view")
fix(src + "/src/m_menu.c", CHEX_MENU_FIXES, "Chex Quest's menu")
fix(src + "/src/p_inter.c", CHEX_INTER_FIXES, "Chex Quest's monsters drop nothing")
fix(src + "/libretro/libretro_sound.c", SOUND_FIXES, "a soft limiter in place of clipping")
