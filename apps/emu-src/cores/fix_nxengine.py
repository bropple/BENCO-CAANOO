#!/usr/bin/env python3
"""Changes to a copy of libretro NXEngine's sources (Cave Story) for the Caanoo.
build_nxengine.sh runs it on build/nxengine/src after each rsync; the clone in
cores/nxengine stays as cloned.

  python3 -I fix_nxengine.py path/to/nxengine/src

Data mods (2026-12-13, for Cave Story 4E: the user's "fourth ending" mod).
A data mod changes the game's files (scripts, maps, pictures) and the stage
table in Doukutsu.exe, never its code. NXEngine runs those, with two limits
lifted here:

- Files outside its list. cachefiles.c reads a fixed list of the original
  game's files into memory at the start, and copen() finds only those: a mod's
  new map (4E's e_Mimi) or credit picture (credit19-21) was never found. Here
  a name not in the list is read from the game's folder the first time it is
  opened, and kept like the others.
- NPC sheets outside its list. extract_stages() refuses a stage whose NPC
  sheet it doesn't know, and with that the whole game. 4E's stage 75 uses
  "Swede" (its NpcSwede.pbm). NXEngine draws each object from its own sprite
  table, not by the stage's sheets (it uses them only to pick a few colors),
  so an unknown sheet now counts as "0", none.
"""
import sys

CACHE_FIXES = [
    ("the log for the files read from the folder",
     "#include \"sprites_sif.h\"\n",
     "#include \"sprites_sif.h\"\n#include \"../nx_logger.h\"   /* (caanoo fix) log_cb */\n"),
    ("copen: a file not in the list read from the game's folder",
     "   entry = RHMAP_GET_STR(filemap, fname);\n"
     "   if (!entry)\n"
     "   {\n"
     "      free(f);\n"
     "      return NULL;\n"
     "   }\n",
     "   entry = RHMAP_GET_STR(filemap, fname);\n"
     "   if (!entry && strlen(fname) < sizeof(entry->filename))\n"
     "   {  /* (caanoo fix) a mod's own file, not in the list: read it from the\n"
     "         game's folder now, and keep it as the listed ones are */\n"
     "      char path[1024];\n"
     "      RFILE *df;\n"
     "      retro_create_path_string(path, sizeof(path), g_dir, fname);\n"
     "      df = rfopen(path, \"rb\");\n"
     "      if (df)\n"
     "      {\n"
     "         entry = (struct hash_struct *) calloc(sizeof(struct hash_struct), 1);\n"
     "         if (entry)\n"
     "         {\n"
     "            rfseek(df, 0, SEEK_END);\n"
     "            entry->fd.size = rftell(df);\n"
     "            rfseek(df, 0, SEEK_SET);\n"
     "            entry->fd.data = (uint8_t *) malloc(entry->fd.size ? entry->fd.size : 1);\n"
     "            if (entry->fd.data && rfread(entry->fd.data, entry->fd.size, 1, df) == 1)\n"
     "            {\n"
     "               strcpy(entry->filename, fname);\n"
     "               RHMAP_SET_STR(filemap, entry->filename, entry);\n"
     "               if (log_cb) log_cb(RETRO_LOG_INFO, \"read %s from the game's folder (not one of the original's files)\\n\", fname);\n"
     "            }\n"
     "            else\n"
     "            {\n"
     "               free(entry->fd.data);\n"
     "               free(entry);\n"
     "               entry = NULL;\n"
     "            }\n"
     "         }\n"
     "         rfclose(df);\n"
     "      }\n"
     "   }\n"
     "   if (!entry)\n"
     "   {\n"
     "      free(f);\n"
     "      return NULL;\n"
     "   }\n"),
]

LOG_FIXES = [
    ("warnings and errors kept in a release build",
     "static INLINE void NX_WARN(const char *fmt, ...) { }\n"
     "static INLINE void NX_ERR(const char *fmt, ...) { }\n",
     "/* (caanoo fix) warnings and errors still go to the log: a data mod's\n"
     "   problems (a missing file, a stage it can't load) show in log_cave.txt */\n"
     "#define  NX_WARN(...) do { if (log_cb) log_cb(RETRO_LOG_WARN, __VA_ARGS__); } while (0)\n"
     "#define  NX_ERR(...) do { if (log_cb) log_cb(RETRO_LOG_ERROR, __VA_ARGS__); } while (0)\n"),
]

RETRO_FIXES = [
    ("a C variable defined without the extern warning",
     'extern "C" bool libretro_supports_bitmasks = false;\n',
     '/* (caanoo fix) the same variable, without g++\'s "initialized and declared extern" */\n'
     'extern "C" { bool libretro_supports_bitmasks = false; }\n'),
]

ORG_FIXES = [
    # The Caanoo has no FPU: the song synth's doubles were emulated, and it made
    # 3 beats at once (100-450 ms on the device, 2026-12-14: the game stalled
    # every few beats). Integer phase (16.16) and volume (x65536) in the loops;
    # its own MIN_AUDIO_PROCESSING_PER_FRAME (build_nxengine.sh) makes one beat
    # at a time, as on the PSP and PS2.
    ("integer note loop", '   // generate however many output samples we were asked for\n   for(i=0;i<num_samples;i++)\n   {\n      // interpolate a sample that\'s at the fractional "phaseacc" sample position in the wavetable form\n      pos1 = (int)chan->phaseacc;\n      pos2 = pos1 + 1;\t\t// since pos1&2 are chars, this wraps at 255\n      iratio = chan->phaseacc - (int)chan->phaseacc;\n\n      audioval = Interpolate(wavetable[wave][pos1], wavetable[wave][pos2], iratio);\n      audioval *= master_volume_ratio;\n\n      chan->outbuffer[chan->outpos++] = (int)(audioval * volume_left_ratio);\n      chan->outbuffer[chan->outpos++] = (int)(audioval * volume_right_ratio);\n      chan->samples_so_far++;\n\n      chan->phaseacc += chan->sample_inc;\n      if ((int)chan->phaseacc >= 256) chan->phaseacc -= 256;\n   }\n', '   /* (caanoo fix) integer: the same interpolation and volume, no doubles */\n   int gl = (int)(master_volume_ratio * volume_left_ratio * 65536.0);\n   int gr = (int)(master_volume_ratio * volume_right_ratio * 65536.0);\n   uint32_t ph = (uint32_t)chan->fx_phase, inc = chan->fx_inc;\n   const signed short *wt = wavetable[wave];\n   signed short *out = &chan->outbuffer[chan->outpos];\n   (void)audioval; (void)iratio; (void)pos1; (void)pos2;\n   for(i=0;i<num_samples;i++)\n   {\n      int s1 = wt[(ph >> 16) & 255], s2 = wt[((ph >> 16) + 1) & 255];\n      int v = s1 + (((s2 - s1) * (int)((ph >> 4) & 4095)) >> 12);\n      *out++ = (signed short)(((int64_t)v * gl) >> 16);\n      *out++ = (signed short)(((int64_t)v * gr) >> 16);\n      ph = (ph + inc) & 0x00FFFFFF;      /* wraps at 256, as the original */\n   }\n   chan->outpos += num_samples * 2;\n   chan->samples_so_far += num_samples;\n   chan->fx_phase = ph;\n'),
    ("integer drum loop", '   // generate the drum sound\n   for(i=0;i<num_samples;i++)\n   {\n      pos1 = (int)chan->phaseacc;\n      pos2 = pos1 + 1;\n      if (pos2 >= drumtable[wave].nsamples) pos2 = pos1;\n\n      iratio = chan->phaseacc - (int)chan->phaseacc;\n\n      audioval = Interpolate(drumtable[wave].samples[pos1], drumtable[wave].samples[pos2], iratio);\n      audioval *= volume_ratio;\n\n      chan->outbuffer[chan->outpos++] = (signed short)(audioval * volume_left_ratio);\n      chan->outbuffer[chan->outpos++] = (signed short)(audioval * volume_right_ratio);\n      chan->samples_so_far++;\n\n      chan->phaseacc += chan->sample_inc;\n      if ((int)chan->phaseacc > drumtable[wave].nsamples)\n         break;\n   }\n', '   /* (caanoo fix) integer: the same interpolation and volume, no doubles */\n   const signed short *smp = drumtable[wave].samples;\n   int n = drumtable[wave].nsamples, gl = chan->fx_gl, gr = chan->fx_gr;\n   uint64_t ph = chan->fx_phase;\n   (void)volume_ratio; (void)volume_left_ratio; (void)volume_right_ratio;\n   (void)audioval; (void)iratio;\n   for(i=0;i<num_samples;i++)\n   {\n      pos1 = (int)(ph >> 16);\n      pos2 = pos1 + 1;\n      if (pos2 >= n) pos2 = pos1;\n      int s1 = smp[pos1], s2 = smp[pos2];\n      int v = s1 + (((s2 - s1) * (int)((ph >> 4) & 4095)) >> 12);\n      chan->outbuffer[chan->outpos++] = (signed short)(((int64_t)v * gl) >> 16);\n      chan->outbuffer[chan->outpos++] = (signed short)(((int64_t)v * gr) >> 16);\n      chan->samples_so_far++;\n      ph += chan->fx_inc;\n      if ((int)(ph >> 16) > n)\n         break;\n   }\n   chan->fx_phase = ph;\n'),
    ("note phase start",
     "   chan->sample_inc           = (new_sample_rate / (float_type)samplK);\n\n"
     "   chan->wave                 = wave;\n"
     "   chan->phaseacc             = 0;\n",
     "   chan->sample_inc           = (new_sample_rate / (float_type)samplK);\n\n"
     "   chan->wave                 = wave;\n"
     "   chan->phaseacc             = 0;\n"
     "   /* (caanoo fix) the same in 16.16 fixed point */\n"
     "   chan->fx_inc               = (uint32_t)(chan->sample_inc * 65536.0 + 0.5);\n"
     "   chan->fx_phase             = 0;\n"),
    ("drum phase and volume start",
     "   chan->wave     = wave;\n   chan->phaseacc = 0;\n",
     "   chan->wave     = wave;\n   chan->phaseacc = 0;\n"
     "   chan->fx_inc   = (uint32_t)(chan->sample_inc * 65536.0 + 0.5);\n"
     "   chan->fx_phase = 0;\n"
     "   chan->fx_gl    = (int)(chan->master_volume_ratio * chan->volume_left_ratio * 65536.0);\n"
     "   chan->fx_gr    = (int)(chan->master_volume_ratio * chan->volume_right_ratio * 65536.0);\n"),
]

ORGH_FIXES = [
    ("fixed-point fields",
     "   float_type sample_inc;		// speed at which to iterate over the wavetable waveform\n",
     "   float_type sample_inc;		// speed at which to iterate over the wavetable waveform\n"
     "   /* (caanoo fix) phaseacc, sample_inc and the drum's volume as integers:\n"
     "      the Caanoo has no FPU */\n"
     "   uint64_t fx_phase;		// 16.16 (drums can pass 65536 samples)\n"
     "   uint32_t fx_inc;\n"
     "   int fx_gl, fx_gr;		// drums: volume x left, x right, x65536\n"),
]

SETTINGS_FIXES = [
    ("settings.dat beside the save",
     "#include \"libretro_shared.h\"\n",
     "#include \"libretro_shared.h\"\n"
     "/* (caanoo fix) settings.dat goes beside profile.dat in the save folder\n"
     "   (saves/cave/<folder>/), not into the game's own folder */\n"
     "#define g_dir retro_get_save_dir()\n"),
]

STAGE_FIXES = [
    ("an NPC sheet it doesn't know: none",
     "\t\tstages[i].NPCset1 = find_index(exemapdata[i].NPCset1, npcsetnames);\n"
     "\t\tif (stages[i].NPCset1 == 0xff) { error = \"NPCset1\"; break; }\n"
     "\n"
     "\t\tstages[i].NPCset2 = find_index(exemapdata[i].NPCset2, npcsetnames);\n"
     "\t\tif (stages[i].NPCset2 == 0xff) { error = \"NPCset2\"; break; }\n",
     "\t\t/* (caanoo fix) a mod's own NPC sheet (4E's Swede): none, \"0\" (1).\n"
     "\t\t   NXEngine draws objects from its own sprite table */\n"
     "\t\tstages[i].NPCset1 = find_index(exemapdata[i].NPCset1, npcsetnames);\n"
     "\t\tif (stages[i].NPCset1 == 0xff) stages[i].NPCset1 = 1;\n"
     "\n"
     "\t\tstages[i].NPCset2 = find_index(exemapdata[i].NPCset2, npcsetnames);\n"
     "\t\tif (stages[i].NPCset2 == 0xff) stages[i].NPCset2 = 1;\n"),
]


def fix(path, fixes, done):
    s = open(path).read()
    if "(caanoo fix)" in s:
        return                                 # already changed
    for what, old, new in fixes:
        if s.count(old) != 1:
            sys.exit("fix_nxengine: %s: %s isn't the code this fix expects (found %d times)"
                     % (what, path, s.count(old)))
        s = s.replace(old, new)
    open(path, "w").write(s)
    print("fix_nxengine: " + done)


src = sys.argv[1] + "/nxengine"
fix(src + "/extract-auto/cachefiles.c", CACHE_FIXES, "a mod's own files read from its folder")
fix(src + "/extract-auto/extractstages.c", STAGE_FIXES, "a mod's own NPC sheets")
fix(src + "/nx_logger.h", LOG_FIXES, "warnings and errors logged")
fix(src + "/libretro/libretro.cpp", RETRO_FIXES, "one warning less")
fix(src + "/sound/org.cpp", ORG_FIXES, "the song synth in integers")
fix(src + "/sound/org.h", ORGH_FIXES, "the song synth's integer fields")
fix(src + "/settings.cpp", SETTINGS_FIXES, "settings.dat in the save folder")
