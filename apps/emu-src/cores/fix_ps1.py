#!/usr/bin/env python3
"""Changes to a copy of PCSX ReARMed's sources for the Caanoo. build_ps1.sh
runs it on build/pcsx_rearmed[-TAG]/src after each rsync; the clone in
cores/pcsx_rearmed stays as cloned.

  python3 -I fix_ps1.py path/to/copy

The GPU renderer (emu-src/ps1gpu: ps1gl.c in the emulator, ps1gpu.bin the
helper that owns GPH's OpenGL ES library; DESIGN_RULES.md, GPU tests 6-12).

1. plugins/gpu_unai/gpulib_if.cpp: the Unai software renderer's renderer_*
   functions are renamed unai_renderer_*. ps1gl.c defines the renderer_*
   functions gpulib calls, and passes each to Unai unless the GPU renderer is
   on.

2. frontend/libretro.c, vout_flip (the picture into the core's output): a
   hook, ps1gl_vout. When it's set and fills the output with GL's picture
   (read from the chip's memory, already RGB565), the conversion from the
   PS1's video memory is skipped. It returns 0 to leave a picture to the video
   memory (24-bit movies; stills put there by the game).

Each change is checked to apply exactly once.
"""
import sys
from pathlib import Path

RENAMED = ["renderer_init", "renderer_finish", "renderer_notify_screen_change", "renderer_do_cmd_list",
           "renderer_sync_ecmds", "renderer_update_caches", "renderer_flush_queues", "renderer_set_interlace",
           "renderer_set_config"]


def change(path, old, new):
    s = path.read_text()
    if s.count(old) != 1:
        sys.exit(f"fix_ps1: {path.name}: expected once, found {s.count(old)}: {old[:60]!r}")
    path.write_text(s.replace(old, new))


def main():
    src = Path(sys.argv[1])
    unai = src / "plugins/gpu_unai/gpulib_if.cpp"
    head = "/* caanoo (fix_ps1.py): renamed; emu-src/ps1gpu/ps1gl.c calls them */\n" + \
        "".join(f"#define {n} unai_{n}\n" for n in RENAMED)
    s = unai.read_text()
    if "unai_renderer_init" in s:
        sys.exit("fix_ps1: gpulib_if.cpp already changed (the copy wasn't fresh)")
    unai.write_text(head + s)

    lr = src / "frontend/libretro.c"
    change(lr, "static void vout_flip(const void *vram_, int vram_ofs, int bgr24,",
           "/* caanoo (fix_ps1.py): the GPU renderer's picture, emu-src/ps1gpu/ps1gl.c */\n"
           "int (*ps1gl_vout)(void *dest, int dstride, int w, int h, int bgr24);\n\n"
           "static void vout_flip(const void *vram_, int vram_ofs, int bgr24,")
    change(lr, """   h = min(h, vout_height);
   dest += x * bytes_pp + y * dstride;
""", """   h = min(h, vout_height);
   dest += x * bytes_pp + y * dstride;

   if (ps1gl_vout && bytes_pp == 2 && ps1gl_vout(dest, dstride, w_blit, h, bgr24))
      goto out;
""")


main()
