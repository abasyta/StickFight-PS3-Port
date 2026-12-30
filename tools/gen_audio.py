#!/usr/bin/env python3
"""Builds every sound in the game: synthesized here, or cut from the CC0
recordings in tools/sfx/ (needs ffmpeg).
Output: data/*.bin, mono signed 16-bit big-endian at 24 kHz."""
import math, random, struct, os, subprocess, array

R = 24000
random.seed(7)
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data')
SFX = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sfx')

def save(name, s):
    peak = max(1e-9, max(abs(v) for v in s))
    k = min(1.0, 0.92 / peak)
    with open(os.path.join(OUT, name + '.bin'), 'wb') as f:
        f.write(struct.pack('>%dh' % len(s), *[int(v * k * 32767) for v in s]))

def sample(name, start=0.0, length=None, rate=1.0):
    """A cut of a recording: from the first loud sample, faded out at the end.
    rate below 1 plays it slower and deeper."""
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', os.path.join(SFX, name), '-ac', '1',
                          '-ar', str(int(R / rate)), '-f', 's16le', '-'],
                         capture_output=True, check=True).stdout
    s = [v / 32768 for v in array.array('h', raw)][int(start * R):]
    top = max(abs(v) for v in s)
    first = next(i for i, v in enumerate(s) if abs(v) > top * .08)
    s = s[max(0, first - 48):]
    if length: s = s[:int(length * R)]
    tail = min(len(s), max(int(.02 * R), len(s) // 4))
    for i in range(tail):
        s[-1 - i] *= i / tail
    peak = max(abs(v) for v in s)
    return [v / peak for v in s]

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

os.makedirs(OUT, exist_ok=True)
def echo(s, taps):
    out = s + [0.0] * (max(int(t * R) for t, _ in taps) + 1)
    for t, g in taps:
        d = int(t * R)
        for i, v in enumerate(lowpass(s, .25)):
            out[i + d] += v * g
    return out

# Guns, hits and blasts come from real recordings. The fast ones are kept
# short so automatic fire does not pile up.
save('shot',    sample('rifle_shot_02.mp3', length=.5))
save('smg',     sample('ppsh_P_22P.ogg', start=1.1, length=.34))
# Machine guns: one full rifle shot with its echo rolling away.
def rifle():
    s = drive(sample('rifle_shot_03.mp3'), 2.2) + [0.0] * int(.5 * R)
    low = lowpass(s[:int(.6 * R)], .2)
    for t, a in ((.11, .3), (.23, .18), (.38, .1)):
        for i, v in enumerate(low):
            if i + int(t * R) < len(s): s[i + int(t * R)] += v * a
    return s

save('rifle',   rifle())
save('shotgun', drive(sample('artillery_02.mp3', length=.75), 1.6))
save('sniper',  drive(sample('rifle_shot_03.mp3', rate=.8), 1.6))
save('laser',   sample('laser_large_02.mp3', length=.4))
save('hiss',    [a - b for a, b in zip(*(lambda n: (n, lowpass(n, .25)))(
                synth(.6, lambda t, x: noise() * math.sin(math.pi * x) ** .6)))])
save('punch',   drive(sample('punch_heavy_01.mp3', length=.3), 1.5))
save('jump',    [v * .5 for v in burst(.12, 5, .08)])
save('smash',   sample('wood_heavy_01.mp3'))
save('boom',    drive(sample('explosion_crunch_02.mp3', length=1.3), 1.8))
save('pickup',  sample('metal_latch_01.mp3'))
save('rumble',  drive(mix(lowpass(synth(1.1, lambda t, x: noise() * math.sin(math.pi * x) * (1 if int(t * 19) % 2 else .45)), .05),
                      sweep(1.1, 52, 36, 1.0)), 3.0))
drum = drive(mix(sweep(.28, 120, 48, 4), burst(.06, 6, .3)), 2.0)
save('beep',    drum)
save('win',     drum + drum + mix(drum, burst(.9, 4, .25), sweep(.9, 75, 40, 2)))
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

# The wardrobe tune: a bouncy funk strut. Kick and clap, popping bass,
# off-beat stabs and a cheeky lead.
BPM = 114
STEP = int(R * 60 / BPM / 4)
song = [0.0] * (STEP * 16 * 8)

def pluck(n, sec, bright, decay=5):
    f = hz(n)
    w = synth(sec, lambda t, x: (2 * ((t * f) % 1) - 1) * math.exp(-decay * x) * min(1, t * 400) * (1 - x))
    return lowpass(w, bright)

clap = [a - b for a, b in zip(*(lambda n: (lowpass(n, .5), lowpass(n, .08)))(
        synth(.16, lambda t, x: noise() * (1 if t < .03 and int(t * 190) % 2 == 0 else math.exp(-9 * x)))))]
ROOTS = [40, 40, 45, 47]
CHORD = [(64, 67, 71), (64, 67, 74), (64, 69, 72), (66, 69, 75)]
BASS = {0: 0, 3: 12, 6: 0, 7: 10, 10: 7, 12: 12, 14: 10}
LEAD = [{0: 76, 3: 79, 6: 83, 8: 81, 11: 79}, {2: 76, 4: 74, 6: 76, 10: 71, 12: 74},
        {0: 81, 3: 84, 6: 81, 8: 79, 11: 76}, {0: 78, 2: 81, 4: 83, 8: 87, 10: 83, 12: 81, 14: 78}]
for bar in range(8):
    b = bar % 4
    for s in range(16):
        at = (bar * 16 + s) * STEP + (STEP // 5 if s % 2 else 0)     # swing
        if s in (0, 7, 8, 10): put(at, kick, .75)
        if s in (4, 12): put(at, clap, .8)
        put(at, hat, .16 if s % 4 == 2 else .07)
        if s in BASS: put(at, drive(pluck(ROOTS[b] + BASS[s], .24, .16, 3), 2.0), .42)
        if s in (2, 6, 11):
            for n in CHORD[b]: put(at, pluck(n, .11, .45), .1)
        if bar >= 2 and s in LEAD[b]: put(at, pluck(LEAD[b][s], .26, .35, 3), .24)
    if bar == 7:
        for s in (12, 13, 14, 15): put((bar * 16 + s) * STEP, tom, .5)
save('calm', song)
