#!/usr/bin/env python3
"""The finale's sounds (state/Finale.cpp), made from scratch like the stage's (tools/stagesounds.py):

  (finale_touchdown.wav, the winning point landing, is made by tools/pointsounds.py now: a big long boom)
  finale_rush.wav       the camera rushing into the winners: a whoosh rising into the white

Run: python3 tools/finalesounds.py   (the same files every time: a fixed random seed)
"""
import math
import random

from stagesounds import RATE, Band, write


def reverb(x, rnd, mix=0.35, length=1.0):
    """a cheap room: a few feedback delays, different for each ear"""
    outs = []
    for delays in ((1553, 1987, 2617, 3301), (1667, 2113, 2789, 3511)):
        y = list(x) + [0.0] * int(RATE * length)
        bufs = [[0.0] * d for d in delays]
        idx = [0] * len(delays)
        fb = 0.78
        for i in range(len(y)):
            dry = y[i] if i < len(x) else 0.0
            wet = 0.0
            for k, d in enumerate(delays):
                b = bufs[k]
                v = b[idx[k]]
                b[idx[k]] = dry + v * fb
                idx[k] = (idx[k] + 1) % d
                wet += v
            y[i] = dry + mix * wet / len(delays)
        outs.append(y)
    return outs


def touchdown(rnd):
    n = int(RATE * 2.4)
    out = []
    ph = 0.0
    lp = 0.0
    lp2 = 0.0
    sand = Band(0.7)
    for i in range(n):
        t = i / RATE
        # the hit: a sharp crack of sand
        crack = (rnd.random() * 2 - 1) * math.exp(-t * 55) * 0.9
        # the boom, slowed down: a sub falling slowly, as if time had stopped
        f = 26 + 70 * math.exp(-t * 3.2)
        ph += 2 * math.pi * f / RATE
        sub = math.sin(ph) * math.exp(-t * 1.3) * min(1, t * 200)
        # the rumble under it
        lp += (rnd.random() * 2 - 1 - lp) * 0.004
        lp2 += (lp - lp2) * 0.02
        rumble = lp2 * 18 * math.exp(-t * 1.1)
        # sand hissing out, fading
        hiss = sand(rnd.random() * 2 - 1, 2400 + 1500 * math.exp(-t * 2)) * 0.25 * math.exp(-t * 2.2) * min(1, t * 30)
        out.append(crack + sub * 1.1 + rumble + hiss)
    l, r = reverb(out, rnd, 0.5, 1.2)
    return l, r


def rush(rnd):
    n = int(RATE * 0.62)
    out = []
    bp = Band(0.35)
    for i in range(n):
        t = i / RATE
        q = t / 0.62
        f = 250 * (40 ** q)                       # sweeping up
        a = (q ** 1.8) * (1 - max(0, (q - 0.93) / 0.07))
        out.append(bp(rnd.random() * 2 - 1, f) * a)
    return reverb(out, rnd, 0.25, 0.5)


def main():
    rnd = random.Random(4711)
    touchdown(rnd)   # the old touchdown, not written (pointsounds.py makes it): drawn so the rush stays the same
    l, r = rush(rnd)
    write("finale_rush.wav", l, r)


if __name__ == "__main__":
    main()
