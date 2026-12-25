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

def drive(s, k):
    """Overdrive: squashes and roughens, so nothing sounds polite."""
    return [math.tanh(v * k) for v in s]

def burst(sec, decay, tone):
    return lowpass(synth(sec, lambda t, x: noise() * math.exp(-decay * x)), tone)

def voice(sec, f0, f1, decay, vowel=(700, 1100)):
    """A man's grunt: a buzzing throat shaped by two mouth resonances."""
    ph, src = 0.0, []
    for i in range(int(sec * R)):
        x = i / (sec * R)
        ph += (f0 + (f1 - f0) * x) * (1 + .04 * noise()) / R
        env = min(1, x * 25) * math.exp(-decay * x)
        src.append(((2 * (ph % 1) - 1) + .35 * noise()) * env)
    out = [0.0] * len(src)
    for fc in vowel:
        r = 1 - math.pi * 130 / R
        c = 2 * r * math.cos(2 * math.pi * fc / R)
        y1 = y2 = 0.0
        for i, v in enumerate(src):
            y = v * (1 - r) + c * y1 - r * r * y2
            out[i] += y
            y1, y2 = y, y1
    peak = max(abs(v) for v in out)
    return [v / peak for v in out]

os.makedirs(OUT, exist_ok=True)
save('shot',    drive(mix(burst(.22, 11, .7), sweep(.16, 190, 45, 4)), 2.6))
save('shotgun', drive(mix(burst(.6, 7, .35), sweep(.45, 110, 30, 3), burst(.05, 3, 1)), 3.0))
save('punch',   drive(mix(burst(.09, 9, .12), sweep(.18, 130, 42, 4), [v * .5 for v in burst(.03, 4, .8)]), 2.4))
save('jump',    [v * .5 for v in mix(burst(.12, 5, .08), voice(.11, 130, 170, 3, (450, 900)))])
save('smash',   drive(mix(synth(.55, lambda t, x: noise() * math.exp(-6 * x) * (1 if int(t * 38) % 3 else .2)), sweep(.3, 95, 35, 3)), 1.8))
save('boom',    drive(mix(burst(1.3, 4.5, .07), sweep(1.0, 70, 22, 2.5), burst(.18, 4, .5)), 3.5))
save('pickup',  mix(burst(.04, 6, .9), sweep(.05, 320, 180, 3)) + [0.0] * 900 + mix(burst(.07, 7, .6), sweep(.09, 210, 120, 4)))
drum = drive(mix(sweep(.28, 120, 48, 4), burst(.06, 6, .3)), 2.0)
save('beep',    drum)
save('win',     drum + drum + mix(drum, burst(.9, 4, .25), sweep(.9, 75, 40, 2)))
save('hurt',    drive(voice(.24, 170, 95, 2.5), 2.2))
save('die',     drive(voice(.75, 230, 70, 2.0, (800, 1250)), 2.5))
save('zap',     drive(mix(sweep(.45, 620, 55, 1.5, True), synth(.45, lambda t, x: noise() * .6 * (1 - x))), 1.6))

# Music: an original 16-bar fight loop: heavy drums and a gritty bass riff.
BPM = 112
STEP = int(R * 60 / BPM / 4)
BARS = 16
song = [0.0] * (STEP * 16 * BARS)

def put(at, s, vol):
    for i, v in enumerate(s):
        song[(at + i) % len(song)] += v * vol

def hz(n): return 440.0 * 2 ** ((n - 69) / 12)

kick  = drive(sweep(.2, 110, 38, 4), 2.0)
snare = drive(mix(burst(.16, 7, .55), sweep(.1, 180, 120, 5)), 1.6)
hat   = [a - b for a, b in zip(*(lambda n: (n, lowpass(n, .3)))(burst(.035, 8, 1)))]
tom   = sweep(.18, 140, 70, 4)
ROOTS = [33, 33, 36, 31]
RIFF  = {0: 0, 3: 0, 6: 3, 8: 0, 11: 5, 14: 6}
for bar in range(BARS):
    root = ROOTS[bar % 4]
    for s in range(16):
        at = (bar * 16 + s) * STEP
        if s in (0, 6, 8, 11): put(at, kick, .9)
        if s % 8 == 4: put(at, snare, .55)
        if s % 2 == 0 and bar >= 2: put(at, hat, .12)
        if bar % 4 == 3 and s >= 12: put(at, tom, .5)
        if s in RIFF:
            f = hz(root + RIFF[s])
            note = synth(STEP * 2.4 / R, lambda t, x: ((2 * ((t * f) % 1) - 1) +
                         (2 * ((t * f * 1.007) % 1) - 1)) * (1 - x))
            put(at, drive(lowpass(note, .22 if bar < 8 else .4), 2.2), .3)
save('music', lowpass(song, .75))
