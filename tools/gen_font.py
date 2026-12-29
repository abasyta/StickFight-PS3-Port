#!/usr/bin/env python3
"""Draws the game's own lettering ("Arena Round": chunky rounded capitals,
leaning forward) into source/font_data.h: a fill plane and an outline plane,
8-bit coverage, at two sizes. No outside font is used."""
import os
from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'source', 'font_data.h')
FIRST, LAST, SLANT, SS = 32, 90, 0.14, 4

# Strokes on a grid 0..w by 0..10. "o:cx,cy,rx,ry,from,to" is an arc (degrees,
# clockwise from 3 o'clock); otherwise a run of points.
G = {
 'A': (7, ['0,10 3.5,0 7,10', '1.4,6.6 5.6,6.6']),
 'B': (6, ['0,0 0,10', '0,0 3.4,0', 'o:3.4,2.4,2.2,2.4,270,450', '0,4.8 3.6,4.8', 'o:3.6,7.4,2.4,2.6,270,450', '3.6,10 0,10']),
 'C': (6.4, ['o:3.6,5,3.6,5,42,318']),
 'D': (6.4, ['0,0 0,10', '0,0 2,0', 'o:2,5,4.4,5,270,450', '2,10 0,10']),
 'E': (5.4, ['5.4,0 0,0 0,10 5.4,10', '0,4.8 4.4,4.8']),
 'F': (5.4, ['5.4,0 0,0 0,10', '0,4.8 4.4,4.8']),
 'G': (6.8, ['o:3.5,5,3.5,5,0,318', '7,5 4.2,5']),
 'H': (6, ['0,0 0,10', '6,0 6,10', '0,5 6,5']),
 'I': (0, ['0,0 0,10']),
 'J': (4.8, ['4.8,0 4.8,7', 'o:2.4,7,2.4,3,0,170']),
 'K': (6, ['0,0 0,10', '5.8,0 0,6', '2.2,4.2 6,10']),
 'L': (5, ['0,0 0,10 5,10']),
 'M': (8, ['0,10 0,0 4,6 8,0 8,10']),
 'N': (6.4, ['0,10 0,0 6.4,10 6.4,0']),
 'O': (7, ['o:3.5,5,3.5,5,0,360']),
 'P': (6, ['0,10 0,0 3.4,0', 'o:3.4,2.8,2.6,2.8,270,450', '3.4,5.6 0,5.6']),
 'Q': (7, ['o:3.5,5,3.5,5,0,360', '4.2,7 7,10.4']),
 'R': (6, ['0,10 0,0 3.4,0', 'o:3.4,2.7,2.5,2.7,270,450', '3.4,5.4 0,5.4', '3,5.4 6,10']),
 'S': (5.8, ['o:3,2.5,2.8,2.5,90,335', 'o:2.9,7.5,2.9,2.5,270,515']),
 'T': (6, ['0,0 6,0', '3,0 3,10']),
 'U': (6.2, ['0,0 0,6.6', 'o:3.1,6.6,3.1,3.4,0,180', '6.2,6.6 6.2,0']),
 'V': (6.8, ['0,0 3.4,10 6.8,0']),
 'W': (9.4, ['0,0 2.3,10 4.7,3 7.1,10 9.4,0']),
 'X': (6.2, ['0,0 6.2,10', '6.2,0 0,10']),
 'Y': (6.4, ['0,0 3.2,5 6.4,0', '3.2,5 3.2,10']),
 'Z': (6, ['0,0 6,0 0,10 6,10']),
 '0': (6, ['o:3,3,3,3,180,360', '6,3 6,7', 'o:3,7,3,3,0,180', '0,7 0,3']),
 '1': (3.6, ['0,2.2 2.8,0 2.8,10']),
 '2': (5.8, ['o:2.9,2.8,2.8,2.8,185,400', '5,4.6 0,10 5.8,10']),
 '3': (5.6, ['o:2.8,2.5,2.6,2.5,200,450', 'o:2.8,7.5,2.8,2.5,270,520']),
 '4': (6.4, ['4.8,10 4.8,0 0,7 6.4,7']),
 '5': (5.8, ['5.4,0 0.6,0 0.2,4.6', 'o:2.8,6.7,3,3.3,230,510']),
 '6': (6, ['o:3,6.8,3,3.2,0,360', 'o:5.4,6.6,5.4,6.6,182,268']),
 '7': (5.8, ['0,0 5.8,0 2,10']),
 '8': (5.8, ['o:2.9,2.5,2.5,2.5,0,360', 'o:2.9,7.4,2.9,2.6,0,360']),
 '9': (6, ['o:3,3.2,3,3.2,0,360', 'o:0.6,3.4,5.4,6.6,2,88']),
 '!': (0, ['0,0 0,6.4', '0,9.8 0,9.9']),
 '?': (5, ['o:2.5,2.6,2.5,2.6,190,450', '2.5,5.2 2.5,6.6', '2.5,9.8 2.5,9.9']),
 '.': (0, ['0,9.8 0,9.9']), ',': (1, ['1,9.6 0,11.4']),
 ':': (0, ['0,3 0,3.1', '0,8.6 0,8.7']), ';': (1, ['1,3 1,3.1', '1,8.6 0,11']),
 '-': (3.6, ['0,5.4 3.6,5.4']), '+': (5, ['0,5 5,5', '2.5,2.5 2.5,7.5']),
 '=': (5, ['0,3.8 5,3.8', '0,6.6 5,6.6']), '/': (4.6, ['0,10.4 4.6,-0.4']),
 "'": (0, ['0,0 0,2.2']), '"': (2.6, ['0,0 0,2.2', '2.6,0 2.6,2.2']),
 '(': (2.4, ['o:4,5,4,6,128,232']), ')': (2.4, ['o:-1.6,5,4,6,308,412']),
 '*': (4, ['2,0 2,5', '0,1.2 4,3.8', '4,1.2 0,3.8']), '<': (4, ['4,1 0,5 4,9']), '>': (4, ['0,1 4,5 0,9']),
 '%': (7, ['0,10 7,0', 'o:1.5,2,1.5,2,0,360', 'o:5.5,8,1.5,2,0,360']),
 '#': (6, ['2,0 1,10', '5,0 4,10', '0,3 6,3', '0,7 6,7']), '_': (5, ['0,10.6 5,10.6']),
 '$': (5.8, ['o:3,2.8,2.8,2.3,90,335', 'o:2.9,7.2,2.9,2.3,270,515', '3,-1 3,11']),
 '&': (6, ['6,10 1.2,3.4', 'o:2.8,2,2,2,140,400', '4.2,3.4 0.6,6.6', 'o:2.6,8,2.6,2,160,400', '4.6,9.2 6,6.4']),
 '@': (7, ['o:3.5,5,3.5,5,20,340', 'o:3.6,5,1.4,1.8,0,360']),
}

def points(spec):
    import math
    if spec.startswith('o:'):
        cx, cy, rx, ry, a, b = map(float, spec[2:].split(','))
        n = max(6, int((b - a) / 8))
        return [(cx + rx * math.cos(math.radians(a + (b - a) * i / n)),
                 cy + ry * math.sin(math.radians(a + (b - a) * i / n))) for i in range(n + 1)]
    return [tuple(map(float, p.split(','))) for p in spec.split()]

def glyph(ch, cap):
    w, strokes = G[ch]
    pen = cap * 0.23                      # stroke thickness
    ol = max(2.0, cap * 0.10)             # outline thickness
    unit = (cap - pen) / 10.0
    pad = int(ol + pen / 2 + unit * 1.6) + 2
    wpx = int(w * unit + pad * 2 + SLANT * cap) + 2
    hpx = cap + pad * 2
    planes = []
    for extra in (0.0, ol):
        im = Image.new('L', (wpx * SS, hpx * SS), 0)
        d = ImageDraw.Draw(im)
        r = (pen / 2 + extra) * SS
        for s in strokes:
            pts = []
            for (x, y) in points(s):
                py = pad + pen / 2 + y * unit
                px = pad + pen / 2 + x * unit + SLANT * (pad + cap - py)
                pts.append((px * SS, py * SS))
            for a, b in zip(pts, pts[1:]):
                d.line([a, b], fill=255, width=int(r * 2))
            for (px, py) in pts:
                d.ellipse([px - r, py - r, px + r, py + r], fill=255)
        planes.append(im.resize((wpx, hpx), Image.LANCZOS))
    box = planes[1].getbbox()
    planes = [p.crop(box) for p in planes]
    left = pad                            # where the letter's own box starts
    adv = int(round(w * unit + pen + cap * 0.13))
    return planes, box[0] - left, box[1] - pad, adv

out = ['/* Generated by tools/gen_font.py (the game\'s own lettering). Do not edit. */',
       'typedef struct { int off; unsigned char w, h; signed char x, y; unsigned char adv; } Glyph;',
       '#define FONT_FIRST %d' % FIRST, '#define FONT_LAST %d' % LAST]
for name, cap in (('big', 72), ('small', 22)):
    fill, line, table = [], [], []
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        if ch not in G:
            table.append((len(fill), 0, 0, 0, 0, int(cap * 0.42)))
            continue
        (a, b), x, y, adv = glyph(ch, cap)
        table.append((len(fill), a.width, a.height, x, y, adv))
        fill.extend(a.tobytes())
        line.extend(b.tobytes())
    out.append('#define FONT_%s_CAP %d' % (name.upper(), cap))
    out.append('static const Glyph font_%s[] = {' % name)
    out += ['  {%d,%d,%d,%d,%d,%d},' % t for t in table]
    out.append('};')
    for plane, data in (('px', fill), ('ol', line)):
        out.append('static const unsigned char font_%s_%s[] = {' % (name, plane))
        out += [','.join(map(str, data[i:i + 32])) + ',' for i in range(0, len(data), 32)]
        out.append('};')
open(OUT, 'w').write('\n'.join(out) + '\n')
