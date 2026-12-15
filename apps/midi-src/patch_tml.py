#!/usr/bin/env python3
"""Make TinyMidiLoader's tml.h keep a few System Exclusive messages: a patched
copy (build/ comes before third_party/ in the include path).

  python3 -I patch_tml.py third_party/TinySoundFont/tml.h build/tml.h

tml.h skips every SysEx message. These become messages of their own, which
src/synth.c acts on:
- TML_CAANOO_RHYTHM: Roland GS "use for rhythm part", F0 41 dd 42 12 40 1x 15 vv
  cs F7: GS part x (0 is MIDI channel 10, 1-9 channels 1-9, A-F channels
  11-16) becomes a drum channel (vv 1 or 2) or a normal one (vv 0). The
  message's channel is the MIDI channel, its key the value.
- TML_CAANOO_RESET: GS reset (F0 41 dd 42 12 40 00 7F 00 cs F7) and GM / GM2
  System On (F0 7E dd 09 01 F7, 09 03): only channel 10 drums again.
Every other SysEx message is still skipped. Every patch must match exactly
once, or this stops.
"""
import sys

src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()

PATCHES = [
    ("""	if ((status == TML_SYSEX) || (status == TML_EOX)) //sysex
	{
		//sysex messages are not handled
		p->buf += tml_readvariablelength(p);
		if (p->buf > p->buf_end) { TML_WARN("Unexpected end of file"); p->buf = p->buf_end; return -1; }
		evt->type = 0;
	}""",
     """	if ((status == TML_SYSEX) || (status == TML_EOX)) //sysex
	{
		/* caanoo: GS rhythm part and the resets are kept (patch_tml.py), the rest skipped */
		int caanoo_len = tml_readvariablelength(p);
		const unsigned char* d = p->buf;
		p->buf += caanoo_len;
		if (p->buf > p->buf_end) { TML_WARN("Unexpected end of file"); p->buf = p->buf_end; return -1; }
		evt->type = 0;
		evt->channel = 0;
		if (status == TML_SYSEX && caanoo_len >= 8 && d[0] == 0x41 && d[2] == 0x42 && d[3] == 0x12)
		{
			if (d[4] == 0x40 && (d[5] & 0xF0) == 0x10 && d[6] == 0x15)
			{
				int part = d[5] & 0x0F;
				evt->type = TML_CAANOO_RHYTHM;
				evt->channel = (unsigned char)(part == 0 ? 9 : part < 10 ? part - 1 : part);
				evt->key = (char)d[7];
			}
			else if (d[4] == 0x40 && d[5] == 0x00 && d[6] == 0x7F && d[7] == 0x00)
				evt->type = TML_CAANOO_RESET;
		}
		else if (status == TML_SYSEX && caanoo_len >= 4 && d[0] == 0x7E && d[2] == 0x09 && (d[3] == 0x01 || d[3] == 0x03))
			evt->type = TML_CAANOO_RESET;
	}"""),
    ("""enum TMLMessageType
{""",
     """enum TMLMessageType
{
	TML_CAANOO_RHYTHM = 0x01, TML_CAANOO_RESET = 0x02, /* caanoo: from SysEx (patch_tml.py) */"""),
]
for old, new in PATCHES:
    assert s.count(old) == 1, old[:60]
    s = s.replace(old, new)
open(dst, "w").write(s)
