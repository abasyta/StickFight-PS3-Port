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

os.makedirs(OUT, exist_ok=True)
# Gunshots: a sharp crack, a chest thump that drops in pitch, then a short
# tail that echoes off the walls. Soft clipping keeps them fat, not harsh.
def echo(s, taps):
    out = s + [0.0] * (max(int(t * R) for t, _ in taps) + 1)
    for t, g in taps:
        d = int(t * R)
        for i, v in enumerate(lowpass(s, .25)):
            out[i + d] += v * g
    return out

def gun(length, low, crack, body, tail):
    click = [v * crack for v in burst(.012, 3, 1.0)]
    thump = [v * 1.15 for v in sweep(length, low, 38, 4.2)]
    blast = [v * body for v in burst(length, 9, .38)]
    air = [v * .45 for v in burst(length * 1.6, 4.5, .09)]
    shot = drive(mix(click, thump, blast, air), 1.7)
    return echo(shot, [(.085, tail), (.17, tail * .5), (.29, tail * .22)])

def band(s, lo, hi):
    a, b = lowpass(s, hi), lowpass(s, lo)
    return [x - y for x, y in zip(a, b)]

# Automatic fire and pistol: crack, a barking mid body, a kick in the chest.
def rifle():
    crack = [v * 1.5 for v in burst(.022, 3.5, 1.0)]
    bark = [v * 3.2 for v in band(burst(.11, 5.5, 1.0), .06, .34)]
    kick = [v * 1.5 for v in sweep(.13, 165, 46, 3.6)]
    air = [v * .9 for v in burst(.2, 5.0, .10)]
    return echo(drive(mix(crack, bark, kick, air), 2.3), [(.062, .2), (.13, .1)])

# The long gun: a whip crack, a deep boom, and thunder rolling away.
def cannon():
    crack = [v * 2.2 for v in burst(.035, 3.0, 1.0)]
    bark = [v * 3.0 for v in band(burst(.3, 6.0, 1.0), .04, .30)]
    boom = [v * 1.8 for v in sweep(.75, 130, 30, 3.0)]
    roll = [v * 2.6 for v in burst(1.1, 3.6, .045)]
    s = drive(mix(crack, bark, boom, roll), 2.4)
    return echo(s, [(.11, .42), (.24, .27), (.41, .17), (.62, .09)])

save('shot',    gun(.20, 210, 1.3, 1.0, .26))
save('smg',     rifle())
save('shotgun', gun(.45, 150, 1.5, 1.5, .34))
save('sniper',  cannon())
save('laser',   echo(drive(mix(sweep(.3, 1500, 110, 2.6), [v * .6 for v in sweep(.3, 750, 60, 2.2)],
                              sweep(.22, 130, 45, 3.5)), 1.5), [(.07, .3), (.15, .15)]))
save('hiss',    [a - b for a, b in zip(*(lambda n: (n, lowpass(n, .25)))(
                synth(.6, lambda t, x: noise() * math.sin(math.pi * x) ** .6)))])
save('punch',   drive(mix(burst(.09, 9, .12), sweep(.18, 130, 42, 4), [v * .5 for v in burst(.03, 4, .8)]), 2.4))
save('jump',    [v * .5 for v in burst(.12, 5, .08)])
save('smash',   drive(mix(synth(.55, lambda t, x: noise() * math.exp(-6 * x) * (1 if int(t * 38) % 3 else .2)), sweep(.3, 95, 35, 3)), 1.8))
save('boom',    drive(mix(burst(1.3, 4.5, .07), sweep(1.0, 70, 22, 2.5), burst(.18, 4, .5)), 3.5))
save('pickup',  mix(burst(.04, 6, .9), sweep(.05, 320, 180, 3)) + [0.0] * 900 + mix(burst(.07, 7, .6), sweep(.09, 210, 120, 4)))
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
