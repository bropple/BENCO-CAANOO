"""Screen sync, simulated (2026-12): when each emulated frame reaches the
   Caanoo's screen (about 105.66 Hz refresh, a 10 ms clock tick), and how
   long each picture holds, under different ways of pacing. A model for
   thinking about judder, not a measurement."""
import math, random
VS = 1000/105.66; TICK = 10.0; F = 1000/60
def clock(t):            # the Caanoo's clock: the tick's start plus a little creep
    return math.floor(t/TICK)*TICK + min(t % TICK, 0.3)
def shown(flips):        # each flip appears at the first vsync after it; holds in refreshes
    v = [math.ceil(f/VS) for f in flips]
    holds = [b-a for a,b in zip(v, v[1:])]
    return {k: holds.count(k) for k in sorted(set(holds))}
def clock_paced(busy, n=600):
    t = 0.0; nxt = 0.0; flips = []
    for i in range(n):
        t += busy(i); flips.append(t)          # emulate, flip
        nxt += F
        while clock(t) < nxt: t += 0.01       # spin on the clock
    return shown(flips)
def vsync_paced(busy, n=600, use_clock_fix=True):
    # count vsyncs by the sticky flag: checked after the core runs and while waiting
    t = 0.0; count = 0; last_v = 0; flips = []; due = 0.0; per = F/VS
    for i in range(n):
        t0 = t; t += busy(i)
        nv = math.floor(t/VS)
        if nv > last_v: count += 1; last_v = nv     # one flag: however many happened
        flips.append(t)
        due += per
        while count < math.ceil(due - 1e-9):
            t += 0.01
            nv = math.floor(t/VS)
            if nv > last_v: count += 1; last_v = nv
    return shown(flips)
for name, b in [("light 5 ms", lambda i: 5.0), ("heavy 12 ms", lambda i: 12.0), ("mixed 4-15 ms", lambda i: random.uniform(4,15))]:
    random.seed(1)
    print(name, "| clock + flip:", clock_paced(b), "| vsync count:", vsync_paced(b))
random.seed(1); print("ideal 60 on 105.66:", shown([i*F for i in range(600)]))
