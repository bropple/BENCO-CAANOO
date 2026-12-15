"""Decode the Button Probe's recordings.

  python3 -I decode.py PATH/TO/probe/out

Prints, per event device, the key presses (type 1) and the range each axis
(type 3) moved through, in time order, so they can be matched to the order the
screen asked for: A B X Y L R HELP-I HELP-II stick(up down left right) HOME.
"""
import glob
import os
import struct
import sys

out = sys.argv[1]
names = {}
try:
    cur = None
    for line in open(os.path.join(out, "input-devices.txt"), errors="replace"):
        if line.startswith("N: Name="):
            cur = line.split("=", 1)[1].strip().strip('"')
        if line.startswith("H: Handlers=") and cur:
            for h in line.split("=", 1)[1].split():
                if h.startswith("event"):
                    names[h] = cur
except OSError:
    pass

for path in sorted(glob.glob(os.path.join(out, "event*.bin")), key=lambda p: int(p.split("event")[-1][:-4])):
    ev = os.path.basename(path)[:-4]
    data = open(path, "rb").read()
    n = len(data) // 16
    print(f"== {ev} ({names.get(ev, '?')}): {n} events")
    if not n:
        continue
    t0 = None
    axes = {}
    for i in range(n):
        sec, usec, typ, code, val = struct.unpack_from("<IIHHi", data, i * 16)
        t = sec + usec / 1e6
        t0 = t if t0 is None else t0
        if typ == 1:
            print(f"  {t - t0:7.2f}s  KEY code {code:3d} {'down' if val == 1 else 'up' if val == 0 else f'repeat({val})'}")
        elif typ == 3:
            lo, hi = axes.get(code, (val, val))
            axes[code] = (min(lo, val), max(hi, val))
            if val in (lo, hi) or code not in axes:
                pass
    for code, (lo, hi) in sorted(axes.items()):
        print(f"  ABS axis {code}: {lo} .. {hi}")
