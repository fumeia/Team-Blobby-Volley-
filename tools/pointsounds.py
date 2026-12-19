#!/usr/bin/env python3
"""The points' and the end's sounds (data/sounds/point_*.wav, finale_game, finale_land, finale_victory,
finale_defeat), in the style of the power sounds (tools/powersounds.py, its layers):

  point_win.wav   a point for your side, from recordings: a punchy body hit, an explosion and a heavy thud under it, a
                  metal impact and a struck-metal shimmer on it, a metal ding
                  ringing out deep and bright
  point_lose.wav  a point for the other side: the same hit, the ding far lower and darkened, a dull ring
  (with no side of one's own, two players on both sides or watching: point_win, softer, at the scoring side)
  finale_touchdown.wav  the winning point landing as time stops: a heavy slam, the energy draining, a long rumble
  finale_game.wav     GAME! slammed in as time stops (state/Finale.cpp): a huge strike, a gong ringing out over a
                      sub falling away
  finale_land.wav     a winner slamming down on the stage: a heavy slam, stone knocked, debris settling
  finale_victory.wav  the headline, won (or watching): two brass-like stabs on E, then the big A major chord held and
                      ringing, a timpani under each, a wash of shimmer
  finale_defeat.wav   the headline, lost: a deep bell tolling twice, a dark A minor chord sinking under it

Run: python3 tools/pointsounds.py   (needs numpy, scipy, ffmpeg and 7z; downloads its recordings once; fixed seed)
"""
import os
import subprocess
import sys
import zipfile

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import powersounds as P   # noqa: E402
import ambiencesounds as A   # noqa: E402  (its downloads)

P.rng = np.random.default_rng(2024)


def chord(n, start, freqs, length, cut0, cut1, swell=0.03, sag=0.0, gain=1.0):
    """detuned saws (two a note) through a low pass gliding cut0 .. cut1 over the chord's length, swelling in over
    `swell` seconds and dying off; sag: semitones it sinks by its end"""
    m = P.n_of(length)
    u = np.linspace(0, 1, m)
    bend = 2 ** (-sag * u ** 1.5 / 12)
    y = np.zeros(m)
    for f in freqs:
        for det in (0.997, 1.003):
            ph = np.cumsum(f * det * bend) / P.RATE
            y += 2 * (ph % 1) - 1
    y /= 2 * len(freqs)
    cut = cut0 * (cut1 / cut0) ** u
    y = P.resonant(y, cut, q=1.1) * 2.5
    env = np.clip(u * length / swell, 0, 1) ** 2 * (1 - u) ** 1.6
    return P.at(n, start, y * env * gain)


# the recordings the point sounds are cut from (CC0, OpenGameArt; credited in AUTHORS), downloaded into
# build/ambience-src (ambiencesounds.fetch), not in the repository
IMPACT_7Z = A.OGA + "qubodupImpact.7z"              # qubodup, "Impact"
METAL_7Z = A.OGA + "psii-metal-play-set-1.7z"      # "Metal Clang Explosions Zing" (PSIndustrializer)
DINGS_ZIP = A.OGA + "ding_-_starninjas.zip"        # "4 Metal Dings/Rings"
THUD = 0.2    # the thud under the recordings (2 to 3 dB under them, nearly all below 200 Hz: felt, not masking)


def unpack(url, name, member):
    """a file out of a downloaded archive (7z: needs 7z), as mono at RATE, from its onset, rumble under 25 Hz off"""
    path = A.fetch(url, name)
    out = os.path.join(A.SRC, name + ".d")
    if not os.path.exists(os.path.join(out, member)):
        os.makedirs(out, exist_ok=True)
        if name.endswith(".zip"):
            zipfile.ZipFile(path).extractall(out)
        else:
            subprocess.run(["7z", "x", "-y", "-bso0", "-o" + out, path], check=True)
    l, r = A.decode(os.path.join(out, member))
    x = signal.sosfilt(signal.butter(2, 25, "highpass", fs=P.RATE, output="sos"), (l + r) / 2)
    on = int(np.argmax(np.abs(x) > 0.05 * np.abs(x).max()))
    x = x[max(0, on - 30):]
    return x / np.abs(x).max()


def pitch(x, semis):
    """played slower or faster: a ring lower and longer, or higher and shorter"""
    return signal.resample(x, int(len(x) / 2 ** (semis / 12)))


def thud(n):
    """the heavy synthesized thud under a point: a low thump, a dark crunch, a knock (its own seed: the other sounds
    keep theirs)"""
    keep = P.rng
    P.rng = np.random.default_rng(7)
    x = P.thump(n, 0, 38, 150, 16, 7) * 2.4 + P.body(n, 1200, 14, 0.0, 1.3) + P.knock(n, 0.0, [70, 103, 151, 222], 9, 0.9)
    P.rng = keep
    return P.drive(x, 1.3)


def point(ring_semis, ring_cut, ring_gain, thud_gain=THUD, metal=0.0):
    """a point: a punchy body hit with an explosion and the heavy thud under it, then the ding ringing out (pitched down: a deeper,
    longer ring; down further and darkened: a dull one); 3 s, fading gently from 1.6 s (the ring is not cut off)"""
    meat = unpack(IMPACT_7Z, "qubodupImpact.7z", "qubodupImpact/qubodupImpactMeat02.flac")
    expl = unpack(METAL_7Z, "psii-metal-play-set-1.7z", "psii-metal-play-set-1/explosion1.wav")
    f = P.n_of(0.6)
    expl[-f:] *= np.cos(np.linspace(0, np.pi / 2, f)) ** 2   # the recording ends while still loud: faded, not cut
    ring = pitch(unpack(DINGS_ZIP, "ding_-_starninjas.zip", "ding.2.ogg"), ring_semis)
    if ring_cut:
        ring = signal.sosfilt(signal.butter(2, ring_cut, "lowpass", fs=P.RATE, output="sos"), ring)
    n = P.n_of(3.0)
    y = np.zeros(n)
    parts = [(meat, 1.0, 0.0), (expl, 0.6, 0.0), (ring, ring_gain, 0.01)]
    if metal:
        # metallic: a recorded metal impact on the hit, a struck-metal shimmer over it (high inharmonic partials
        # ringing out, a cymbal's bell), the highs lifted (a shelf from 3 kHz)
        keep = P.rng
        P.rng = np.random.default_rng(11)
        shimmer = P.modes(n, [2637, 3520, 4451, 5612, 7040, 8869], 2.2, 0.004)
        P.rng = keep
        parts += [(unpack(IMPACT_7Z, "qubodupImpact.7z", "qubodupImpact/qubodupImpactMetal.flac"), metal * 0.8, 0.0),
                  (shimmer, metal * 0.35, 0.0)]
    for x, g, at in parts:
        i = P.n_of(at)
        m = min(len(x), n - i)
        y[i:i + m] += x[:m] * g
    y += thud(n) * thud_gain
    if metal:
        y += signal.sosfilt(signal.butter(2, 3000, "highpass", fs=P.RATE, output="sos"), y) * metal
    f0 = P.n_of(1.6)
    y[f0:] *= np.cos(np.linspace(0, np.pi / 2, n - f0)) ** 2
    return P.hall(y, 1.2, 3.5, 0.18, bright=5000)


def win():
    # a point for you: the ring a fourth lower than recorded, bright, metallic (the thud raised to stay as felt as
    # the lost point's under the brighter top)
    return point(-5, None, 0.45, thud_gain=THUD * 1.35, metal=0.5)


def lose():
    # a point against you: the same hit, the ring an octave and a fourth lower, darkened
    return point(-17, 1200, 0.65)


def tail(x, sec=0.8):
    """the end faded (nothing cut off ringing)"""
    m = P.n_of(sec)
    x[-m:] *= np.cos(np.linspace(0, np.pi / 2, m)) ** 2
    return x


def gong(n, start, freqs, decay, gain=1.0):
    """struck metal: inharmonic modes ringing long, the higher dying faster"""
    return P.modes(n, freqs, decay, start, gain)


def game():
    n = P.n_of(4.4)
    x = np.zeros(n)
    x += P.crack(n, 0, 0.004, 2000, 2.2) + P.thump(n, 0, 34, 210, 14, 5) * 2.2
    x += P.blast(n, 0, 10, 1.0, cut=4000)
    x += P.body(n, 2200, 16, 0, 1.2)
    x += gong(n, 0.005, [98.0, 151.3, 207.9, 266.1, 347.7, 461.0, 588.2], 1.1, 2.4)
    x += gong(n, 0.005, [415.3, 622.0, 873.5, 1190.2, 1544.0], 1.6, 0.9)   # the metal's ring
    x += P.rumble(n, 0.05, 1.8, 160, 1.6)
    return P.hall(tail(P.drive(x, 1.4)), 2.2, 2.2, 0.28, bright=4500)


def land():
    n = P.n_of(1.1)
    x = np.zeros(n)
    x += P.thump(n, 0, 44, 190, 24, 9) * 1.8 + P.crack(n, 0, 0.003, 2200, 1.4)
    x += P.knock(n, 0, [82, 121, 167, 241, 333], 14, 1.0)
    x += P.body(n, 1800, 20, 0, 1.2)
    x += P.settle(n, 0.05, 0.6, 70, 1500, 8000, 0.6)
    return P.hall(P.drive(x, 1.4), 1.0, 4, 0.15)


def victory():
    n = P.n_of(4.4)
    x = np.zeros(n)
    E = [82.4, 123.5, 164.8, 207.7, 329.6]           # E major: the dominant, pushing
    A = [110.0, 164.8, 220.0, 277.2, 329.6, 440.0]   # A major: home, triumphant
    for k, t0 in enumerate((0.0, 0.22)):
        x += chord(n, t0, E, 0.2, 500, 3200, swell=0.015, gain=1.1)
        x += P.thump(n, t0, 60, 170, 30, 12) * 1.2
    x += chord(n, 0.44, A, 3.6, 600, 4200, swell=0.03, gain=1.6)
    x += chord(n, 0.44, [55.0, 82.4], 3.0, 300, 900, swell=0.03, gain=0.9)
    x += P.thump(n, 0.44, 48, 180, 20, 6) * 2.0
    wash = P.filt(P.noise(n), "highpass", 5000, 2) * P.env_exp(n, 1.3, 0.44) * P.attack(n, 0.06, 0.44)
    x += wash * 0.35
    x += P.settle(n, 0.5, 1.6, 90, 4000, 12000, 0.5)
    return P.hall(x, 2.4, 2.0, 0.26, bright=6000)


def defeat():
    n = P.n_of(6.0)
    x = np.zeros(n)
    bell = [110.0, 165.2, 232.2, 303.8, 398.8, 525.4]
    x += P.thump(n, 0, 36, 140, 14, 5) * 1.8
    x += gong(n, 0.0, bell, 0.9, 1.5)
    x += gong(n, 1.7, bell, 1.1, 0.9)
    x += P.thump(n, 1.7, 36, 120, 14, 6) * 1.4
    x += chord(n, 0.05, [55.0, 82.4, 110.0, 130.8], 4.2, 900, 160, swell=0.4, sag=1.0, gain=1.3)
    return P.hall(tail(P.drive(x, 1.2)), 2.6, 1.8, 0.3, bright=2400)


def touchdown():
    """the winning point landing as time stops (won or lost alike): a heavy slam, the energy draining away (a roar
    falling), a long rumble under the slow motion"""
    keep = P.rng
    P.rng = np.random.default_rng(23)   # its own: the other sounds keep theirs
    n = P.n_of(3.2)
    x = np.zeros(n)
    x += P.crack(n, 0, 0.004, 1800, 1.8) + P.thump(n, 0, 34, 190, 14, 5) * 2.8 + P.blast(n, 0, 6, 1.3, cut=2500)
    x += P.body(n, 1200, 10, 0, 1.2)
    x += P.roar(n, 0.04, 2.2, 150, 42, 2600, 250, 1.6, curve=0.8, falling=True)
    x += P.rumble(n, 0.1, 2.6, 150, 1.8)
    y = P.hall(tail(P.drive(x, 1.3), 0.6), 2.4, 1.8, 0.26, bright=2600)
    P.rng = keep
    return y


def main():
    P.write("point_win.wav", win(), peak=0.7)   # a little hotter than the rest: a point is to be heard
    P.write("point_lose.wav", lose(), peak=0.7)
    P.write("finale_game.wav", game())
    P.write("finale_touchdown.wav", touchdown())
    P.write("finale_land.wav", land())
    P.write("finale_victory.wav", victory())
    P.write("finale_defeat.wav", defeat())


if __name__ == "__main__":
    main()
