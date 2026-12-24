#!/usr/bin/env python3
"""Synthesizes every sound in the game (original, no samples).
Output: data/*.bin, mono signed 16-bit big-endian at 24 kHz."""
import math, random, struct, os

R = 24000
random.seed(7)
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data')

def save(name, s):
    peak = max(1e-9, max(abs(v) for v in s))
    k = min(1.0, 0.92 / peak)
    with open(os.path.join(OUT, name + '.bin'), 'wb') as f:
        f.write(struct.pack('>%dh' % len(s), *[int(v * k * 32767) for v in s]))

def synth(sec, fn):
    return [fn(i / R, i / (sec * R)) for i in range(int(sec * R))]

def noise(): return random.uniform(-1, 1)

def lowpass(s, a):
    y, out = 0.0, []
    for v in s:
        y += (v - y) * a
        out.append(y)
    return out

def sweep(sec, f0, f1, decay, square=False):
    ph, out = 0.0, []
    for i in range(int(sec * R)):
        t = i / (sec * R)
        ph += (f0 + (f1 - f0) * t) / R
        w = math.sin(2 * math.pi * ph)
        if square: w = 0.6 if w > 0 else -0.6
        out.append(w * math.exp(-decay * t))
    return out

def mix(*parts):
    n = max(len(p) for p in parts)
    return [sum(p[i] for p in parts if i < len(p)) for i in range(n)]

os.makedirs(OUT, exist_ok=True)
save('shot',    mix(synth(.16, lambda t, x: noise() * math.exp(-9 * x)), sweep(.12, 500, 90, 4)))
save('shotgun', mix(lowpass(synth(.45, lambda t, x: noise() * math.exp(-6 * x)), .45), sweep(.3, 160, 40, 3)))
save('punch',   mix(lowpass(synth(.13, lambda t, x: noise() * math.exp(-8 * x)), .25), sweep(.14, 220, 60, 3)))
save('jump',    [v * .45 for v in sweep(.15, 250, 620, 2.5)])
save('smash',   mix(lowpass(synth(.5, lambda t, x: noise() * math.exp(-5 * x) * (1 if int(t * 55) % 2 else .35)), .5), sweep(.3, 120, 45, 3)))
save('boom',    mix(lowpass(synth(1.0, lambda t, x: noise() * math.exp(-4 * x)), .12), sweep(.8, 90, 28, 2.5)))
save('pickup',  sweep(.08, 660, 660, 1, True) + sweep(.12, 990, 990, 2, True))
save('win',     sum((sweep(.13, f, f, 1, True) for f in (523, 659, 784)), []) + sweep(.5, 1046, 1046, 3, True))
save('zap',     mix(sweep(.45, 1400, 180, 1.5, True), synth(.45, lambda t, x: noise() * .4 * (1 - x))))

# Music: an original 16-bar loop in A minor: bass, arpeggio, kick, snare, hat.
BPM = 132
STEP = int(R * 60 / BPM / 4)
BARS = 16
song = [0.0] * (STEP * 16 * BARS)

def put(at, s, vol):
    for i, v in enumerate(s):
        song[(at + i) % len(song)] += v * vol

def hz(n): return 440.0 * 2 ** ((n - 69) / 12)

kick  = sweep(.16, 150, 45, 4)
snare = mix(synth(.14, lambda t, x: noise() * math.exp(-7 * x)), sweep(.1, 190, 150, 5))
hat   = synth(.04, lambda t, x: noise() * math.exp(-8 * x))
CHORDS = [(45, 57, 60, 64), (41, 53, 57, 60), (43, 55, 59, 62), (40, 52, 56, 59)]
for bar in range(BARS):
    root, *tri = CHORDS[bar % 4]
    for s in range(16):
        at = (bar * 16 + s) * STEP
        if s % 4 == 0: put(at, kick, .9)
        if s % 8 == 4: put(at, snare, .35)
        if s % 2 == 0: put(at, hat, .12 if s % 4 else .07)
        if s % 2 == 0:
            f = hz(root + (12 if s in (6, 14) else 0))
            put(at, synth(STEP * 1.8 / R, lambda t, x: (2 * ((t * f) % 1) - 1) * (1 - x)), .22)
        if bar >= 4:
            n = tri[(s + (bar // 2)) % 3] + (12 if (s % 8) > 3 else 0) + (12 if bar >= 12 else 0)
            f = hz(n)
            if bar % 4 != 3 or s % 2 == 0:
                put(at, synth(STEP / R, lambda t, x: (1 if (t * f) % 1 < .25 else -1) * (1 - x) ** 2), .09)
save('music', lowpass(song, .6))
