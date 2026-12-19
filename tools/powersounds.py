#!/usr/bin/env python3
"""The characters' power sounds in a match, made from scratch (no samples): data/sounds/power_*.wav.

  BLITZ
  power_arm.wav       the smash armed: the roar charging up fast, a snap and a punch as it locks, a hum waiting
  power_fizzle.wav    armed but no hit in time: the energy drains away, the roar sinking and choking
  power_orb2.wav      a touch adds the second orb: a surge of the roar into a punch ...
  power_orb3.wav      ... the third: bigger, a small blast and a rumble
  power_ready.wav     the smash is back after its cooldown: the roar swelling up softly, a low knock
  (the orb and ready sounds are heard only by the blob's own player: PowerSounds)
  power_smashN.wav    the smash with N orbs, an energy blast in time with its hit-stop (team/Power.h
                      HITSTOP_SMASH, 75 frames a second): a snap at the contact, the energy charging while the
                      game stands still (a deep rising roar), the explosion at the release, the ball ripping away
  SPRINGER
  power_airjump.wav   the air jump: a blast of air kicked down, the body thrown up through it
  power_hover.wav     the hover: air held beating under the feet, thinning out (cut short when jump is let go)
  (the air jump and the hover are heard only by the blob's own player)
  power_swift.wav     the swift hit: a blade of air, the ball struck clean and hard
  KOLOSS
  power_dive.wav      the stomp's dive: a mass dropping, the air roaring past
  power_stomp.wav     the stomp lands: the ground hit hard, rock splitting, stones raining, the earth rumbling
  power_spike.wav     a spike makes the ball heavy: a hammer on rock, the ball off like a boulder
  power_crush.wav     a heavy ball received: a crushing thud, a crunch, the ground groaning

  The style: epic, not arcade (no beeps, pings or whistles) and not a wash of noise either: every hit has a punch
  you hear on any speaker (thump: a sine falling to ~50 Hz), a crack and, for the koloss, stone knocking and its
  growl; the blitz's power is energy charging (roar: a deep rising doubled saw) and going off (blast); whooshes only where air moves; crackle only where it means something (settle: the rubble
  after a stomp, the static after a smash); a little room, not a hall.

Run: python3 tools/powersounds.py   (the same files every time: a fixed random seed; needs numpy and scipy)
"""
import os

import numpy as np
from scipy import signal

RATE = 44100
FPS = 75                      # the game's frames a second (the hit-stop is counted in them)
HITSTOP_SMASH = [0, 4, 8, 13]   # team/Power.h
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "sounds")
rng = np.random.default_rng(1977)


def n_of(sec):
    return int(RATE * sec)


def t_of(sec):
    return np.arange(n_of(sec)) / RATE


def noise(n):
    return rng.uniform(-1, 1, n)


def filt(x, kind, f, order=2):
    f = np.atleast_1d(f) / (RATE / 2)
    f = np.clip(f, 1e-4, 0.999)
    sos = signal.butter(order, f if len(f) > 1 else f[0], btype=kind, output="sos")
    return signal.sosfilt(sos, x)


def sweep_bp(x, f0, f1, q=4.0, curve=1.0):
    """a band pass whose centre glides from f0 to f1 (a state variable filter, per sample)"""
    n = len(x)
    out = np.empty(n)
    low = band = 0.0
    damp = 1.0 / q
    u = np.linspace(0, 1, n) ** curve
    fc = f0 * (f1 / f0) ** u
    k = 2 * np.sin(np.pi * np.minimum(fc, RATE / 6) / RATE)
    for i in range(n):
        low += k[i] * band
        high = x[i] - low - damp * band
        band += k[i] * high
        out[i] = band
    return out


def sine(freq):
    """a sine whose frequency follows the array freq"""
    return np.sin(2 * np.pi * np.cumsum(freq) / RATE)


def env_exp(n, rate, start=0):
    t = np.arange(n) / RATE - start
    e = np.exp(-np.maximum(t, 0) * rate)
    e[t < 0] = 0
    return e


def attack(n, sec, start=0):
    t = np.arange(n) / RATE - start
    return np.clip(t / max(sec, 1e-5), 0, 1)


def at(n, start, y):
    """y placed at start seconds into n samples"""
    out = np.zeros(n)
    i = n_of(start)
    m = min(len(y), n - i)
    if m > 0:
        out[i:i + m] = y[:m]
    return out


def grains(n, count, span, f_cut, start=0, size=(0.004, 0.02), decay=4.0):
    """bits of debris: short bursts of dark noise scattered over span seconds"""
    out = np.zeros(n)
    for _ in range(count):
        s = start + span * rng.random() ** 1.6
        d = rng.uniform(*size)
        g = noise(n_of(d)) * np.hanning(n_of(d)) * np.exp(-(s - start) * decay) * rng.uniform(0.4, 1)
        out += at(n, s, g)
    return filt(out, "lowpass", f_cut, 2)


def drive(x, k):
    return np.tanh(x * k) / np.tanh(k)


def limit(l, r, reduce_db=7.0, release=0.09):
    """a limiter: the gain turned down smoothly (1 ms in, release out) where the peaks are, so the body after a
    crack is as loud as it should be; gain, never clipping (no grit)"""
    a = np.maximum(np.abs(l), np.abs(r))
    th = np.max(a) * 10 ** (-reduce_db / 20)
    need = np.minimum(1.0, th / np.maximum(a, 1e-9))
    # look ahead 1 ms (the gain is down before the peak), then let it come back slowly
    w = n_of(0.001)
    need = np.minimum.reduce([np.roll(need, -k) for k in range(0, w, 4)])
    g = np.empty_like(need)
    cur = 1.0
    rel = 1 - np.exp(-1 / (release * RATE))
    for i in range(len(need)):
        cur = need[i] if need[i] < cur else cur + (need[i] - cur) * rel
        g[i] = cur
    return l * g, r * g


def write(name, sound, peak=0.6):   # headroom: SDL mixes the sounds playing with a hard clip
    l, r = sound if isinstance(sound, (list, tuple)) else (sound, sound)
    l, r = limit(l, r)
    m = max(1e-9, np.max(np.abs(l)), np.max(np.abs(r)))
    l, r = l / m * peak, r / m * peak
    # fade out the last few ms (no click)
    f = min(len(l), n_of(0.01))
    l[-f:] *= np.linspace(1, 0, f)
    r[-f:] *= np.linspace(1, 0, f)
    import wave
    data = np.stack([l, r], axis=1)
    pcm = (np.clip(data, -1, 1) * 32767).astype("<i2")
    with wave.open(os.path.join(OUT, name), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm.tobytes())


# ---------------------------------------------------------------- the layers

def crack(n, start=0.0, length=0.004, lo=2500, gain=1.0):
    """the transient: a few ms of bright noise"""
    m = n_of(length)
    return at(n, start, filt(noise(m), "highpass", lo, 2) * np.exp(-np.arange(m) / RATE * (3 / length)) * gain)


def body(n, cut, decay, start=0.0, gain=1.0, lo=40):
    """the weight of an impact: dark noise, fast decaying"""
    return filt(noise(n), "bandpass", [lo, cut], 2) * env_exp(n, decay, start) * attack(n, 0.001, start) * gain


def modes(n, freqs, decay, start=0.0, gain=1.0):
    """a struck thing ringing: inharmonic modes, the higher dying faster (stone: high decay, metal: low)"""
    t = np.arange(n) / RATE - start
    tt = np.maximum(t, 0)
    y = np.zeros(n)
    for k, f in enumerate(freqs):
        y += np.sin(2 * np.pi * f * tt + rng.uniform(0, 6.28)) * np.exp(-tt * decay * (1 + 0.6 * k)) / (1 + 0.5 * k)
    y[t < 0] = 0
    return y * gain


def settle(n, start, length, density, lo, hi, gain=1.0, size=(0.0008, 0.003)):
    """the crackle after it, on purpose: single small clicks thinning out (gravel settling after a stomp, static
    dying after lightning), each a tiny grain of noise, none overlapping into a hiss"""
    out = np.zeros(n)
    t = 0.0
    while t < length:
        t += rng.exponential(1.0 / (density * np.exp(-3.0 * t / length) + 1e-3))
        if t >= length:
            break
        d = rng.uniform(*size)
        m = max(8, n_of(d))
        g = noise(m) * np.exp(-np.arange(m) / m * 5) * rng.uniform(0.25, 1) ** 2 * np.exp(-2.0 * t / length)
        out += at(n, start + t, g)
    return filt(out, "bandpass", [lo, hi], 2) * gain


def rumble(n, start, length, cut=180, gain=1.0, wobble=7.0):
    """a long low roll (thunder, rock), its loudness rolling at random"""
    t = np.arange(n) / RATE - start
    tt = np.maximum(t, 0)
    r = filt(noise(n), "lowpass", cut, 2)
    w = filt(rng.random(n) ** 3, "lowpass", wobble, 1)
    w = w / max(1e-9, w.max())
    e = np.exp(-tt * (3.5 / length)) * attack(n, 0.06, start)
    e[t < 0] = 0
    return r * (0.35 + 0.65 * w) * e * gain


def thunder(n, start, length, close=1.0):
    """the sky answering: cracks rolling off, each further (darker, quieter), over a rumble"""
    y = rumble(n, start, length, 150, 3.0)
    k = 5 + int(4 * close)
    for j in range(k):
        s = start + length * 0.6 * (j / k) ** 1.4 + rng.uniform(0, 0.04)
        far = j / k
        m = n_of(0.25)
        c = filt(noise(m), "lowpass", 4500 * (1 - 0.8 * far) + 300, 2) * np.exp(-np.arange(m) / RATE * (18 - 8 * far))
        y += at(n, s, c * (1 - 0.75 * far) * 1.3 * close)
    return y


def whoosh(n, start, dur, f0, f1, gain=1.0, q=1.2):
    """something big moving past: band passed noise gliding, swelling and fading (a bell)"""
    m = n_of(dur)
    u = np.linspace(0, 1, m)
    w = sweep_bp(noise(m), f0, f1, q=q, curve=0.8) * np.sin(np.pi * u) ** 1.5
    return at(n, start, w * gain)


def hall(x, sec=2.2, decay=2.6, mix=0.35, bright=2600, pre=0.02):
    """the space: a big dark hall, each ear its own tail; x a sound or a (left, right) pair"""
    l, r = x if isinstance(x, (list, tuple)) else (x, x)
    n = n_of(sec)
    outs = []
    peak = max(np.max(np.abs(l)), np.max(np.abs(r)))
    for ch in (l, r):
        ir = noise(n) * np.exp(-np.arange(n) / RATE * decay)
        ir = filt(ir, "lowpass", bright, 2)
        ir[: n_of(pre)] = 0
        dry = np.concatenate([ch, np.zeros(n)])
        wet = signal.fftconvolve(ch, ir)
        wet = np.concatenate([wet, np.zeros(max(0, len(dry) - len(wet)))])[: len(dry)]
        wet /= max(1e-9, np.max(np.abs(wet)))
        outs.append(dry + wet * mix * peak)
    return outs


def thump(n, start=0.0, f_end=55.0, f_start=170.0, fall=22.0, decay=7.0):
    """the punch of a hit, audible on any speaker: a sine falling from f_start to f_end, its second harmonic
    pushed up by a little drive"""
    t = np.arange(n) / RATE - start
    tt = np.maximum(t, 0)
    y = sine(f_end + (f_start - f_end) * np.exp(-tt * fall)) * np.exp(-tt * decay) * attack(n, 0.001, start)
    y[t < 0] = 0
    return np.tanh(y * 1.6) / np.tanh(1.6)


def resonant(x, fc, q=6.0):
    """a resonant band pass whose centre follows the array fc"""
    out = np.empty(len(x))
    low = band = 0.0
    damp = 1.0 / q
    k = 2 * np.sin(np.pi * np.minimum(fc, RATE / 6) / RATE)
    for i in range(len(x)):
        low += k[i] * band
        high = x[i] - low - damp * band
        band += k[i] * high
        out[i] = band
    return out


def knock(n, start, freqs, decay, gain=1.0):
    """stone struck: a few low modes dying fast, with a dark crunch"""
    return modes(n, freqs, decay, start, gain) + body(n, 700, decay * 0.8, start, gain * 0.8)


def roar(n, start, length, f0=60.0, f1=150.0, cut0=900.0, cut1=2400.0, gain=1.0, curve=1.5, falling=False):
    """energy charging: a deep doubled saw roar gliding f0 to f1, opening up, a rush of noise under it (falling:
    the energy draining away instead, fading)"""
    m = n_of(length)
    u = np.linspace(0, 1, m)
    f = f0 + (f1 - f0) * u ** curve
    ph = np.cumsum(f) / RATE
    y = (2 * (ph % 1) - 1) + 0.5 * (2 * ((ph * 2.01) % 1) - 1)
    y = resonant(y, cut0 + (cut1 - cut0) * u, q=0.9)
    e = (1 - u) ** 1.5 if falling else 0.3 + 0.7 * u
    y = y * e + filt(noise(m), "bandpass", [300, 3000], 2) * ((1 - u) if falling else u ** 2) * 0.7
    y *= np.clip(u * length / 0.004, 0, 1)
    return at(n, start, y * gain)


def blast(n, start, decay, gain=1.0, cut=3500):
    """an explosion: dark noise hit hard, driven"""
    return drive(filt(noise(n), "lowpass", cut, 2) * env_exp(n, decay, start) * attack(n, 0.002, start) * 3, 3) * gain


def smash(level):
    # the smash, an energy blast in time with its hit-stop: a hard snap at the contact; while the game stands still
    # the energy charging, a deep rising roar; at the release an explosion, the ball ripping away, a rumble and
    # the crackle dying (all bigger with more orbs)
    freeze = HITSTOP_SMASH[level] / FPS
    lv = (level - 1) / 2.0
    n = n_of(1.3 + 0.4 * level)
    x = np.zeros(n)
    x += crack(n, 0, 0.003, 2500, 2.0) + thump(n, 0, 100, 240, 40, 25) * 1.0
    if freeze > 0:
        x += roar(n, 0.01, freeze, 60, 150, 900, 900 + 1500 * (0.4 + 0.6 * lv), 1.0 + 0.4 * lv)
    r = freeze
    x += blast(n, r, 9 - 3 * lv, 1.2 + 0.4 * lv)
    x += thump(n, r, 42, 180, 18, 10 - 2 * lv) * (2.6 + 0.8 * lv)
    x += whoosh(n, r + 0.03, 0.4, 2500, 500, 1.0, q=1.3)
    x += rumble(n, r + 0.05, 0.7 + 0.6 * lv, 200, 1.6 + lv)
    x += settle(n, r + 0.1, 0.8 + 0.5 * lv, 80 + 60 * lv, 1500, 9000, 1.3)
    return hall(drive(x, 1.5), 1.5, 3.2 - lv, 0.14 + 0.05 * lv)


def arm():
    # the smash armed: the roar charging up fast, a snap and a punch as it locks, a low hum of energy waiting
    T = 0.6
    n = n_of(T)
    lock = 0.17
    x = roar(n, 0, lock, 50, 130, 500, 1800, 1.0, curve=1.2)
    x += crack(n, lock, 0.003, 2500, 1.6)
    x += thump(n, lock, 75, 220, 40, 20) * 1.3
    x += roar(n, lock, 0.4, 70, 66, 600, 300, 0.5, falling=True)
    x += settle(n, lock + 0.03, 0.3, 40, 1500, 8000, 0.8)
    return hall(drive(x, 1.4), 0.8, 6, 0.1)


def fizzle():
    # armed but no hit: the energy drains away, the roar sinking and choking, a few spits
    T = 0.6
    n = n_of(T)
    x = roar(n, 0, 0.45, 120, 35, 1600, 300, 1.0, curve=0.7, falling=True)
    x += settle(n, 0.02, 0.4, 50, 1500, 7000, 1.0, size=(0.002, 0.006))
    x += crack(n, 0.0, 0.003, 2000, 0.8)
    return hall(drive(x, 1.3), 0.7, 6, 0.1)


def orb(third):
    # a touch adds an orb (its own player only): a short surge of the roar into a punch; the third bigger, with a
    # small blast and a rumble
    T = 0.8 if third else 0.5
    n = n_of(T)
    rise = 0.07 if third else 0.05
    x = roar(n, 0, rise, 70, 160 if third else 140, 700, 2600 if third else 2000, 1.0, curve=1.0)
    x += crack(n, rise, 0.003, 2500, 1.4)
    x += thump(n, rise, 70 if third else 85, 220, 35, 14 if third else 22) * (1.5 if third else 1.0)
    if third:
        x += blast(n, rise, 16, 0.6)
        x += rumble(n, rise + 0.03, 0.5, 200, 1.4)
    x += settle(n, rise + 0.03, 0.4 if third else 0.25, 50 if third else 30, 1500, 8000, 0.8)
    return hall(drive(x, 1.4), 0.9, 5, 0.12)


def ready():
    # the smash is back (its own player only): the roar swelling up softly, a low knock
    T = 0.45
    n = n_of(T)
    x = roar(n, 0, 0.18, 45, 100, 400, 1200, 0.7, curve=1.0)
    x += thump(n, 0.17, 85, 180, 35, 26) * 0.7
    return hall(drive(x, 1.2), 0.7, 6, 0.1)


# ---------------------------------------------------------------- SPRINGER

def airjump():
    # the air jump: a "fwump" of air kicked down, a short rush up
    T = 0.5
    n = n_of(T)
    x = thump(n, 0, 70, 180, 30, 18) * 1.3
    x += body(n, 900, 35, 0, 1.0, lo=120)
    x += whoosh(n, 0.0, 0.28, 500, 1800, 1.2, q=1.4)
    return hall(drive(x, 1.3), 0.7, 6, 0.1, bright=3500)


def hover():
    # the hover (its own player only; cut short when jump is let go: SoundManager::fadeOut, 0.15 s): air pushed down to hold
    # it up, a soft steady roar of it beating under the feet, thinning out over the hover's second (HOVER_UNTIL)
    T = 1.0
    n = n_of(T)
    t = np.arange(n) / RATE
    beat = 0.75 + 0.25 * np.sin(2 * np.pi * 9 * t + 0.4 * np.sin(2 * np.pi * 1.3 * t))
    # in and out smoothly (an S-curve in over 0.15 s, the fade to its end over its last 0.6 s), no longer
    fin = np.clip(t / 0.15, 0, 1)
    fout = np.clip((T - t) / 0.6, 0, 1)
    e = (fin * fin * (3 - 2 * fin)) * (fout * fout * (3 - 2 * fout))
    l = []
    for _ in range(2):
        air = resonant(noise(n), 700 + 250 * np.sin(2 * np.pi * 0.9 * t), q=1.1) * 1.1
        low = filt(noise(n), "lowpass", 220, 2) * 1.6
        l.append((air + low) * beat * e)
    return hall(l, 0.5, 8, 0.08, bright=3000)


def swift():
    # the swift hit: a quick swish into a hard, clean thwack
    T = 0.45
    n = n_of(T)
    hit = 0.045
    x = whoosh(n, 0, hit + 0.01, 1800, 5000, 0.9, q=1.6)
    x += crack(n, hit, 0.003, 2000, 2.2)
    x += thump(n, hit, 95, 260, 45, 20) * 1.3
    x += body(n, 3000, 50, hit, 1.0, lo=500)
    x += whoosh(n, hit + 0.01, 0.2, 2600, 900, 0.5, q=1.5)
    return hall(drive(x, 1.5), 0.6, 7, 0.08, bright=4000)


# ---------------------------------------------------------------- KOLOSS

def growl(n, start, length, f=62.0, gain=1.0, swell_in=True):
    """the koloss's voice under it: a low growl, its pitch wobbling"""
    t = np.arange(n) / RATE - start
    tt = np.maximum(t, 0)
    ph = 2 * np.pi * np.cumsum(f + 4 * np.sin(2 * np.pi * 9 * tt)) / RATE
    g = np.sin(ph) + 0.5 * np.sin(2 * ph) + 0.25 * np.sin(3 * ph + 1)
    e = (np.clip(tt / length, 0, 1) if swell_in else np.exp(-tt * (3 / length))) * (t >= 0) * (t < length * (1 if swell_in else 3))
    return np.tanh(g * 1.5) * e * gain * (0.8 + 0.2 * filt(rng.random(n), "lowpass", 30, 1))


def dive():
    # the stomp's dive: dark air roaring down, the koloss growling, louder until it hits
    T = 0.5
    n = n_of(T)
    t = np.arange(n) / RATE
    u = np.clip(t / 0.45, 0, 1)
    x = resonant(noise(n), 250 + 700 * u, q=0.9) * u ** 1.5 * 1.6
    x += growl(n, 0, 0.45, 58, 0.8)
    return hall(drive(x * np.clip((T - t) / 0.05, 0, 1), 1.3), 0.6, 7, 0.08)


def stomp():
    # the stomp lands: a huge thud, stone breaking, rubble rattling down after it
    T = 1.5
    n = n_of(T)
    x = crack(n, 0, 0.005, 1200, 1.8)
    x += thump(n, 0, 42, 150, 16, 6.5) * 2.8
    x += knock(n, 0.002, [130, 290, 520, 860], 28, 1.4)
    x += body(n, 4000, 45, 0.004, 1.0, lo=600)                # the split
    x += growl(n, 0.0, 0.35, 55, 0.7, swell_in=False)
    x += rumble(n, 0.05, 0.9, 160, 1.8)
    # after it, on purpose: the rubble settling, single dry clicks thinning out
    x += grains(n, 30, 0.5, 2400, start=0.05, decay=3) * 1.6
    x += settle(n, 0.2, 1.1, 110, 900, 6000, 2.0, size=(0.001, 0.004))
    return hall(drive(x, 1.5), 1.2, 4, 0.14, bright=2200)


def spike():
    # a spike makes the ball heavy: a hammer blow, a deep "thoom", the ball off like a boulder
    T = 0.9
    n = n_of(T)
    x = crack(n, 0, 0.004, 1500, 2.0)
    x += thump(n, 0, 50, 200, 22, 9) * 2.4
    x += knock(n, 0.001, [170, 380, 700], 34, 1.1)
    x += growl(n, 0.0, 0.25, 62, 0.6, swell_in=False)
    x += whoosh(n, 0.03, 0.3, 600, 250, 0.7, q=1.2)
    return hall(drive(x, 1.5), 1.0, 4.5, 0.12, bright=2200)


def crush():
    # a heavy ball received: a crushing thud, crunching, the blob groaning under it
    T = 0.9
    n = n_of(T)
    t = np.arange(n) / RATE
    x = crack(n, 0, 0.004, 1000, 1.3)
    x += thump(n, 0, 48, 160, 20, 10) * 2.3
    x += grains(n, 40, 0.28, 3200, decay=5, size=(0.003, 0.012)) * 1.8
    x += knock(n, 0.002, [150, 340], 30, 0.8)
    groan = growl(n, 0.03, 0.4, 70, 0.6, swell_in=False) * np.clip(1 - t / 0.6, 0, 1)
    x += groan
    return hall(drive(x, 1.5), 0.9, 4.5, 0.12, bright=2200)


def main():
    for level in (1, 2, 3):
        write("power_smash%d.wav" % level, smash(level))
    write("power_arm.wav", arm())
    write("power_fizzle.wav", fizzle())
    write("power_orb2.wav", orb(False))
    write("power_orb3.wav", orb(True))
    write("power_ready.wav", ready())
    write("power_airjump.wav", airjump())
    write("power_hover.wav", hover())
    write("power_swift.wav", swift())
    write("power_dive.wav", dive())
    write("power_stomp.wav", stomp())
    write("power_spike.wav", spike())
    write("power_crush.wav", crush())


if __name__ == "__main__":
    main()
