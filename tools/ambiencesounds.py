#!/usr/bin/env python3
"""The ambience: data/sounds/amb_*.wav and crowd_*.wav (Ambience.h plays them), cut and looped from real
recordings, downloaded here (into build/ambience-src, not in the repository):

  crowd   Gregor Quendel, "Free Crowd Cheering Sounds", CC-BY 4.0 (credited in AUTHORS)
          https://opengameart.org/content/free-crowd-cheering-sounds
  waves   jasinski, "alkaibeach", and transitking, "wavesound" (cut by OpenGameArt), CC0
          https://opengameart.org/content/beach-ocean-waves, https://opengameart.org/content/water-waves
  gulls   "Solo Seagull Sound Effects", CC0
          https://opengameart.org/content/solo-seagull-sound-effects

  amb_beach.wav        the beach, a seamless loop (30 s), never still: the sea out behind the palms, the recorded
                       waves in three distances (darkened by it), overlapping, over a surf and a little wind, in the
                       open air
  amb_stage.wav        the lineup's dark stage before the fight, a seamless loop (16 s), made: a deep drone
                       breathing, a heartbeat of sub thumps, risers, a faint electric buzz and sparks
  amb_stage_hot.wav    the same once START is pressed (a loop, crossfaded in through the countdown): the heartbeat
                       twice as fast, the drone open wider, crackling all over
  stage_charge.wav     3 s, once, START into the FIGHT: the energy charging, rising and opening
  amb_after_win.wav    the winners' stage after the fight, won or watching (a loop, 16 s, made): a warm glow, a slow
                       major pad breathing, embers crackling
  amb_after_lose.wav   the same, lost: dark and quiet, a low minor pad, a cold wind, a far rumble
  amb_gull1..4.wav     a gull far off, now and then
  amb_crowd.wav        the crowd at rest, a seamless loop: a crowd's murmur
  amb_crowd_up.wav     the crowd caught up, a seamless loop: cheering and chatter (a rally, a big moment), its own
                       swells ridden out (steady: rising and falling it would roll like the surf)
  crowd_cheer.wav      a point: a cheer
  crowd_cheer_big.wav  a long rally's point, a power hit's: a roar
  crowd_win.wav        the match won: a long roar
  (the crowd and the beach at 22050 Hz: the recordings are no finer, half the size)

Run: python3 tools/ambiencesounds.py   (needs ffmpeg, numpy and scipy; the waves' placing has a fixed seed)
"""
import io
import os
import subprocess
import sys
import urllib.request
import zipfile

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import powersounds as P   # noqa: E402  (its filters, room and limiter)

RATE = 44100
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SRC = os.path.join(ROOT, "build", "ambience-src")
OUT = os.path.join(ROOT, "data", "sounds")
UA = {"User-Agent": "Mozilla/5.0 (X11; Linux x86_64) TeamBlobbyVolley-ambience"}
OGA = "https://opengameart.org/sites/default/files/"
CROWD_ZIP = OGA + "gregor_quendel_-_free_crowd_cheering_sounds_-_mp3.zip"
WAVES = [OGA + "wave_0%d_cc0-18363__jasinski__alkaibeach.flac" % k for k in (1, 2, 3, 4)] + \
    [OGA + "wave_0%d_cc0-11505__transitking__wavesound.flac" % k for k in (1, 2, 3, 4)]
GULLS = [OGA + "Seagull%%20Ambient%%20%d.wav" % k for k in (1, 2, 3, 5)]
rng = np.random.default_rng(1983)


def fetch(url, name):
    path = os.path.join(SRC, name)
    if not os.path.exists(path):
        os.makedirs(SRC, exist_ok=True)
        data = urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120).read()
        with open(path, "wb") as f:
            f.write(data)
    return path


def crowd_track(number):
    """a track of the crowd pack (its number), the zip fetched once"""
    z = zipfile.ZipFile(fetch(CROWD_ZIP, "crowd.zip"))
    name = next(n for n in z.namelist() if " - %02d - " % number in n)
    return decode(io.BytesIO(z.read(name)))


def decode(src):
    """any audio file (a path or bytes) as a stereo float array at RATE (ffmpeg)"""
    data = src.read() if hasattr(src, "read") else None
    cmd = ["ffmpeg", "-v", "error", "-i", "-" if data is not None else src, "-ac", "2", "-ar", str(RATE),
           "-f", "f32le", "-"]
    raw = subprocess.run(cmd, input=data, capture_output=True, check=True).stdout
    x = np.frombuffer(raw, "<f4").reshape(-1, 2).astype(float)
    return [x[:, 0].copy(), x[:, 1].copy()]


def cut(chans, a, b, fade_in=0.05, fade_out=0.5):
    n0, n1 = int(a * RATE), int(b * RATE)
    out = []
    for c in chans:
        y = c[n0:n1].copy()
        fi, fo = int(fade_in * RATE), int(fade_out * RATE)
        y[:fi] *= np.linspace(0, 1, fi) ** 2
        y[-fo:] *= np.linspace(1, 0, fo) ** 2
        out.append(y)
    return out


def burst(chans, a, length, fade_out, lead=0.3, within=4.0):
    """a reaction: from the recording at a, cut where the crowd is already up (lead seconds before it gets within
    `within` dB of its loudest), so it bursts out (a 0.2 s rise) instead of swelling up slowly; length seconds"""
    n0, n1, h = int(a * RATE), int((a + length + 6) * RATE), RATE // 20
    m = (chans[0][n0:n1] + chans[1][n0:n1]) / 2
    db = np.array([10 * np.log10(max(1e-12, (m[i:i + h] ** 2).mean())) for i in range(0, len(m) - h, h)])
    up = int(np.argmax(db > db.max() - within)) * h / RATE
    start = a + max(0.0, up - lead)
    return cut(chans, start, start + length, 0.2, fade_out)


def steady(chans, window=1.5, amount=0.85):
    """the crowd's own swells (cheering rising and falling every few seconds, rolling like surf) ridden out: each
    sample's gain the inverse of the loudness around it (over `window` seconds), `amount` of the way"""
    m = (chans[0] + chans[1]) / 2
    h = int(window * RATE)
    env = np.sqrt(np.convolve(m ** 2, np.ones(h) / h, mode="same")) + 1e-6
    g = (np.median(env) / env) ** amount
    g = np.clip(g, 0.25, 4.0)
    return [c * g for c in chans]


def looped(chans, a, b, fade=2.0):
    """a seamless loop of a .. b: its tail (b .. b + fade) crossfaded into its start (equal power)"""
    n0, n, f = int(a * RATE), int((b - a) * RATE), int(fade * RATE)
    u = np.linspace(0, 1, f)
    out = []
    for c in chans:
        x = c[n0:n0 + n + f]
        y = x[:n].copy()
        y[:f] = x[:f] * np.sin(u * np.pi / 2) + x[n:n + f] * np.cos(u * np.pi / 2)
        out.append(y)
    return out


def write(name, chans, peak=0.6, rate=RATE):
    import wave
    l, r = chans
    if rate != RATE:
        l, r = signal.resample_poly(l, rate, RATE), signal.resample_poly(r, rate, RATE)
    m = max(1e-9, np.max(np.abs(l)), np.max(np.abs(r)))
    data = np.stack([l / m * peak, r / m * peak], axis=1)
    pcm = (np.clip(data, -1, 1) * 32767).astype("<i2")
    with wave.open(os.path.join(OUT, name), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm.tobytes())


def beach():
    """30 s, looping, never still: the recorded waves (both packs, 8 clips) in three distances: the near ones breaking
    every few seconds (louder, nearer one side), the middle ones between them (darker, softer), the far ones
    overlapping all the time (a dark roar); under them a surf and a little wind. Laid out over the loop's end into its
    start (no seam)"""
    T, n = 30.0, int(30.0 * RATE)
    waves = []
    for k, u in enumerate(WAVES):
        w = decode(fetch(u, "wave%d.flac" % k))
        # each clip carries its own background: faded in and out (no step where it starts and ends)
        m, f0, f1 = len(w[0]), int(0.35 * RATE), int(0.8 * RATE)
        env = np.ones(m)
        env[:f0] = np.sin(np.linspace(0, np.pi / 2, f0)) ** 2
        env[-f1:] = np.cos(np.linspace(0, np.pi / 2, f1)) ** 2
        waves.append([c * env for c in w])
    l, r = np.zeros(n), np.zeros(n)

    def layer(gain, gap, cut, width, start):
        t = start
        order = []
        while t < T:
            if not order:
                order = list(rng.permutation(len(waves)))
            w = waves[order.pop()]
            if cut:
                w = [P.filt(c, "lowpass", cut, 2) for c in w]
            g = gain * rng.uniform(0.7, 1.0)
            pan = rng.uniform(-width, width)
            i = int(t * RATE)
            for ch, src, side in ((l, w[0], 1 - pan), (r, w[1], 1 + pan)):
                idx = (np.arange(len(src)) + i) % n       # wrapping round: the loop has no seam
                np.add.at(ch, idx, src * g * side)
            t += rng.uniform(*gap)

    # the sea is out behind the palms, across the sand: no wave near, the hiss of the breaking water gone with the
    # distance, the swells gentle over an even wash
    layer(0.6, (5.0, 8.0), 1600, 0.2, 0.5)          # the nearest breakers
    layer(0.5, (1.5, 3.0), 1000, 0.35, 1.8)         # further
    layer(0.4, (0.6, 1.4), 600, 0.5, 0.2)           # far off
    peak = max(np.max(np.abs(l)), np.max(np.abs(r)))

    def bed(rate):
        k = int(T * rate) + 3
        pts = rng.random(k)
        y = np.interp(np.arange(n) / RATE * rate, np.arange(k), pts)
        y[-RATE:] = y[-RATE:] * np.linspace(1, 0, RATE) + y[:RATE] * np.linspace(0, 1, RATE)   # loops
        return y

    def noise_loop(cut, kind):
        f = RATE
        x = P.filt(rng.uniform(-1, 1, n + f), kind, cut, 2)
        u = np.linspace(0, 1, f)
        y = x[:n].copy()
        y[:f] = x[:f] * np.sin(u * np.pi / 2) + x[n:] * np.cos(u * np.pi / 2)   # loops without a seam
        return y

    for ch in (l, r):
        ch += noise_loop(500, "lowpass") * (0.7 + 0.3 * bed(0.2)) * peak * 0.35     # the surf
        ch += noise_loop([400, 1500], "bandpass") * bed(0.12) ** 2 * peak * 0.06    # the wind
    return air([l, r])


def air(chans, decay=2.2, mix=0.45, bright=1800):
    """the open air between: a dark tail of each sound, each ear its own, wrapping round the loop (circular, no seam)"""
    n = len(chans[0])
    out = []
    for ch in chans:
        m = int(2.0 * RATE)
        ir = rng.uniform(-1, 1, m) * np.exp(-np.arange(m) / RATE * decay)
        ir = P.filt(ir, "lowpass", bright, 2)
        ir[: int(0.03 * RATE)] = 0
        ir = np.concatenate([ir, np.zeros(n - m)])
        wet = np.fft.irfft(np.fft.rfft(ch) * np.fft.rfft(ir), n)
        wet *= np.sqrt((ch ** 2).mean() / max(1e-12, (wet ** 2).mean()))
        out.append(ch * (1 - mix) + wet * mix)
    return out


def periodic(x, fn):
    """fn (a filter) applied to the loop x as if it went round forever: no seam where it wraps"""
    n = len(x)
    return fn(np.concatenate([x, x, x]))[n:2 * n]


def stage(hot=False):
    """16 s, looping (every part repeats exactly over it): the lineup's dark stage before the fight, made (no
    recording is this): a deep drone (A and E, detuned saws) its filter breathing open every 8 s, a heartbeat of a
    sub thump at 90 bpm (every fourth beat harder), a noise riser into every eighth beat, a faint electric buzz and
    sparks now and then (the stage's lightning); in the open air. hot: the same stage once START is pressed (the
    countdown): the heartbeat twice as fast, the drone breathing faster and open wider, its octave up front, the
    electricity crackling all over"""
    T = 16.0
    n = int(T * RATE)
    t = np.arange(n) / RATE
    # the drone: its frequencies whole cycles over the loop (multiples of 1/16 Hz)
    drone = np.zeros(n)
    for f, g in ((55.0, 1.0), (55.25, 0.8), (82.5, 0.55), (82.75, 0.45), (110.0, 0.3)):
        drone += g * signal.sawtooth(2 * np.pi * f * t)
    dark = periodic(drone, lambda x: P.filt(x, "lowpass", 160, 2))
    bright = periodic(drone, lambda x: P.filt(x, "lowpass", 2600 if hot else 1500, 2))
    breath = 0.5 - 0.5 * np.cos(2 * np.pi * t / (2.0 if hot else 8.0))
    if hot:
        breath = 0.4 + 0.6 * breath
    drone = dark * (1 - breath) + bright * breath
    # its octave above (A and E again), for presence on small speakers, opening with the breath
    high = sum(g * signal.sawtooth(2 * np.pi * f * t) for f, g in ((220.0, 1.0), (220.5, 0.8), (330.0, 0.6)))
    high = periodic(high, lambda x: P.filt(x, "lowpass", 3000 if hot else 1800, 2)) * (0.35 + 0.65 * breath)
    # the heartbeat: 90 bpm, 24 beats (hot: 180, 48)
    beats = 48 if hot else 24
    beat = T / beats
    pulse = np.zeros(n)
    m = int(0.5 * RATE)
    tt = np.arange(m) / RATE
    for k in range(beats):
        f0, f1 = (120, 45) if k % 4 == 0 else (95, 48)
        freq = f1 + (f0 - f1) * np.exp(-tt * 30)
        hit = np.sin(2 * np.pi * np.cumsum(freq) / RATE) * np.exp(-tt * (9 if k % 4 == 0 else 13))
        hit = np.tanh(2.2 * hit)   # harmonics: heard on small speakers too
        hit *= 1.0 if k % 4 == 0 else 0.55
        idx = (np.arange(m) + int(k * beat * RATE)) % n
        np.add.at(pulse, idx, hit)
    # a riser into every eighth beat (the loop's start and its middle)
    riser = np.zeros(n)
    rl = int(beat * 4 * RATE)
    u = np.arange(rl) / rl
    ns = P.filt(rng.uniform(-1, 1, rl), "highpass", 300, 2)
    swell = P.sweep_bp(ns, 400, 3500, q=2.0) * u ** 2.5
    tail = int(0.03 * RATE)
    swell[-tail:] *= np.linspace(1, 0, tail)   # no click where it meets the beat
    for k in range(8, beats + 1, 8):
        idx = (np.arange(rl) + int(k * beat * RATE) - rl) % n
        np.add.at(riser, idx, swell)
    # the electricity: a buzz (100 Hz, its harmonics, flickering) and sparks
    buzz = sum(np.sin(2 * np.pi * 100 * h * t) / h for h in range(1, 12))
    flick = periodic(rng.uniform(0, 1, n), lambda x: P.filt(x, "lowpass", 6, 1))
    buzz = periodic(buzz, lambda x: P.filt(x, "bandpass", [600, 3000], 2)) * (0.3 + 0.7 * flick / flick.max())
    sparks = np.zeros(n)
    for k in range(40 if hot else 10):
        a = rng.uniform(0, T)
        ln = int(rng.uniform(0.05, 0.25) * RATE)
        burst = rng.uniform(-1, 1, ln) * (rng.random(ln) < 0.08) * np.exp(-np.arange(ln) / ln * 4)
        np.add.at(sparks, (np.arange(ln) + int(a * RATE)) % n, burst)
    sparks = periodic(sparks, lambda x: P.filt(x, "bandpass", [2500, 9000], 2))

    def norm(x):
        return x / max(1e-9, np.sqrt((x ** 2).mean()))
    mono = norm(drone) * 0.45 + norm(high) * (0.35 if hot else 0.22) + norm(pulse) * 0.55 + norm(riser) * 0.18 \
        + norm(buzz) * (0.1 if hot else 0.05) + norm(sparks) * (0.12 if hot else 0.06)
    # a little width: the drone's two ears slightly apart, the rest in the middle
    side = periodic(norm(drone), lambda x: P.filt(x, "bandpass", [200, 900], 2)) * 0.08
    return air([mono + side, mono - side], decay=3.0, mix=0.3, bright=4000)


def after(won):
    """16 s, looping (every part whole cycles over it): the winners' stage after the fight, not the lineup's tension
    (no heartbeat, no buzz). Won (or watching): a warm glow, a slow A major pad breathing open every 8 s over a low A,
    embers crackling now and then, a little air. Lost: dark and quiet, a low A minor pad barely opening, a cold wind
    rising and falling, a far rumble now and then"""
    T = 16.0
    n = int(T * RATE)
    t = np.arange(n) / RATE

    def q(f):
        return round(f * T) / T   # whole cycles over the loop

    def pad(freqs, lo, hi, period):
        y = np.zeros(n)
        for f in freqs:
            for d in (-1, 1):
                y += signal.sawtooth(2 * np.pi * (q(f) + d / T) * t)
        dark = periodic(y, lambda x: P.filt(x, "lowpass", lo, 2))
        bright = periodic(y, lambda x: P.filt(x, "lowpass", hi, 2))
        b = 0.5 - 0.5 * np.cos(2 * np.pi * t / period)
        return dark * (1 - b) + bright * b

    def norm(x):
        return x / max(1e-9, np.sqrt((x ** 2).mean()))
    if won:
        body = pad([110.0, 164.8, 220.0, 277.2, 329.6], 600, 1800, 8.0)
        low = np.sin(2 * np.pi * q(55.0) * t)
        embers = np.zeros(n)
        for k in range(18):
            a = rng.uniform(0, T)
            ln = int(rng.uniform(0.04, 0.12) * RATE)
            burst = rng.uniform(-1, 1, ln) * (rng.random(ln) < 0.05) * np.exp(-np.arange(ln) / ln * 5)
            np.add.at(embers, (np.arange(ln) + int(a * RATE)) % n, burst)
        embers = periodic(embers, lambda x: P.filt(x, "bandpass", [2000, 8000], 2))
        airy = periodic(rng.uniform(-1, 1, n), lambda x: P.filt(x, "bandpass", [3000, 7000], 2))
        mono = norm(body) * 0.6 + norm(low) * 0.25 + norm(embers) * 0.08 + norm(airy) * 0.03
    else:
        body = pad([55.0, 82.4, 110.0, 130.8], 220, 520, 16.0)
        wind = periodic(rng.uniform(-1, 1, n), lambda x: P.filt(x, "bandpass", [250, 1100], 2))
        gust = periodic(rng.uniform(0, 1, n), lambda x: P.filt(x, "lowpass", 0.4, 1))
        gust = (gust - gust.min()) / max(1e-9, gust.max() - gust.min())
        far = np.zeros(n)
        for a in (3.0, 11.5):
            m = int(2.5 * RATE)
            r = P.filt(rng.uniform(-1, 1, m), "lowpass", 120, 2) * np.sin(np.linspace(0, np.pi, m)) ** 2
            np.add.at(far, (np.arange(m) + int(a * RATE)) % n, r)
        mono = norm(body) * 0.6 + norm(wind) * gust * 0.22 + norm(far) * 0.2
    side = periodic(norm(body), lambda x: P.filt(x, "bandpass", [200, 900], 2)) * 0.08
    return air([mono + side, mono - side], decay=2.0, mix=0.35, bright=4000)


def charge():
    """3 s, once, from START into the FIGHT (the stage's last boom lands on its end): the energy charging, a deep
    roar gliding up an octave and more and opening, a driven sub gliding up under it, a noise sweep climbing over
    it, sparks thickening"""
    L = 3.0
    n = int((L + 0.02) * RATE)
    u = np.clip(np.arange(n) / RATE / L, 0, 1)
    x = P.roar(n, 0.0, L, 55, 150, 300, 4000, 1.0, curve=2.0)
    sweep = P.sweep_bp(P.filt(rng.uniform(-1, 1, n), "highpass", 200, 2), 300, 7000, q=2.5, curve=2.0) * u ** 2.2 * 0.8
    sparks = P.settle(n, 0.3, L - 0.3, 160, 3000, 10000, 0.5) * u
    # its weight: a sub gliding up 40 .. 110 Hz, driven (harmonics: heard on small speakers), swelling
    f = 40 + 70 * u ** 1.6
    sub = np.tanh(2.5 * np.sin(2 * np.pi * np.cumsum(f) / RATE)) * (0.2 + 0.8 * u ** 1.5)
    y = (x * 1.5 + sweep * 0.6 + sparks + sub * 1.2) * np.minimum(1, (np.arange(n)[::-1] / RATE) / 0.02)   # cut on the boom
    return P.hall(y, 1.0, 4, 0.18, bright=5000)


def main():
    os.makedirs(OUT, exist_ok=True)
    write("amb_beach.wav", beach(), rate=RATE // 2)
    write("amb_stage.wav", stage(), rate=RATE // 2)
    write("amb_stage_hot.wav", stage(hot=True), rate=RATE // 2)
    write("stage_charge.wav", charge(), peak=0.5)
    write("amb_after_win.wav", after(True), rate=RATE // 2)
    write("amb_after_lose.wav", after(False), rate=RATE // 2)
    for k, u in enumerate(GULLS):
        g = decode(fetch(u, "gull%d.wav" % k))
        g = [P.filt(c, "lowpass", 4500, 2) for c in g]    # far off
        write("amb_gull%d.wav" % (k + 1), P.hall(g, 1.0, 4, 0.35, bright=3000), peak=0.5, rate=RATE // 2)
    write("amb_crowd.wav", looped(crowd_track(10), 13.0, 31.0), rate=RATE // 2)
    write("amb_crowd_up.wav", looped(steady(crowd_track(7)), 8.5, 23.5), rate=RATE // 2)
    write("crowd_cheer.wav", burst(crowd_track(4), 4.5, 6.0, 3.0), rate=RATE // 2)
    write("crowd_cheer_big.wav", burst(crowd_track(3), 4.0, 10.0, 4.5), rate=RATE // 2)
    write("crowd_win.wav", burst(crowd_track(1), 4.0, 14.0, 5.0), rate=RATE // 2)


if __name__ == "__main__":
    main()
