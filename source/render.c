#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render.h"
#include "font_data.h"
#include "name_data.h"

static void fill_rect(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c)
{
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        x = x0;
        if (x < x1 && ((uintptr_t)(row + x) & 4)) row[x++] = c;
        {   /* two dots at a time: the console's main core is slow */
            typedef uint64_t __attribute__((may_alias)) pair_t;
            uint64_t cc = ((uint64_t)c << 32) | c;
            for (; x + 8 <= x1; x += 8) {
                pair_t *p = (pair_t *)(row + x);
                p[0] = cc; p[1] = cc; p[2] = cc; p[3] = cc;
            }
        }
        for (; x < x1; x++) row[x] = c;
    }
}

static void blend(uint32_t *d, uint32_t c, int a)
{
    uint32_t o = *d;
    *d = ((((o & 0x00FF00FFu) * (256 - a) + (c & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) |
         ((((o & 0x0000FF00u) * (256 - a) + (c & 0x0000FF00u) * a) >> 8) & 0x0000FF00u);
}

/* One row from x0 to x1 with part-covered dots at both ends. */
static void span(const Surface *s, int y, float x0, float x1, uint32_t c)
{
    int a = (int)x0, b = (int)x1;
    uint32_t *row;
    if (x1 <= x0 || y < 0 || y >= s->h || x1 <= 0 || x0 >= s->w) return;
    row = s->px + (long)y * s->w;
    if (a == b) {
        if (a >= 0 && a < s->w) blend(row + a, c, (int)((x1 - x0) * 256));
        return;
    }
    if (x0 >= 0 && a < s->w) blend(row + a, c, (int)((a + 1 - x0) * 256));
    if (b >= 0 && b < s->w) blend(row + b, c, (int)((x1 - b) * 256));
    fill_rect(s, x0 < 0 ? 0 : a + 1, y, b, y + 1, c);
}

/* Filled circle, one span per row (cheap even when huge). */
static void disc(const Surface *s, float cx, float cy, float r, uint32_t c)
{
    int y, y0 = (int)(cy - r), y1 = (int)(cy + r) + 1;
    if (y0 < 0) y0 = 0;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        float dy = y + 0.5f - cy, q = r * r - dy * dy, half;
        if (q <= 0) continue;
        half = sqrtf(q);
        span(s, y, cx - half, cx + half, c);
    }
}

/* Thick line with round ends. */
static void capsule(const Surface *s, Vec a, Vec b, float r, uint32_t c)
{
    float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    int x0 = (int)(fminf(a.x, b.x) - r), x1 = (int)(fmaxf(a.x, b.x) + r) + 1;
    int y0 = (int)(fminf(a.y, b.y) - r), y1 = (int)(fmaxf(a.y, b.y) + r) + 1;
    int x, y;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        int from = x0, to = x1;
        if (fabsf(dy) > 1.0f) {
            float mid = a.x + dx * (y + 0.5f - a.y) / dy;
            float reach = r * sqrtf(len2) / fabsf(dy) + 2.0f;
            if (mid - reach > from) from = (int)(mid - reach);
            if (mid + reach < to) to = (int)(mid + reach) + 1;
        }
        for (x = from; x < to; x++) {
            float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
            float t = len2 > 0 ? (px * dx + py * dy) / len2 : 0, ex, ey;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            ex = px - dx * t; ey = py - dy * t;
            ex = ex * ex + ey * ey;
            ey = r - 0.5f;
            if (ex <= ey * ey) row[x] = c;
            else if (ex < (r + 0.5f) * (r + 0.5f))
                blend(row + x, c, (int)((r + 0.5f - sqrtf(ex)) * 256));
        }
    }
}

/* Blend towards c (add = 0) or add light (add = 1); a is 0..256. */
static void soft_disc(const Surface *s, float cx, float cy, float rad,
                      uint32_t c, int a, int add)
{
    int x, y, y0 = (int)(cy - rad), y1 = (int)(cy + rad) + 1;
    uint32_t crb = c & 0x00FF00FFu, cg = c & 0x0000FF00u;
    if (a <= 0 || rad <= 0.5f) return;
    if (a > 256) a = 256;
    if (add) {                          /* pre-scale the light */
        crb = ((crb * a) >> 8) & 0x00FF00FFu;
        cg = ((cg * a) >> 8) & 0x0000FF00u;
    }
    if (y0 < 0) y0 = 0;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        float dy = y + 0.5f - cy, q = rad * rad - dy * dy, half;
        int x0, x1;
        uint32_t *row = s->px + (long)y * s->w;
        if (q <= 0) continue;
        half = sqrtf(q);
        x0 = (int)(cx - half + 0.5f); x1 = (int)(cx + half + 0.5f);
        if (x0 < 0) x0 = 0;
        if (x1 > s->w) x1 = s->w;
        for (x = x0; x < x1; x++) {
            uint32_t d = row[x], rb, gg;
            if (add) {
                rb = (d & 0x00FF00FFu) + crb;
                gg = (d & 0x0000FF00u) + cg;
                if (rb & 0x01000000u) rb |= 0x00FF0000u;
                if (rb & 0x00000100u) rb |= 0x000000FFu;
                if (gg & 0x00010000u) gg = 0x0000FF00u;
            } else {
                rb = ((d & 0x00FF00FFu) * (256 - a) + crb * a) >> 8;
                gg = ((d & 0x0000FF00u) * (256 - a) + cg * a) >> 8;
            }
            row[x] = (rb & 0x00FF00FFu) | (gg & 0x0000FF00u);
        }
    }
}

/* Smooth lettering from the pre-drawn font atlas. px keeps the old meaning:
   the capitals are about 8*px tall. */
static int str_width(const char *str, int cap)
{
    int small = cap <= 30, w = 0;
    const Glyph *f = small ? font_small : font_big;
    float k = (float)cap / (small ? FONT_SMALL_CAP : FONT_BIG_CAP);
    for (; *str; str++)
        if (*str >= FONT_FIRST && *str <= FONT_LAST)
            w += f[*str - FONT_FIRST].adv;
    return (int)(w * k);
}

/* grad: letters shade from the colour at the top to a deeper one below. */
static void glyphs(const Surface *s, float x, int y, int cap, const char *str,
                   uint32_t c, int grad, int outline)
{
    int small = cap <= 30;
    const Glyph *f = small ? font_small : font_big;
    const unsigned char *px = outline ? (small ? font_small_ol : font_big_ol)
                                      : (small ? font_small_px : font_big_px);
    float k = (float)cap / (small ? FONT_SMALL_CAP : FONT_BIG_CAP), inv = 1.0f / k;

    for (; *str; str++) {
        const Glyph *g;
        int gx, gy, w, h, i, j;
        if (*str < FONT_FIRST || *str > FONT_LAST) continue;
        g = &f[*str - FONT_FIRST];
        gx = (int)(x + g->x * k + 0.5f);
        gy = y + (int)floorf(g->y * k + 0.5f);
        w = (int)(g->w * k + 0.999f); h = (int)(g->h * k + 0.999f);
        x += g->adv * k;
        for (j = 0; j < h; j++) {
            float v = (j + 0.5f) * inv - 0.5f;
            int v0 = (int)floorf(v), v1, fv, shade = 256;
            uint32_t *row, col = c;
            const unsigned char *r0, *r1;
            if (gy + j < 0 || gy + j >= s->h) continue;
            fv = (int)((v - v0) * 256);
            v1 = v0 + 1 < g->h ? v0 + 1 : g->h - 1;
            if (v0 < 0) v0 = 0;
            r0 = px + g->off + v0 * g->w;
            r1 = px + g->off + v1 * g->w;
            if (grad && j > h / 2) shade = 214;       /* two-tone, like a toy */
            if (shade != 256)
                col = ((((c & 0x00FF00FFu) * shade) >> 8) & 0x00FF00FFu) |
                      ((((c & 0x0000FF00u) * shade) >> 8) & 0x0000FF00u);
            row = s->px + (long)(gy + j) * s->w;
            {   /* step across the glyph in 16.16: no float maths per pixel */
                int du = (int)(inv * 65536), at = (int)((0.5f * inv - 0.5f) * 65536);
                for (i = 0; i < w; i++, at += du) {
                    int u0 = at >> 16, u1, fu, a;
                    uint32_t d;
                    if (gx + i < 0 || gx + i >= s->w) continue;
                    fu = (at >> 8) & 255;
                    u1 = u0 + 1 < g->w ? u0 + 1 : g->w - 1;
                    if (u0 < 0) u0 = 0;
                    if (u0 >= g->w) continue;
                    if (!(r0[u0] | r0[u1] | r1[u0] | r1[u1])) continue;
                    a = ((r0[u0] * (256 - fu) + r0[u1] * fu) * (256 - fv) +
                         (r1[u0] * (256 - fu) + r1[u1] * fu) * fv) >> 16;
                if (a < 8) continue;
                if (a > 247) { row[gx + i] = col; continue; }
                d = row[gx + i];
                row[gx + i] =
                    ((((d & 0x00FF00FFu) * (255 - a) + (col & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) |
                    ((((d & 0x0000FF00u) * (255 - a) + (col & 0x0000FF00u) * a) >> 8) & 0x0000FF00u);
            }
            }
        }
    }
}

static void text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c);

static Vec to_screen(const Surface *s, const Camera *c, float x, float y)
{
    Vec v;
    v.x = (x - c->x) * c->zoom + s->w * 0.5f;
    v.y = (y - c->y) * c->zoom + s->h * 0.5f;
    return v;
}

static void world_rect(const Surface *s, const Camera *c,
                       float x, float y, float w, float h, uint32_t col)
{
    Vec a = to_screen(s, c, x, y), b = to_screen(s, c, x + w, y + h);
    fill_rect(s, (int)a.x, (int)a.y, (int)b.x, (int)b.y, col);
}

static void world_disc(const Surface *s, const Camera *c,
                       float x, float y, float r, uint32_t col)
{
    Vec v = to_screen(s, c, x, y);
    disc(s, v.x, v.y, r * c->zoom, col);
}

/* Filled convex quad, one span per row: far cheaper than thick lines. */
static void fill_quad(const Surface *s, const Vec v[4], uint32_t c)
{
    float top = v[0].y, bot = v[0].y;
    int i, y, y1;
    for (i = 1; i < 4; i++) {
        top = fminf(top, v[i].y);
        bot = fmaxf(bot, v[i].y);
    }
    y = (int)(top + 0.5f); y1 = (int)(bot + 0.5f);
    if (y < 0) y = 0;
    if (y1 > s->h) y1 = s->h;
    for (; y < y1; y++) {
        float fy = y + 0.5f, x0 = 1e9f, x1 = -1e9f;
        for (i = 0; i < 4; i++) {
            Vec a = v[i], b = v[(i + 1) & 3];
            float x;
            if ((fy < a.y) == (fy < b.y)) continue;
            x = a.x + (b.x - a.x) * (fy - a.y) / (b.y - a.y);
            x0 = fminf(x0, x);
            x1 = fmaxf(x1, x);
        }
        if (x1 > x0)
            fill_rect(s, (int)(x0 + 0.5f), y, (int)(x1 + 0.5f), y + 1, c);
    }
}

/* A glowing shock ring: additive light in a band, smooth both sides. */
static void ring_band(const Surface *s, float cx, float cy, float r, float w, uint32_t c, int a)
{
    float outer = r + w, inner = r - w;
    int x, y, y0 = (int)(cy - outer), y1 = (int)(cy + outer) + 1;
    if (a <= 0 || r <= 1) return;
    if (y0 < 0) y0 = 0;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        float dy = y + 0.5f - cy, qo = outer * outer - dy * dy, qi, ho, hi;
        uint32_t *row = s->px + (long)y * s->w;
        int side;
        if (qo <= 0) continue;
        ho = sqrtf(qo);
        qi = inner > 0 ? inner * inner - dy * dy : 0;
        hi = qi > 0 ? sqrtf(qi) : 0;
        for (side = 0; side < 2; side++) {
            int from = (int)(side ? cx + hi : cx - ho), to = (int)(side ? cx + ho : cx - hi);
            if (from < 0) from = 0;
            if (to > s->w) to = s->w;
            for (x = from; x < to; x++) {
                float dx = x + 0.5f - cx, d = fabsf(sqrtf(dx * dx + dy * dy) - r) / w;
                uint32_t o, rr, gg, bb;
                int lit;
                if (d >= 1) continue;
                lit = (int)(a * (1 - d * d));
                o = row[x];
                rr = ((o >> 16) & 255) + ((((c >> 16) & 255) * lit) >> 8);
                gg = ((o >> 8) & 255) + ((((c >> 8) & 255) * lit) >> 8);
                bb = (o & 255) + (((c & 255) * lit) >> 8);
                row[x] = ((rr > 255 ? 255 : rr) << 16) | ((gg > 255 ? 255 : gg) << 8) |
                         (bb > 255 ? 255 : bb);
            }
        }
    }
}

/* A rotated box: centre, rotation (cos, sin) and half sizes. */
static void world_square(const Surface *s, const Camera *c, float x, float y,
                         float ca, float sa, float hw, float hh, uint32_t col)
{
    static const float K[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    Vec v[4];
    int i;
    for (i = 0; i < 4; i++) {
        float u = K[i][0] * hw, w = K[i][1] * hh;
        v[i] = to_screen(s, c, x + u * ca - w * sa, y + u * sa + w * ca);
    }
    fill_quad(s, v, col);
}

static void glow(const Surface *s, const Camera *c, float x, float y,
                 float r, uint32_t col, int a)
{
    Vec v = to_screen(s, c, x, y);
    soft_disc(s, v.x, v.y, r * c->zoom, col, a / 2, 1);
    soft_disc(s, v.x, v.y, r * c->zoom * 0.55f, col, a / 2, 1);
}

static void world_line(const Surface *s, const Camera *c, float x0, float y0,
                       float x1, float y1, float r, uint32_t col)
{
    capsule(s, to_screen(s, c, x0, y0), to_screen(s, c, x1, y1), r * c->zoom, col);
}

/* Weapons are dark silhouettes, drawn as smooth polygons at the screen's own
   resolution. Points are (along the aim, below the barrel) from the grip. */
typedef struct { uint32_t col; int n; float p[36]; } Shape;

#define INK    0x000B0B12u
#define RIMC   0x00687090u
#define SHINE  0x003C4058u

/* Any polygon, concave too: four passes per pixel row, exact across. */
static void smooth_poly(const Surface *s, const Vec *v, int n, uint32_t col)
{
    static float cover[2048];
    float top = v[0].y, bot = v[0].y, left = v[0].x, right = v[0].x;
    int i, x, y, k, x0, x1;

    for (i = 1; i < n; i++) {
        top = fminf(top, v[i].y);  bot = fmaxf(bot, v[i].y);
        left = fminf(left, v[i].x); right = fmaxf(right, v[i].x);
    }
    x0 = left < 0 ? 0 : (int)left;
    x1 = right + 1 > s->w ? s->w : (int)right + 1;
    if (x1 > x0 + 2047) x1 = x0 + 2047;
    if (x1 <= x0) return;
    for (y = top < 0 ? 0 : (int)top; y <= (int)bot && y < s->h; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        for (x = x0; x < x1; x++) cover[x - x0] = 0;
        for (k = 0; k < 4; k++) {
            float yy = y + 0.125f + 0.25f * k, hit[20], t;
            int m = 0, j;
            for (i = 0, j = n - 1; i < n; j = i++)
                if ((v[i].y > yy) != (v[j].y > yy)) {
                    t = v[i].x + (v[j].x - v[i].x) * (yy - v[i].y) / (v[j].y - v[i].y);
                    for (x = m++; x > 0 && hit[x - 1] > t; x--) hit[x] = hit[x - 1];
                    hit[x] = t;
                }
            for (i = 0; i + 1 < m; i += 2) {
                float a = fmaxf(hit[i], (float)x0), b = fminf(hit[i + 1], (float)x1);
                int ia = (int)a, ib = (int)b;
                if (b <= a) continue;
                if (ia == ib) { cover[ia - x0] += (b - a) * 0.25f; continue; }
                cover[ia - x0] += (ia + 1 - a) * 0.25f;
                for (x = ia + 1; x < ib; x++) cover[x - x0] += 0.25f;
                if (ib < x1) cover[ib - x0] += (b - ib) * 0.25f;
            }
        }
        for (x = x0; x < x1; x++) {
            float c = cover[x - x0];
            if (c > 0.996f) row[x] = col;
            else if (c > 0.004f) blend(row + x, col, (int)(c * 256));
        }
    }
}

static void draw_shapes(const Surface *s, const Camera *c, const Shape *sh, int count,
                        float x, float y, float ax, float ay)
{
    float nx = -ay, ny = ax;
    int i, k, pass;
    if (ax < 0) { nx = -nx; ny = -ny; }
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < count; i++) {
            Vec v[18] = { { 0, 0 } };
            for (k = 0; k < sh[i].n; k++) {
                float u = sh[i].p[k * 2], w = sh[i].p[k * 2 + 1];
                v[k] = to_screen(s, c, x + ax * u + nx * w, y + ay * u + ny * w);
            }
            if (pass) smooth_poly(s, v, sh[i].n, sh[i].col);
            else if (sh[i].col != SHINE)        /* a thin pale edge for dark stages */
                for (k = 0; k < sh[i].n; k++)
                    capsule(s, v[k], v[(k + 1) % sh[i].n], 1.1f * c->zoom, RIMC);
        }
}

/* (x,y) is the grip; (ax,ay) is where the barrel points. */
static void draw_gun(const Surface *s, const Camera *c, int type,
                     float x, float y, float ax, float ay)
{
    static const Shape PISTOL[] = {
        { INK, 9, { -9,-13, -6,-15, 31,-15, 34,-13, 34,-4, 14,-3, 12,0, -7,0, -9,-4 } },
        { INK, 6, { -7,-1, 5,-1, 0,17, -1,18, -11,18, -12,16 } },
        { INK, 10, { 4,-1, 15,-2, 15,5, 12,8, 5,8, 2,6, 5,5, 11,5, 12,1, 4,2 } },
        { INK, 4, { 27,-18, 31,-18, 31,-14, 27,-14 } },
        { INK, 4, { -7,-17, -3,-17, -3,-14, -7,-14 } },
        { SHINE, 4, { 9,-12, 32,-12, 32,-10.8, 9,-10.8 } },
        { SHINE, 4, { -5,-12, -3,-12, -3,-5, -5,-5 } },
        { SHINE, 4, { -1,-12, 1,-12, 1,-5, -1,-5 } },
    };
    static const Shape SMG[] = {
        { INK, 7, { -40,-9, -37,-11, -14,-12, -14,-3, -24,-1, -37,7, -40,6 } },
        { INK, 6, { -15,-14, 18,-14, 20,-12, 20,-2, -13,-2, -15,-4 } },
        { INK, 4, { 20,-13, 38,-12, 38,-5, 20,-3 } },
        { INK, 4, { 38,-10, 56,-10, 56,-7, 38,-7 } },
        { INK, 4, { 50,-16, 53,-16, 53,-9, 50,-9 } },
        { INK, 4, { 55,-11, 61,-11, 61,-6, 55,-6 } },
        { INK, 4, { 21,-16, 37,-16, 37,-13, 21,-13 } },
        { INK, 4, { -9,-17, -4,-17, -4,-13, -9,-13 } },
        { INK, 8, { 7,-3, 17,-3, 19,7, 24,15, 29,19, 23,23, 16,18, 11,9 } },
        { INK, 4, { -10,-3, -2,-3, -7,13, -15,11 } },
        { INK, 8, { -3,-2, 7,-2, 6,4, -1,5, -1,3, 4,2, 5,0, -3,0 } },
        { SHINE, 4, { -12,-11, 16,-11, 16,-9.8, -12,-9.8 } },
        { SHINE, 4, { 22,-10.5, 36,-10.5, 36,-9.3, 22,-9.3 } },
    };
    static const Shape SHOTGUN[] = {
        { INK, 8, { -38,-3, -22,-10, -8,-12, -6,-2, -14,-1, -19,2, -35,11, -39,8 } },
        { INK, 5, { -9,-13, 14,-13, 16,-11, 16,-1, -9,-1 } },
        { INK, 4, { 16,-12, 66,-12, 66,-8, 16,-8 } },
        { INK, 4, { 16,-6, 54,-6, 54,-2, 16,-2 } },
        { INK, 8, { 23,-8, 43,-8, 45,-6, 45,1, 42,3, 24,3, 21,0, 21,-6 } },
        { INK, 4, { 61,-15, 64,-15, 64,-11, 61,-11 } },
        { INK, 4, { 50,-8, 54,-8, 54,-5, 50,-5 } },
        { INK, 8, { -6,-2, 5,-2, 4,5, -2,6, -2,4, 2,3, 3,0, -6,0 } },
        { SHINE, 4, { 27,-2, 28.5,-2, 28.5,3, 27,3 } },
        { SHINE, 4, { 33,-2, 34.5,-2, 34.5,3, 33,3 } },
        { SHINE, 4, { 39,-2, 40.5,-2, 40.5,3, 39,3 } },
        { SHINE, 4, { -6,-10, 13,-10, 13,-8.8, -6,-8.8 } },
    };
    static const Shape SNIPER[] = {
        { INK, 12, { -44,-10, -20,-12, -12,-13, 26,-12, 28,-10, 28,-3, 2,-2, -6,1, -18,-1, -30,4, -41,10, -45,7 } },
        { INK, 4, { 28,-10, 74,-10, 74,-6, 28,-6 } },
        { INK, 4, { 72,-12, 82,-12, 82,-4, 72,-4 } },
        { INK, 4, { -12,-24, 24,-24, 24,-19, -12,-19 } },
        { INK, 4, { -20,-26, -12,-24, -12,-19, -20,-17 } },
        { INK, 4, { 24,-24, 33,-27, 33,-16, 24,-19 } },
        { INK, 4, { -6,-19, -2,-19, -2,-12, -6,-12 } },
        { INK, 4, { 14,-19, 18,-19, 18,-12, 14,-12 } },
        { INK, 4, { 10,-3, 19,-3, 19,9, 10,9 } },
        { INK, 4, { -11,-3, -3,-3, -8,12, -16,10 } },
        { INK, 8, { -4,-2, 8,-2, 7,4, 0,5, 0,3, 5,2, 6,0, -4,0 } },
        { SHINE, 4, { -10,-23, 21,-23, 21,-21.8, -10,-21.8 } },
        { SHINE, 4, { 30,-9, 70,-9, 70,-8, 30,-8 } },
    };
    static const Shape ROCKET[] = {
        { INK, 8, { -50,-23, -42,-23, -38,-20, 52,-20, 52,-5, -38,-5, -42,-2, -50,-2 } },
        { INK, 4, { 50,-22, 56,-22, 56,-3, 50,-3 } },
        { 0x00D82C34u, 6, { 56,-21, 62,-20, 66,-15, 66,-10, 62,-5, 56,-4 } },
        { INK, 4, { 0,-27, 14,-27, 14,-20, 0,-20 } },
        { INK, 4, { 4,-31, 10,-31, 10,-27, 4,-27 } },
        { INK, 4, { -6,-6, 2,-6, -2,11, -10,9 } },
        { INK, 4, { 18,-6, 25,-6, 22,9, 16,8 } },
        { SHINE, 4, { -36,-17, 48,-17, 48,-15.6, -36,-15.6 } },
        { SHINE, 4, { -24,-20, -21,-20, -21,-5, -24,-5 } },
        { SHINE, 4, { 30,-20, 33,-20, 33,-5, 30,-5 } },
    };
    static const Shape GRENADE[] = {
        { INK, 6, { -34,-10, -14,-13, -12,-3, -20,-1, -32,7, -35,4 } },
        { INK, 4, { -14,-17, 6,-17, 6,-1, -14,-1 } },
        { INK, 8, { 6,-19, 28,-19, 32,-15, 32,3, 28,7, 6,7, 3,3, 3,-15 } },
        { INK, 4, { 32,-15, 52,-15, 52,-6, 32,-6 } },
        { INK, 4, { 50,-17, 57,-17, 57,-4, 50,-4 } },
        { INK, 4, { -4,-21, 20,-21, 20,-18, -4,-18 } },
        { INK, 4, { -10,-2, -2,-2, -7,13, -15,11 } },
        { INK, 4, { 34,-6, 41,-6, 39,8, 33,7 } },
        { SHINE, 4, { 8,-13, 30,-13, 30,-11.4, 8,-11.4 } },
        { SHINE, 4, { 8,-7, 30,-7, 30,-5.4, 8,-5.4 } },
        { SHINE, 4, { 8,-1, 30,-1, 30,0.6, 8,0.6 } },
        { 0x00D82C34u, 4, { 54,-13, 58,-13, 58,-8, 54,-8 } },
    };
    static const Shape MINIGUN[] = {
        { INK, 8, { -24,-18, -18,-22, 10,-22, 14,-18, 14,8, 10,11, -18,11, -24,7 } },
        { INK, 4, { 14,-16, 62,-16, 62,4, 14,4 } },
        { 0x00F0D838u, 5, { 19,-16, 27,-16, 21,4, 14,4, 14,0 } },
        { 0x00F0D838u, 4, { 35,-16, 43,-16, 37,4, 29,4 } },
        { 0x00F0D838u, 4, { 51,-16, 59,-16, 53,4, 45,4 } },
        { INK, 4, { 62,-18, 69,-18, 69,6, 62,6 } },
        { INK, 4, { -12,-28, 2,-28, 2,-22, -12,-22 } },
        { INK, 4, { -18,10, -10,10, -13,23, -21,21 } },
        { SHINE, 4, { -19,-17, 9,-17, 9,-15.4, -19,-15.4 } },
    };
    static const Shape LASER[] = {
        { INK, 9, { -12,-14, -8,-17, 22,-17, 30,-13, 40,-12, 40,-5, 24,-4, 20,0, -12,-1 } },
        { INK, 4, { -8,-2, 3,-2, -2,15, -12,14 } },
        { INK, 4, { 38,-15, 44,-15, 44,-2, 38,-2 } },
        { 0x00FF9020u, 4, { -4,-13, 14,-13, 14,-10, -4,-10 } },
        { 0x00FF9020u, 4, { -4,-8, 10,-8, 10,-5.5, -4,-5.5 } },
        { 0x00FFE070u, 4, { 40,-11, 45,-11, 45,-6, 40,-6 } },
    };
    static const Shape BOUNCE[] = {
        { INK, 5, { -30,-7, -16,-12, -14,-2, -27,6, -31,3 } },
        { INK, 8, { -16,-15, -6,-22, 16,-22, 24,-15, 24,-2, 16,5, -6,5, -16,-2 } },
        { INK, 4, { 24,-15, 44,-15, 44,-2, 24,-2 } },
        { INK, 4, { 30,-18, 35,-18, 35,1, 30,1 } },
        { INK, 4, { 40,-19, 47,-19, 47,2, 40,2 } },
        { INK, 4, { -11,3, -3,4, -8,17, -16,15 } },
        { 0x00FF6A18u, 8, { -4,-16, 9,-16, 14,-11, 14,-5, 9,0, -4,0, -9,-5, -9,-11 } },
        { 0x00FFD050u, 8, { -1,-12, 6,-12, 9,-9, 9,-7, 6,-4, -1,-4, -4,-7, -4,-9 } },
    };
    static const Shape SWORD[] = {
        { 0x00E4ECF8u, 8, { 10,-5, 58,-7, 72,-9, 80,-10, 76,-3, 66,3, 52,5, 10,5 } },
        { 0x00A8B4C8u, 4, { 12,-0.8, 62,-0.8, 62,0.8, 12,0.8 } },
        { INK, 4, { 4,-11, 10,-11, 10,11, 4,11 } },
        { INK, 5, { -14,-4, 4,-4, 4,4, -14,4, -18,0 } },
    };
    static const Shape SPEAR[] = {
        { INK, 4, { -48,-2.6, 62,-2.6, 62,2.6, -48,2.6 } },
        { INK, 5, { 60,-4, 68,-10, 90,0, 68,10, 60,4 } },
        { INK, 4, { 56,-5, 61,-5, 61,5, 56,5 } },
        { SHINE, 4, { 70,-1, 84,-1, 84,0.4, 70,0.4 } },
    };
    static const Shape HAMMER[] = {
        { INK, 4, { -18,-3, 50,-3, 50,3, -18,3 } },
        { INK, 8, { 46,-19, 50,-23, 68,-23, 72,-19, 72,19, 68,23, 50,23, 46,19 } },
        { SHINE, 4, { 52,-19, 55,-19, 55,19, 52,19 } },
        { SHINE, 4, { 63,-19, 66,-19, 66,19, 63,19 } },
        { SHINE, 4, { -14,-1.5, 6,-1.5, 6,0, -14,0 } },
    };
    static const Shape CRATEGUN[] = {
        { INK, 8, { -18,-14, -12,-18, 24,-19, 28,-16, 28,4, 24,7, -12,5, -18,1 } },
        { INK, 6, { 28,-20, 42,-25, 45,-22, 45,10, 42,13, 28,8 } },
        { INK, 4, { -6,4, 2,4, -2,18, -10,16 } },
        { SHINE, 4, { -12,-13, 22,-13, 22,-11.4, -12,-11.4 } },
    };
    static const Shape REVOLVER[] = {
        { INK, 6, { -6,-13, 2,-15, 16,-15, 16,-3, -2,-2, -8,-7 } },
        { INK, 4, { 16,-13, 36,-13, 36,-8, 16,-8 } },
        { INK, 4, { 16,-8, 30,-8, 30,-5, 16,-5 } },
        { INK, 4, { 32,-16, 35,-16, 35,-13, 32,-13 } },
        { INK, 6, { -7,-6, 3,-3, 0,6, -5,14, -13,13, -11,3 } },
        { INK, 3, { -8,-14, -3,-18, -1,-14 } },
        { INK, 9, { 2,-3, 13,-3, 12,4, 6,6, 2,3, 5,3, 9,2, 10,0, 2,0 } },
        { SHINE, 4, { 2,-12.5, 14,-12.5, 14,-11, 2,-11 } },
        { SHINE, 4, { 2,-8, 14,-8, 14,-6.5, 2,-6.5 } },
    };
    static const Shape M4[] = {
        { INK, 8, { -42,-11, -26,-12, -25,-9, -14,-10, -14,-4, -28,-3, -38,4, -42,3 } },
        { INK, 4, { -15,-14, 20,-14, 20,-3, -15,-3 } },
        { INK, 4, { -10,-21, 12,-21, 12,-18, -10,-18 } },
        { INK, 4, { -8,-19, -4,-19, -4,-13, -8,-13 } },
        { INK, 4, { 6,-19, 10,-19, 10,-13, 6,-13 } },
        { INK, 4, { 20,-13, 46,-13, 46,-4, 20,-4 } },
        { INK, 4, { 46,-10, 64,-10, 64,-7, 46,-7 } },
        { INK, 4, { 44,-12, 48,-20, 52,-20, 52,-9 } },
        { INK, 4, { 62,-11.5, 68,-11.5, 68,-5.5, 62,-5.5 } },
        { INK, 4, { 5,-4, 15,-4, 18,16, 9,18 } },
        { INK, 4, { -10,-4, -2,-4, -7,12, -15,10 } },
        { SHINE, 4, { 24,-11, 27,-11, 27,-6, 24,-6 } },
        { SHINE, 4, { 30,-11, 33,-11, 33,-6, 30,-6 } },
        { SHINE, 4, { 36,-11, 39,-11, 39,-6, 36,-6 } },
        { SHINE, 4, { -12,-11, 16,-11, 16,-9.6, -12,-9.6 } },
    };
    static const Shape RIFLE[] = {
        { INK, 10, { -46,-4, -28,-9, -12,-10, 8,-11, 8,-4, -8,-3, -14,1, -22,0, -43,10, -47,8 } },
        { INK, 4, { 6,-11, 44,-11, 44,-3, 6,-3 } },
        { INK, 4, { 44,-10, 76,-10, 76,-7, 44,-7 } },
        { INK, 4, { 70,-14, 73,-14, 73,-9, 70,-9 } },
        { INK, 4, { -4,-16, 6,-16, 6,-11, -4,-11 } },
        { INK, 4, { 1,-19, 4,-19, 4,-14, 1,-14 } },
        { INK, 4, { 24,-12.5, 28,-12.5, 28,-2, 24,-2 } },
        { INK, 4, { 40,-12, 43,-12, 43,-2, 40,-2 } },
        { INK, 8, { -4,-4, 7,-4, 6,3, 0,4, 0,2, 4,1, 5,-1, -4,-1 } },
        { SHINE, 4, { 10,-6, 42,-6, 42,-4.8, 10,-4.8 } },
        { SHINE, 4, { -30,-5, -12,-5, -12,-3.8, -30,-3.8 } },
    };
    static const Shape STICK[] = {
        { INK, 4, { -34,-3, 74,-3, 74,3, -34,3 } },
        { SHINE, 4, { -30,-1.6, 20,-1.6, 20,-0.4, -30,-0.4 } },
    };
    static const Shape CLUSTER[] = {
        { INK, 8, { -52,-22, -44,-22, -40,-19, 42,-19, 42,-4, -40,-4, -44,-1, -52,-1 } },
        { INK, 4, { 40,-22, 48,-22, 48,-1, 40,-1 } },
        { 0x00B8E838u, 6, { 48,-18, 55,-18, 58,-14, 58,-9, 55,-5, 48,-5 } },
        { 0x00F0F2F8u, 4, { 26,-19, 32,-30, 40,-30, 35,-19 } },
        { 0x00F0F2F8u, 4, { 26,-4, 32,7, 40,7, 35,-4 } },
        { INK, 4, { -8,-5, 0,-5, -4,11, -12,9 } },
        { INK, 4, { 14,-5, 21,-5, 18,9, 12,8 } },
        { SHINE, 4, { -34,-16, 36,-16, 36,-14.6, -34,-14.6 } },
    };
    static const Shape FLAMER[] = {
        { INK, 7, { -42,-6, -20,-12, -10,-12, -10,-2, -22,0, -38,8, -43,5 } },
        { INK, 4, { -12,-14, 22,-14, 22,-2, -12,-2 } },
        { INK, 10, { 22,-13, 40,-17, 54,-19, 58,-16, 46,-12, 46,-10, 58,-7, 52,-3, 38,-5, 22,-5 } },
        { INK, 4, { -6,-2, 2,-2, -2,13, -10,11 } },
        { INK, 4, { 10,-2, 17,-2, 20,8, 13,11 } },
        { INK, 4, { -6,-19, 14,-19, 14,-14, -6,-14 } },
        { 0x00FF9020u, 4, { 40,-13, 48,-13, 48,-9, 40,-9 } },
        { SHINE, 4, { -8,-11, 19,-11, 19,-9.6, -8,-9.6 } },
    };
    static const Shape CANNON[] = {
        { INK, 8, { -30,-24, -22,-29, 14,-29, 20,-22, 20,10, 12,16, -22,16, -30,9 } },
        { INK, 4, { 20,-19, 78,-19, 78,3, 20,3 } },
        { INK, 4, { 76,-22, 86,-22, 86,6, 76,6 } },
        { INK, 4, { -16,-37, 8,-37, 8,-29, -16,-29 } },
        { INK, 4, { -12,-40, -6,-40, -6,-35, -12,-35 } },
        { INK, 4, { -22,14, -12,14, -16,28, -26,26 } },
        { SHINE, 4, { -22,-22, 12,-22, 12,-20, -22,-20 } },
        { SHINE, 4, { 26,-15, 72,-15, 72,-13, 26,-13 } },
    };
    static const Shape PLASMA[] = {
        { 0x00206CC8u, 16, { -30,-14, -14,-19, 18,-19, 22,-14, 34,-14, 34,-18, 42,-18, 42,-2, 34,-2, 34,-6, 22,-6, 20,4, -2,5, -8,-1, -18,-2, -30,3 } },
        { 0x00206CC8u, 4, { -12,-24, 10,-24, 10,-18, -12,-18 } },
        { 0x00206CC8u, 4, { -12,-2, -4,-2, -9,13, -17,11 } },
        { 0x0070D8FFu, 4, { 2,-11, 14,-11, 14,1, 2,1 } },
        { 0x00D8F8FFu, 4, { 4,-9, 12,-9, 12,-1, 4,-1 } },
        { SHINE, 4, { -26,-11, -10,-11, -10,-9.4, -26,-9.4 } },
    };
    static const Shape SWARM[] = {
        { INK, 6, { -12,-11, -4,-13, 6,-13, 6,-1, -4,1, -12,-2 } },
        { INK, 6, { 6,-24, 44,-27, 46,-25, 46,9, 44,11, 6,8 } },
        { INK, 4, { -8,-2, 1,-1, -3,15, -12,13 } },
        { INK, 4, { 9,8, 17,8, 15,17, 8,16 } },
        { 0x00F4F8FFu, 4, { 12.6,-19, 15,-21.4, 17.4,-19, 15,-16.6 } },
        { 0x00F4F8FFu, 4, { 22.6,-19, 25,-21.4, 27.4,-19, 25,-16.6 } },
        { 0x00F4F8FFu, 4, { 32.6,-19, 35,-21.4, 37.4,-19, 35,-16.6 } },
        { 0x00F4F8FFu, 4, { 12.6,-9, 15,-11.4, 17.4,-9, 15,-6.6 } },
        { 0x00F4F8FFu, 4, { 22.6,-9, 25,-11.4, 27.4,-9, 25,-6.6 } },
        { 0x00F4F8FFu, 4, { 32.6,-9, 35,-11.4, 37.4,-9, 35,-6.6 } },
        { 0x00F4F8FFu, 4, { 12.6,1, 15,-1.4, 17.4,1, 15,3.4 } },
        { 0x00F4F8FFu, 4, { 22.6,1, 25,-1.4, 27.4,1, 25,3.4 } },
        { 0x00F4F8FFu, 4, { 32.6,1, 35,-1.4, 37.4,1, 35,3.4 } },
    };
    float nx = -ay, ny = ax;
    int i;
    if (ax < 0) { nx = -nx; ny = -ny; }
#define GUN(a) draw_shapes(s, c, a, (int)(sizeof(a) / sizeof(a[0])), x, y, ax, ay)
    switch (type) {
    case W_PISTOL: GUN(PISTOL); break;
    case W_SMG: GUN(SMG); break;
    case W_SHOTGUN: GUN(SHOTGUN); break;
    case W_SNIPER: GUN(SNIPER); break;
    case W_ROCKET: GUN(ROCKET); break;
    case W_GRENADE: GUN(GRENADE); break;
    case W_MINIGUN: GUN(MINIGUN); break;
    case W_LASER: GUN(LASER); break;
    case W_BOUNCE: GUN(BOUNCE); break;
    case W_SWORD: GUN(SWORD); break;
    case W_SPEAR: GUN(SPEAR); break;
    case W_HAMMER: GUN(HAMMER); break;
    case W_REVOLVER: GUN(REVOLVER); break;
    case W_M4: GUN(M4); break;
    case W_RIFLE: GUN(RIFLE); break;
    case W_STICK: GUN(STICK); break;
    case W_CLUSTER: GUN(CLUSTER); break;
    case W_FLAMER: GUN(FLAMER); break;
    case W_CANNON: GUN(CANNON); break;
    case W_DRAGON:                                  /* the prize: a golden maw */
        GUN(CANNON);
        for (i = 0; i < 6; i++)
            world_disc(s, c, x + ax * (i * 10 - 16) - nx * 9, y + ay * (i * 10 - 16) - ny * 9,
                       6.5f - i * 0.4f, 0x00FFC830u);
        world_disc(s, c, x + ax * 66, y + ay * 66 - 7, 9.0f, 0x00FF5020u);
        world_disc(s, c, x + ax * 66, y + ay * 66 - 7, 4.5f, 0x00FFE070u);
        break;
    case W_PLASMA: GUN(PLASMA); break;
    case W_SWARM: GUN(SWARM); break;
    case W_BIGSNAKE:
        GUN(CRATEGUN);
        world_disc(s, c, x + ax * 36 + nx * -7, y + ay * 36 + ny * -7, 8.0f, 0x009BD24Au);
        world_disc(s, c, x + ax * 39 + nx * -10, y + ay * 39 + ny * -10, 2.2f, 0x00FF3040u);
        break;
    case W_HOLE:
        world_disc(s, c, x + ax * 9, y + ay * 9 - 4, 13.0f, 0x00B070FFu);
        world_disc(s, c, x + ax * 9, y + ay * 9 - 4, 10.0f, 0x00080A12u);
        world_disc(s, c, x + ax * 9 - 3, y + ay * 9 - 7, 2.0f, 0x00E8D0FFu);
        break;
    default: {                                      /* a very angry black hose */
        float nx = -ay, ny = ax;
        if (ax < 0) { nx = -nx; ny = -ny; }
        for (i = 0; i < 6; i++) {
            float u = i * 6.0f, w = -3 - sinf(i * 1.4f) * 3;
            world_disc(s, c, x + ax * u + nx * w, y + ay * u + ny * w, 5.5f + i * 0.5f, 0x00C4CCDCu);
        }
        for (i = 0; i < 6; i++) {
            float u = i * 6.0f, w = -3 - sinf(i * 1.4f) * 3;
            world_disc(s, c, x + ax * u + nx * w, y + ay * u + ny * w, 3.8f + i * 0.5f, 0x00080A12u);
        }
        world_disc(s, c, x + ax * 31 - nx * 5, y + ay * 31 - ny * 5, 2.0f, 0x009BD24Au);
        break;
    }
    }
#undef GUN
}

static float stage_x;

static void triangle(const Surface *s, const Camera *c, float ax, float ay,
                     float bx, float by, float tx, float ty, uint32_t col);


/* A tongue of yellow fire with a warm halo at the barrel's end. */
static void muzzle_flash(const Surface *s, const Camera *c, const Player *pl,
                         float gx, float gy, float ax, float ay)
{
    int w = pl->weapon;
    float len = (w == W_PISTOL ? 34 : w == W_SMG ? 61 : w == W_SNIPER ? 82 :
                 w == W_SHOTGUN ? 66 : w == W_MINIGUN ? 69 : w == W_LASER ? 45 :
                 w == W_REVOLVER ? 36 : w == W_M4 ? 68 : w == W_RIFLE ? 76 :
                 w == W_CANNON ? 86 : w == W_SWARM ? 46 : 56) * PS;
    float nx = -ay, ny = ax, k, mx, my;
    Vec v[4], o;
    int i;
    if (w != W_PISTOL && w != W_SMG && w != W_SNIPER && w != W_MINIGUN && w != W_SHOTGUN &&
        w != W_REVOLVER && w != W_M4 && w != W_RIFLE && w != W_CANNON && w != W_SWARM)
        return;
    if (ax < 0) { nx = -nx; ny = -ny; }
    mx = gx + ax * len - nx * 4; my = gy + ay * len - ny * 4;
    k = (w == W_CANNON ? 2.6f : w == W_SNIPER || w == W_SHOTGUN || w == W_RIFLE ? 1.5f :
         w == W_PISTOL ? 0.85f : 1.1f) *
        (0.8f + 0.1f * pl->flash_t);
    o = to_screen(s, c, mx + ax * 12 * k, my + ay * 12 * k);
    soft_disc(s, o.x, o.y, 30 * k * c->zoom, 0x00FF8A10u, 70, 1);
    for (i = 0; i < 2; i++) {
        float q = i ? 0.55f : 1.0f;
        v[0] = to_screen(s, c, mx, my);
        v[1] = to_screen(s, c, mx + (ax * 9 + nx * 10) * k * q, my + (ay * 9 + ny * 10) * k * q);
        v[2] = to_screen(s, c, mx + ax * 36 * k * q, my + ay * 36 * k * q);
        v[3] = to_screen(s, c, mx + (ax * 9 - nx * 10) * k * q, my + (ay * 9 - ny * 10) * k * q);
        fill_quad(s, v, i ? 0x00FFF6B0u : 0x00FFBE14u);
    }
}

/* The sniper's red sight: shows exactly where the bullet will go. */
static void sight_line(const Surface *s, const Game *g, const Camera *c, int who)
{
    const Player *pl = &g->pl[who];
    float side = pl->ax < 0 ? -1.0f : 1.0f;     /* straight out of the barrel */
    float x = pl->p[P_HAND_R].x + pl->ay * side * 8 * PS;
    float y = pl->p[P_HAND_R].y - 3 - pl->ax * side * 8 * PS;
    float t;
    Vec a, b;
    int i, j, n;
    for (t = 0; t < 2000; t += 10) {
        float px = x + pl->ax * t, py = y + pl->ay * t;
        int stop = 0;
        for (i = 0; i < g->nblocks && !stop; i++) {
            const Block *bl = &g->block[i];
            stop = bl->hp > 0 && px > bl->x && px < bl->x + bl->w &&
                   py > bl->y && py < bl->y + bl->h;
        }
        for (i = 0; i < NPLAYERS && !stop; i++)
            stop = i != who && !g->pl[i].out && !g->pl[i].dead &&
                   fabsf(px - g->pl[i].p[P_CHEST].x) < 14 && fabsf(py - g->pl[i].p[P_CHEST].y) < 30;
        if (stop) break;
    }
    if (t <= 84 * PS) return;
    a = to_screen(s, c, x + pl->ax * 82 * PS, y + pl->ay * 82 * PS);
    b = to_screen(s, c, x + pl->ax * t, y + pl->ay * t);
    n = (int)fmaxf(fabsf(b.x - a.x), fabsf(b.y - a.y)) + 1;
    for (i = 0; i <= n; i++) {                  /* a glowing hair line */
        int px = (int)(a.x + (b.x - a.x) * i / n), py = (int)(a.y + (b.y - a.y) * i / n);
        int flat = fabsf(b.x - a.x) > fabsf(b.y - a.y);
        for (j = -1; j <= 1; j++) {
            int qx = flat ? px : px + j, qy = flat ? py + j : py;
            uint32_t d, r, add = j ? 0x30 : 0xA0;
            if (qx < 0 || qy < 0 || qx >= s->w || qy >= s->h) continue;
            d = s->px[(long)qy * s->w + qx];
            r = ((d >> 16) & 255) + add;
            s->px[(long)qy * s->w + qx] = (d & 0x0000FFFFu) | ((r > 255 ? 255 : r) << 16);
        }
    }
    soft_disc(s, b.x, b.y, 7 * c->zoom, 0x00FF2030u, 220, 1);
}

/* A burning streak: white-yellow head, long orange tail that thins out. */
static void tracer(const Surface *s, const Camera *c, const Bullet *b)
{
    int sniper = b->dmg >= 80, age = (b->dmg == 13 ? 16 : 70) - b->life;
    float sp = sqrtf(b->vx * b->vx + b->vy * b->vy) + 0.01f;
    float ux = b->vx / sp, uy = b->vy / sp;
    float len = fminf((float)(age + 1) * sp, sniper ? 260.0f : b->dmg == 13 ? 60.0f : 120.0f);
    float wid = sniper ? 5.5f : 3.6f;
    static const uint32_t COL[3] = { 0x00883808u, 0x00E07808u, 0x00FFC020u };
    Vec v[4], o;
    int i;
    for (i = 0; i < 3; i++) {
        float t0 = len * (1.0f - i / 3.0f), t1 = len * (1.0f - (i + 1) / 3.0f);
        float w0 = wid * i / 3.0f + 0.4f, w1 = wid * (i + 1) / 3.0f + 0.4f;
        v[0] = to_screen(s, c, b->x - ux * t0 - uy * w0, b->y - uy * t0 + ux * w0);
        v[1] = to_screen(s, c, b->x - ux * t1 - uy * w1, b->y - uy * t1 + ux * w1);
        v[2] = to_screen(s, c, b->x - ux * t1 + uy * w1, b->y - uy * t1 - ux * w1);
        v[3] = to_screen(s, c, b->x - ux * t0 + uy * w0, b->y - uy * t0 - ux * w0);
        fill_quad(s, v, COL[i]);
    }
    o = to_screen(s, c, b->x, b->y);
    soft_disc(s, o.x, o.y, wid * 3.2f * c->zoom, 0x00FF9010u, 120, 1);
    world_line(s, c, b->x - ux * 14, b->y - uy * 14, b->x, b->y, wid * 0.55f, 0x00FFF4A0u);
}

/* Hats and faces, drawn in the head's own frame so they tumble with it.
   a runs towards where the fighter faces, b up out of the crown. */
typedef struct { const Surface *s; const Camera *c; float x, y, ux, uy, d, wind; } Head;

static Vec on_head(const Head *h, float a, float b)
{
    return to_screen(h->s, h->c, h->x - h->uy * h->d * a + h->ux * b,
                     h->y + h->ux * h->d * a + h->uy * b);
}

static void hquad(const Head *h, float a0, float b0, float a1, float b1,
                  float a2, float b2, float a3, float b3, uint32_t col)
{
    Vec v[4];
    v[0] = on_head(h, a0, b0); v[1] = on_head(h, a1, b1);
    v[2] = on_head(h, a2, b2); v[3] = on_head(h, a3, b3);
    fill_quad(h->s, v, col);
}

static void hline(const Head *h, float a0, float b0, float a1, float b1, float r, uint32_t col)
{
    capsule(h->s, on_head(h, a0, b0), on_head(h, a1, b1), r * h->c->zoom, col);
}

static void hdot(const Head *h, float a, float b, float r, uint32_t col)
{
    Vec v = on_head(h, a, b);
    disc(h->s, v.x, v.y, r * h->c->zoom, col);
}

/* Heads made for the people who helped with the game. */
static void friend_head(const Head *h, int which, float t)
{
    float w = h->wind;
    int i;
    switch (which) {
    case 8: {                                           /* Omlet: his emblem, lit */
        hdot(h, 0, 1, 16.0f, 0x00481C78u);
        hdot(h, 0, 1, 14.2f, 0x008838C0u);
        hdot(h, 0, 0, 11.0f, 0x00A850D0u);
        for (i = 0; i < 14; i++) {                      /* two arcs of light circling */
            float g = t * 1.6f + (i % 7) * 0.2f + (i / 7) * 3.14159f;
            hdot(h, cosf(g) * 15.2f, 1 + sinf(g) * 15.2f, 1.3f,
                 i / 7 ? 0x00FF60D0u : 0x0050F0FFu);
        }
        for (i = 0; i < 4; i++) {                       /* four notched arms */
            float sx = i & 1 ? -1.0f : 1.0f, sy = i & 2 ? -1.0f : 1.0f;
            hquad(h, sx * 1, 1 + sy * 5, sx * 6, 1 + sy * 11, sx * 11, 1 + sy * 6,
                  sx * 5, 1 + sy * 1, 0x00E8E4FFu);
            hline(h, sx * 6, 1 + sy * 11.5f, sx * 8, 1 + sy * 13, 1.5f, 0x00E8E4FFu);
            hline(h, sx * 11, 1 + sy * 6.5f, sx * 12.5f, 1 + sy * 8.5f, 1.5f, 0x00E8E4FFu);
        }
        hquad(h, 0, -6.5f, 7.5f, 1, 0, 8.5f, -7.5f, 1, 0x00142048u);
        hquad(h, 0, -4, 5, 1, 0, 6, -5, 1, 0x0030D8E8u);
        hquad(h, 0, -1.5f, 2.5f, 1, 0, 3.5f, -2.5f, 1, 0x00D0FFFFu);
        for (i = -1; i <= 1; i += 2)
            hquad(h, i * 11, -1.5f, i * 13.5f, 1, i * 11, 3.5f, i * 8.5f, 1, 0x0030D8E8u);
        break;
    }
    case 9:                                             /* Stevie: a feathered friend */
        for (i = 0; i < 3; i++)                         /* crest */
            hline(h, -3 - i * 3, 7 - i * 2, -15 - i * 3 - w, 13 - i * 6 + sinf(t * 3 + i) * 2,
                  2.6f, i == 1 ? 0x00A87850u : 0x00684430u);
        hdot(h, 0, 0, 11.5f, 0x007C5238u);
        hdot(h, 3.5f, -2.5f, 7.5f, 0x00F4E8D0u);
        hquad(h, 8, 3, 19, -1, 17, -6, 8, -4, 0x00403438u);
        hline(h, 8, -3.5f, 15, -5.5f, 1.0f, 0x00D8A850u);
        hdot(h, 4.5f, 2.5f, 2.8f, 0x00FFFFFFu);
        hdot(h, 5.3f, 2.5f, 1.6f, 0x00181018u);
        hline(h, 1, 6, 8, 5, 1.1f, 0x00302018u);
        break;
    case 10: {                                          /* Dami: a block head of his own */
        static const char *const ART[8] = {
            ".BB.BBB.",
            "BBBBBBBB",
            "OBbBBbBB",
            "OFFFFFFB",
            "OOGGGGGG",
            "OOFGWGGW",
            ".FFFFFFF",
            ".FFFMMM.",
        };
        const float c = 3.1f;
        int x, y;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++) {
                char k = ART[y][x];
                float a = -12.4f + x * c, b = 12.4f - y * c;
                uint32_t col = k == 'B' ? 0x002868E8u : k == 'b' ? 0x0048A0FFu :
                               k == 'O' ? 0x00FF8A20u : k == 'G' ? 0x00141C30u :
                               k == 'W' ? 0x0060E8FFu : k == 'M' ? 0x00803028u : 0x00F0BC90u;
                if (k != '.')
                    hquad(h, a, b, a + c + 0.2f, b, a + c + 0.2f, b - c - 0.2f, a, b - c - 0.2f, col);
            }
        break;
    }
    }
}

static void wear(const Head *h, int hat, int face, float t)
{
    if (hat >= HEADS) {
        friend_head(h, hat, t);
        return;
    }
    switch (face) {
    case 1:                                             /* shades */
        hline(h, -9, 2.5f, 10, 2.5f, 1.0f, 0x00101018u);
        hquad(h, -1, 4, 5, 4, 4, -0.5f, 0, -0.5f, 0x00101018u);
        hquad(h, 6, 4, 11.5f, 4, 10.5f, -0.5f, 7, -0.5f, 0x00101018u);
        hline(h, 1, 3, 2.5f, 1, 0.7f, 0x00B8D8FFu);
        break;
    case 2:                                             /* round glasses */
        hline(h, -9, 2, 2, 2, 0.8f, 0x00E8C050u);
        hdot(h, 3, 1.5f, 4.0f, 0x00E8C050u); hdot(h, 3, 1.5f, 2.6f, 0x00C8ECFFu);
        hdot(h, 9, 1.5f, 3.6f, 0x00E8C050u); hdot(h, 9, 1.5f, 2.3f, 0x00C8ECFFu);
        break;
    case 3:                                             /* bandit mask */
        hquad(h, -9.5f, 1, 10, 0, 7, -7, -6, -7.5f, 0x00222230u);
        hline(h, -9, 0, -16, -3 + sinf(t * 3) * 2, 1.6f, 0x00222230u);
        hline(h, -9, -1, -14, -8 - sinf(t * 3) * 2, 1.4f, 0x00222230u);
        break;
    case 4:                                             /* a long red scarf */
        hquad(h, -7.5f, -6, 7.5f, -6, 8.5f, -12.5f, -8.5f, -12.5f, 0x00D8283Cu);
        hline(h, -6, -9, -20, -11 + sinf(t * 2.5f) * 4, 3.0f, 0x00D8283Cu);
        hline(h, -20, -11 + sinf(t * 2.5f) * 4, -32, -13 + sinf(t * 2.5f + 1.6f) * 6,
              2.4f, 0x00B01830u);
        break;
    case 5:                                             /* a fine moustache */
        hline(h, 5, -3, 1, -5.5f, 1.8f, 0x003A2410u);
        hline(h, 5, -3, 10.5f, -5.0f, 1.8f, 0x003A2410u);
        break;
    }
    switch (hat) {
    case 1:                                             /* cap */
        hquad(h, -9.5f, 4, 9.5f, 4, 6, 12.5f, -6, 12.5f, 0x002868D8u);
        hline(h, 6, 5, 16, 4, 1.8f, 0x001C4CA8u);
        hdot(h, 0, 13, 1.8f, 0x00FFFFFFu);
        break;
    case 2:                                             /* top hat */
        hquad(h, -7.5f, 8, 7.5f, 8, 8.5f, 25, -8.5f, 25, 0x0016161Eu);
        hquad(h, -7.8f, 9, 7.8f, 9, 8.0f, 13, -8.0f, 13, 0x00C82838u);
        hline(h, -13, 8, 13, 8, 2.0f, 0x0016161Eu);
        hline(h, -5, 16, -5.5f, 22, 0.8f, 0x00505068u);
        break;
    case 3:                                             /* cowboy */
        hquad(h, -8, 7, 8, 7, 6, 18, -6, 18, 0x009C6428u);
        hline(h, -15, 8.5f, -8, 6.5f, 2.2f, 0x00B87C38u);
        hline(h, -8, 6.5f, 8, 6.5f, 2.2f, 0x00B87C38u);
        hline(h, 8, 6.5f, 15, 9, 2.2f, 0x00B87C38u);
        hline(h, -7.5f, 9.5f, 7.5f, 9.5f, 1.2f, 0x005A3410u);
        break;
    case 4:                                             /* headphones */
        hline(h, -8, 4, -5, 11, 1.6f, 0x00303040u);
        hline(h, -5, 11, 3, 11.5f, 1.6f, 0x00303040u);
        hline(h, 3, 11.5f, 7, 5, 1.6f, 0x00303040u);
        hdot(h, -5, 0, 5.2f, 0x00303040u);
        hdot(h, -5, 0, 2.8f, 0x0040E8D0u);
        break;
    case 5:                                             /* horns */
        hquad(h, -8, 5, -3, 9, -12, 18, -12, 18, 0x00F0E8D0u);
        hquad(h, 8, 5, 3, 9, 12, 18, 12, 18, 0x00F0E8D0u);
        break;
    case 6:                                             /* wizard */
        hquad(h, -9, 6, 9, 6, -5, 29, -5, 29, 0x00582CB0u);
        hline(h, -12, 6.5f, 12, 6.5f, 2.0f, 0x00482090u);
        hdot(h, -1, 13, 1.8f, 0x00FFE05Au);
        hdot(h, -4, 20, 1.2f, 0x00FFE05Au);
        break;
    case 7:                                             /* headband, tails flying */
        hline(h, -9, 5, 9, 5, 2.2f, 0x00F0F2F8u);
        hdot(h, 4, 5, 1.8f, 0x00E02838u);
        hline(h, -9, 5, -18, 7 + sinf(t * 3) * 3, 1.6f, 0x00F0F2F8u);
        hline(h, -9, 4, -17, -1 - sinf(t * 3) * 3, 1.4f, 0x00F0F2F8u);
        break;
    }
}

static void draw_player(const Surface *s, const Player *pl, const Camera *cam,
                        int idx, int leader)
{
    static const int limb[][2] = {
        { P_CHEST, P_ELBOW_L }, { P_ELBOW_L, P_HAND_L },
        { P_HIP, P_KNEE_L },    { P_KNEE_L, P_FOOT_L },
        { P_CHEST, P_HIP },     { P_HEAD, P_CHEST },
        { P_HIP, P_KNEE_R },    { P_KNEE_R, P_FOOT_R },
        { P_CHEST, P_ELBOW_R }, { P_ELBOW_R, P_HAND_R },
    };
    Vec w[NPOINTS], p[NPOINTS], head;
    uint32_t body = pl->hurt_t > 3 ? 0x00FFFFFFu : pl->color;
    int i;

    if (pl->out) return;

    for (i = 0; i < NPOINTS; i++) w[i] = pl->p[i];

    for (i = 0; i < NPOINTS; i++)
        p[i] = to_screen(s, cam, w[i].x, w[i].y - 3);   /* lift by limb radius */
    for (i = 0; i < 10; i++)
        capsule(s, p[limb[i][0]], p[limb[i][1]], 3.7f * cam->zoom, body);
    disc(s, p[P_HEAD].x, p[P_HEAD].y, 9.6f * cam->zoom, body);
    if (pl->hat || pl->face) {
        float dx = w[P_HEAD].x - w[P_CHEST].x, dy = w[P_HEAD].y - w[P_CHEST].y;
        float len = sqrtf(dx * dx + dy * dy) + 0.001f;
        Head h = { s, cam, w[P_HEAD].x, w[P_HEAD].y - 3, dx / len, dy / len, (float)pl->dir,
                   fminf(fabsf(pl->vx), 7.0f) };
        wear(&h, pl->hat, pl->face, pl->anim + pl->x * 0.02f);
    }
    if ((pl->ragdoll || pl->dizzy_t) && !pl->dead)  /* seeing stars */
        for (i = 0; i < 3; i++) {
            float a = pl->anim * 2.8f + pl->rag_t * 0.25f + i * 2.094f;
            world_disc(s, cam, w[P_HEAD].x + cosf(a) * 20, w[P_HEAD].y - 14 + sinf(a) * 6,
                       3.0f, 0x00FFE45Au);
        }

    if (pl->dead) return;
    if (pl->weapon != W_NONE) {                 /* gun shrunk around the grip */
        float gx = w[P_HAND_R].x, gy = w[P_HAND_R].y - 3;
        Camera small = *cam;
        small.zoom = cam->zoom * PS;
        small.x = gx - (gx - cam->x) / PS;
        small.y = gy - (gy - cam->y) / PS;
        float ax = pl->ax, ay = pl->ay;
        if (pl->punch_t > 0 && (pl->weapon == W_SWORD || pl->weapon == W_SPEAR ||
                               pl->weapon == W_HAMMER || pl->weapon == W_STICK)) {
            float t = (float)(PUNCH_LEN - pl->punch_t) / PUNCH_LEN;
            if (pl->weapon == W_SPEAR) {            /* jab */
                gx += ax * sinf(t * 3.14159f) * 28;
                gy += ay * sinf(t * 3.14159f) * 28;
            } else {                                /* swing, with a swoosh */
                float a = (t < 0.45f ? -1.6f + t * 6.7f : 1.4f - (t - 0.45f) * 2.5f) *
                          (float)pl->dir;
                int k;
                for (k = 1; k < 7; k++) {
                    float b = a - k * 0.22f * pl->dir;
                    world_disc(s, cam, gx + (ax * cosf(b) - ay * sinf(b)) * 46,
                               gy + (ax * sinf(b) + ay * cosf(b)) * 46,
                               6.0f - k * 0.8f, 0x00E8F0FFu);
                }
                ax = pl->ax * cosf(a) - pl->ay * sinf(a);
                ay = pl->ax * sinf(a) + pl->ay * cosf(a);
            }
        }
        draw_gun(s, &small, pl->weapon, gx, gy, ax, ay);
        if (pl->flash_t > 0) muzzle_flash(s, cam, pl, gx, gy, ax, ay);
    }

    head = w[P_HEAD];
    if (pl->hat) head.y -= pl->hat == 2 || pl->hat == 6 || pl->hat >= 9 ? 18 : 12;
    if (idx == leader) {                /* crown for whoever is ahead */
        int k;
        world_rect(s, cam, head.x - 8, head.y - 20, 16, 5, 0x00FFD83Du);
        for (k = -1; k <= 1; k++)
            world_line(s, cam, head.x + k * 6.5f, head.y - 19,
                       head.x + k * 7.5f, head.y - 25, 1.8f, 0x00FFD83Du);
    }
    if (idx < 0) return;                /* menu room: no tags */
    {   /* name tag and health bar */
        char tag[4] = { 'P', (char)('1' + idx), 0, 0 };
        Vec t = to_screen(s, cam, head.x, head.y - 44);
        int px = s->h >= 700 ? 2 : 1, half = 14 * px;
        text(s, (int)t.x, (int)t.y, px, pl->human ? tag : "BOT", pl->color);
        fill_rect(s, (int)t.x - half, (int)t.y + 9 * px,
                  (int)t.x + half, (int)t.y + 11 * px, 0x003A4060u);
        fill_rect(s, (int)t.x - half, (int)t.y + 9 * px,
                  (int)t.x - half + 2 * half * pl->hp / 100, (int)t.y + 11 * px,
                  pl->color);
    }
}

/* ------------------------------------------------------------ stages */

enum { ST_ICE, ST_WOOD, ST_CHAINS, ST_STEEL, ST_STONE, ST_SAND, ST_DECK, ST_SHROOM, ST_CUBE };
enum { BG_PEAKS, BG_HILLS, BG_CASTLE, BG_CHIMNEY, BG_CLOUDS, BG_CITY, BG_DUNES,
       BG_SEA, BG_CAVE, BG_JUNGLE };
typedef struct {
    uint32_t sky0, sky1, far, near, stone, top, dust;
    int style, shape;
} Theme;

static const Theme THEME[NSTAGES] = {
    /* sky top, sky low, far, near, ground, cap, motes */
    { 0x00071030, 0x002A5E86, 0x00245078, 0x00173456, 0x002C7C90, 0x00F0FFFC, 0x00DCEBFF, ST_ICE, BG_PEAKS },
    { 0x001A1008, 0x00604420, 0x003E2C16, 0x0028190C, 0x00342616, 0x00A07C3C, 0x00E0B060, ST_WOOD, BG_CHIMNEY },
    { 0x00302C36, 0x00857262, 0x00675A50, 0x00524842, 0x00040E28, 0x00D4143C, 0x00B0A890, ST_STONE, BG_CLOUDS },
    { 0x0022102E, 0x00C25A3C, 0x00803848, 0x004A2238, 0x00171226, 0x00C8324E, 0x00FFB070, ST_CHAINS, BG_PEAKS },
    { 0x00302C28, 0x00746858, 0x005A5248, 0x00463E36, 0x00040E28, 0x00C4183C, 0x00A89880, ST_STONE, BG_CLOUDS },
    { 0x00061830, 0x001E6660, 0x00104440, 0x000A2E2C, 0x00061A18, 0x0058B858, 0x00F0D860, ST_STONE, BG_JUNGLE },
    { 0x00060818, 0x00283458, 0x001A2240, 0x00101630, 0x000A0E20, 0x007080B0, 0x008090C0, ST_STONE, BG_CITY },
    { 0x00081210, 0x00244832, 0x00183028, 0x0012241E, 0x00142018, 0x0086B05A, 0x008AC060, ST_STONE, BG_CAVE },
    { 0x00241038, 0x00B8607A, 0x006C3460, 0x00442044, 0x00201030, 0x00F0A0B8, 0x00F0C0E0, ST_STONE, BG_CASTLE },
    { 0x00101214, 0x00404A54, 0x00282E38, 0x001C222A, 0x0012161C, 0x00D0A020, 0x00909AA8, ST_STONE, BG_CHIMNEY },
    { 0x0010141C, 0x00384454, 0x00262F3E, 0x001A212C, 0x000E1430, 0x007D8AA8, 0x00707C94, ST_STEEL, BG_CHIMNEY },
    { 0x000A1420, 0x00346050, 0x001E443C, 0x00143028, 0x00101E18, 0x0066C890, 0x0060D0A0, ST_STONE, BG_JUNGLE },
    { 0x00180808, 0x007A2810, 0x00481610, 0x002E0E0A, 0x00241416, 0x00FF8A3A, 0x00FF9A3C, ST_STONE, BG_CAVE },
    { 0x002858A0, 0x00F8B060, 0x00D08040, 0x00A85C30, 0x00C88A40, 0x00F8D888, 0x00F8E0A0, ST_SAND, BG_DUNES },
    { 0x000A0810, 0x00241C34, 0x001A1426, 0x00120E1C, 0x002C2430, 0x00706080, 0x008878A8, ST_STONE, BG_CAVE },
    { 0x001C3060, 0x00E89878, 0x00284868, 0x00183450, 0x005A3418, 0x00B07838, 0x00F0E0C0, ST_DECK, BG_SEA },
    { 0x00201048, 0x005890A8, 0x00305878, 0x0020385C, 0x00342048, 0x0060D0A0, 0x00B0FFE0, ST_SHROOM, BG_JUNGLE },
    { 0x005A9CE8, 0x00B8DCF8, 0x006890B0, 0x00507890, 0x007A5234, 0x0058B040, 0x00E8F4FF, ST_CUBE, BG_HILLS },
};

static void triangle(const Surface *s, const Camera *c, float ax, float ay,
                     float bx, float by, float tx, float ty, uint32_t col)
{
    Vec v[4];
    v[0] = to_screen(s, c, ax, ay);
    v[1] = to_screen(s, c, bx, by);
    v[2] = v[3] = to_screen(s, c, tx, ty);
    fill_quad(s, v, col);
}

/* Darker towards the corners, baked into the stored pictures. */
static void vignette(const Surface *s)
{
    int x, y;
    float hw = s->w * 0.5f, hh = s->h * 0.5f;
    for (y = 0; y < s->h; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        float dy = (y - hh) / hh;
        for (x = 0; x < s->w; x++) {
            float dx = (x - hw) / hw, q = dx * dx + dy * dy - 0.35f;
            int a;
            uint32_t d = row[x];
            if (q <= 0) continue;
            a = 256 - (int)(q * 90.0f);
            if (a < 120) a = 120;
            row[x] = ((((d & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) |
                     ((((d & 0x0000FF00u) * a) >> 8) & 0x0000FF00u);
        }
    }
}

static void gradient(const Surface *s, uint32_t top, uint32_t low)
{
    int y, j;
    for (y = 0; y < s->h; y++) {
        uint32_t col = 0;
        for (j = 16; j >= 0; j -= 8) {
            int a = (top >> j) & 255, b = (low >> j) & 255;
            col |= (uint32_t)(a + (b - a) * y / s->h) << j;
        }
        fill_rect(s, 0, y, s->w, y + 1, col);
    }
}

/* A smooth pale moon with a wide halo. Painted once, so it can afford it. */
static void moon(const Surface *s, float cx, float cy, float r, uint32_t col, int strength)
{
    int x, y;
    float halo = r * 1.55f;
    for (y = 0; y < s->h; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        float dy = y - cy;
        if (dy < -halo || dy > halo) continue;
        for (x = 0; x < s->w; x++) {
            float dx = x - cx, d = sqrtf(dx * dx + dy * dy), q;
            int a;
            uint32_t o;
            if (d >= halo) continue;
            if (d < r - 1) a = strength;
            else {
                q = 1.0f - (d - r) / (halo - r);
                a = (int)(q * q * strength * 0.35f);
                if (d < r + 1) a += (int)((r + 1 - d) * 0.5f * strength * 0.65f);
            }
            o = row[x];
            row[x] = ((((o & 0x00FF00FFu) * (256 - a) + (col & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) |
                     ((((o & 0x0000FF00u) * (256 - a) + (col & 0x0000FF00u) * a) >> 8) & 0x0000FF00u);
        }
    }
}

static uint32_t *stored;
static int stored_key = -1;

/* Returns 1 when the stored picture for this key still has to be painted. */
static int store_begin(const Surface *s, Surface *to, int key)
{
    static int size;
    if (s->w * s->h > size) {
        free(stored);
        size = s->w * s->h;
        stored = (uint32_t *)malloc((size_t)size * sizeof(uint32_t));
        stored_key = -1;
    }
    *to = *s;
    if (stored) to->px = stored;
    else size = 0;
    if (stored && stored_key == key) return 0;
    stored_key = stored ? key : -1;
    return 1;
}

static void store_show(const Surface *s)
{
    if (stored) memcpy(s->px, stored, (size_t)s->w * s->h * sizeof(uint32_t));
}

static void paint_scenery(const Surface *s, const Game *g)
{
    const Theme *th = &THEME[g->stage];
    Camera far = { 0, 20, s->h / 720.0f };
    float k = s->h / 720.0f;
    int i, j;

    if (g->stage == STAGE_BLOCKS) {             /* a sky, clouds and far hills of squares */
        int q = (int)(24 * k) < 4 ? 4 : (int)(24 * k);
        gradient(s, th->sky0, th->sky1);
        for (i = 0; i < 9; i++) {
            int x = (i * 157 + (i * i * 37) % 90) % 1280, y = 50 + (i * 83) % 170;
            fill_rect(s, (int)(x * k), (int)(y * k), (int)((x + 110 + (i % 3) * 30) * k), (int)((y + 24) * k), 0x00F4F8FFu);
            fill_rect(s, (int)((x + 24) * k), (int)((y - 20) * k), (int)((x + 82) * k), (int)(y * k), 0x00F4F8FFu);
        }
        for (j = 0; j < 2; j++)                 /* two ranges, stepped */
            for (i = 0; i * q < s->w; i++) {
                int h = (int)(5 + 3 * sinf(i * 0.21f + j * 2.4f) + 2 * sinf(i * 0.53f + j));
                int y = s->h * (j ? 66 : 54) / 100 - h * q;
                fill_rect(s, i * q, y, i * q + q, s->h, j ? 0x005C8468u : 0x008098B8u);
                fill_rect(s, i * q, y, i * q + q, y + q / 2, j ? 0x0078A868u : 0x00A8BCD8u);
            }
        fill_rect(s, s->w * 30 / 100, s->h * 46 / 100, s->w * 35 / 100, s->h, 0x004888E0u);
        for (i = 0; i < 14; i++)                /* the waterfall's foam */
            fill_rect(s, s->w * 30 / 100 + (i * 37) % (s->w / 24), s->h * 46 / 100 + i * s->h / 28,
                      s->w * 30 / 100 + (i * 37) % (s->w / 24) + q / 2,
                      s->h * 46 / 100 + i * s->h / 28 + q, 0x00B8E0FFu);
        return;
    }
    if (g->stage != STAGE_DESERT && g->stage != STAGE_SHIP) {
        /* one quiet colour, lit from the middle, so the fight stands out */
        uint32_t edge = th->sky0, mid = (th->sky1 >> 1 & 0x007F7F7Fu) + (th->sky0 >> 1 & 0x007F7F7Fu);
        fill_rect(s, 0, 0, s->w, s->h, edge);
        {
            int x, y;
            float cx = s->w * 0.5f, cy = s->h * 0.45f, rx = 1.0f / (s->w * 0.62f), ry = 1.0f / (s->h * 0.8f);
            for (y = 0; y < s->h; y++)
                for (x = 0; x < s->w; x++) {
                    float dx = (x - cx) * rx, dy = (y - cy) * ry, q = 1.0f - dx * dx - dy * dy;
                    int a = q > 0 ? (int)(q * 256.0f) : 0;
                    s->px[(long)y * s->w + x] =
                        ((((edge & 0x00FF00FFu) * (256 - a) + (mid & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) |
                        ((((edge & 0x0000FF00u) * (256 - a) + (mid & 0x0000FF00u) * a) >> 8) & 0x0000FF00u);
                }
        }
        return;
    }
    gradient(s, th->sky0, th->sky1);
    /* the big pale moon (a sun over the sand) */
    if (th->shape != BG_CAVE) {
        float cx = s->w * 0.56f, cy = s->h * 0.40f;
        uint32_t col = th->shape == BG_DUNES || th->shape == BG_SEA ? 0x00FFE8A0u : 0x00C8D4F0u;
        moon(s, cx, cy, 250 * k, col, 40);
    }
    for (i = 0; i < 10; i++) {                      /* distant shapes */
        float x = -1200.0f + i * 260, top = 40.0f + (i * 83) % 170;
        switch (th->shape) {
        case BG_PEAKS:
            triangle(s, &far, x - 230, 620, x + 250, 620, x, top - 60, th->far);
            triangle(s, &far, x - 56, top + 80, x + 61, top + 80, x, top - 60,
                     (th->far >> 1 & 0x007F7F7Fu) + 0x00606870u);
            break;
        case BG_HILLS:
            world_disc(s, &far, x, 520 + (i * 83) % 140, 190.0f + (i * 61) % 90, th->far);
            break;
        case BG_CASTLE:
            world_rect(s, &far, x, top, 90, 900, th->far);
            for (j = 0; j < 3; j++)
                world_rect(s, &far, x + j * 34, top - 26, 22, 28, th->far);
            break;
        case BG_CHIMNEY:
            world_rect(s, &far, x, top, 56, 900, th->far);
            world_rect(s, &far, x - 8, top, 72, 16, th->far);
            break;
        case BG_CITY:
            world_rect(s, &far, x, top - (i % 3) * 60, 180, 900, th->far);
            for (j = 0; j < 24; j++)                /* lit windows */
                if ((j * 7 + i * 5) % 6 < 2)
                    world_rect(s, &far, x + 16 + (j % 4) * 40, top - (i % 3) * 60 + 20 + (j / 4) * 46,
                               18, 24, 0x00E8C868u);
            break;
        case BG_DUNES:
            if (i % 3 == 0)                         /* pyramids */
                triangle(s, &far, x - 170, 520, x + 170, 520, x, top + 60, th->far);
            world_disc(s, &far, x + 80, 700, 270, th->far);
            break;
        case BG_SEA:
            world_disc(s, &far, x, top - 40, 36, 0x00F0C8B0u);
            world_disc(s, &far, x + 44, top - 30, 30, 0x00F0C8B0u);
            world_disc(s, &far, x - 42, top - 28, 26, 0x00F0C8B0u);
            break;
        case BG_CAVE:
            triangle(s, &far, x - 70, -600, x + 70, -600, x + (i % 3) * 20, -200 + (i * 53) % 190, th->far);
            triangle(s, &far, x + 30, 700, x + 230, 700, x + 130, 240 + (i * 41) % 150, th->far);
            break;
        case BG_JUNGLE:
            world_rect(s, &far, x + 60, top + 60, 34, 700, th->far);
            world_disc(s, &far, x + 77, top + 50, 100 + (i * 31) % 50, th->far);
            world_disc(s, &far, x + 10, top + 110, 70, th->far);
            world_disc(s, &far, x + 150, top + 100, 80, th->far);
            break;
        default:                                    /* heaped clouds */
            world_disc(s, &far, x, top + 180, 170, th->far);
            world_disc(s, &far, x + 120, top + 240, 140, th->far);
        }
    }
    if (th->shape != BG_SEA && th->shape != BG_CITY)
        for (i = 0; i < 9; i++)                     /* nearer ground */
            world_disc(s, &far, -1080.0f + i * 270, 720.0f + (i * 47) % 90,
                       210.0f + (i * 37) % 80, th->near);
    vignette(s);
}

/* Each place has its own air: drawn from the clock alone, nothing to store.
   Some stages are deliberately still. */
static void ambience(const Surface *s, const Game *g)
{
    float k = s->h / 720.0f, t = (float)g->frame;
    int i, n;
#define AT_X(v) (fmodf((v) + 128000.0f, 1280.0f) * s->w / 1280.0f)
#define AT_Y(v) (fmodf((v) + 72000.0f, 720.0f) * k)
    switch (g->stage) {
    case STAGE_ICE:                                 /* fat lazy snow */
        for (i = 0; i < 60; i++) {
            float z = 0.5f + (i % 4) * 0.25f;
            disc(s, AT_X(i * 431.0f + sinf(t * 0.02f + i) * 40 + t * z * 0.4f),
                 AT_Y(i * 263.0f + t * z * 1.5f), 3.2f * z * k, 0x00E8F4FFu);
        }
        break;
    case STAGE_FOREST:                              /* falling leaves, fireflies */
        for (i = 0; i < 24; i++) {
            float a = t * 0.05f + i, x = AT_X(i * 431.0f - t * 0.6f + sinf(a) * 40),
                  y = AT_Y(i * 263.0f + t * (0.8f + (i % 3) * 0.3f));
            Vec p = { x, y }, q = { x + cosf(a) * 9 * k, y + sinf(a) * 6 * k };
            capsule(s, p, q, 3.0f * k, i % 3 ? 0x00C85030u : 0x00E0A030u);
        }
        break;
    case STAGE_RAIN:                                /* driving rain and splashes */
        for (i = 0; i < 90; i++) {
            float x = AT_X(i * 431.0f - t * 6), y = AT_Y(i * 263.0f + t * 22);
            Vec p = { x, y }, q = { x - 7 * k, y + 26 * k };
            capsule(s, p, q, 0.8f * k, 0x008CA8D8u);
        }
        for (i = 0; i < 10; i++) {
            int age = (g->frame + i * 7) % 20;
            ring_band(s, AT_X(i * 517.0f + ((g->frame + i * 7) / 20) * 211.0f), (600 + i * 11 % 90) * k,
                      (3 + age) * k, 2 * k, 0x008CA8D8u, 200 - age * 10);
        }
        break;
    case STAGE_LAVA: case STAGE_FACTORY:            /* embers on the updraught */
        n = g->stage == STAGE_LAVA ? 46 : 20;
        for (i = 0; i < n; i++) {
            float x = AT_X(i * 431.0f + sinf(t * 0.03f + i) * 30),
                  y = AT_Y(i * 263.0f - t * (1.2f + (i % 4) * 0.5f));
            soft_disc(s, x, y, (5 + i % 4) * k, 0x00FF6A10u, 100, 1);
            fill_rect(s, (int)x - 1, (int)y - 1, (int)x + 2, (int)y + 2, 0x00FFD060u);
        }
        break;
    case STAGE_DESERT:                              /* sand in long gusts */
        for (i = 0; i < 50; i++) {
            float x = AT_X(i * 431.0f + t * (9 + i % 5)), y = (260 + (i * 97) % 440 + sinf(t * 0.04f + i) * 14) * k;
            fill_rect(s, (int)x, (int)y, (int)(x + (10 + i % 4 * 6) * k), (int)y + 2, 0x00F8DCA0u);
        }
        break;
    case STAGE_CAVE:                                /* water dripping */
        for (i = 0; i < 12; i++) {
            float c = fmodf(t * 1.0f + i * 53, 130.0f), x = AT_X(i * 431.0f);
            float y = c * c * 0.05f * k;
            Vec p = { x, y }, q = { x, y + 9 * k };
            capsule(s, p, q, 1.6f * k, 0x0070B8E8u);
        }
        break;
    case STAGE_SHROOM:                              /* glowing spores */
        for (i = 0; i < 30; i++) {
            float x = AT_X(i * 431.0f + sinf(t * 0.015f + i * 2) * 60),
                  y = AT_Y(i * 263.0f - t * 0.4f + cosf(t * 0.02f + i) * 30);
            float pulse = 0.6f + 0.4f * sinf(t * 0.08f + i);
            soft_disc(s, x, y, 11 * k * pulse, i % 2 ? 0x0060FFC0u : 0x00E060FFu, 80, 1);
            disc(s, x, y, 2.2f * k, 0x00FFFFFFu);
        }
        break;
    case STAGE_SHIP:                                /* spray blowing over */
        for (i = 0; i < 30; i++) {
            float x = AT_X(i * 431.0f - t * (5 + i % 3)), y = (430 + (i * 71) % 250 + sinf(t * 0.07f + i) * 26) * k;
            disc(s, x, y, (1.5f + i % 3) * k, 0x00B8E0F0u);
        }
        break;
    case STAGE_TOWERS: case STAGE_CHAINS:           /* wind */
        for (i = 0; i < 16; i++) {
            float x = AT_X(i * 431.0f + t * (12 + i % 4 * 3)), y = (60 + (i * 137) % 560) * k;
            Vec p = { x, y }, q = { x + (40 + i % 3 * 30) * k, y };
            capsule(s, p, q, 0.9f * k, 0x00808CB0u);
        }
        break;
    case STAGE_PIT:                                 /* green bubbles */
        for (i = 0; i < 16; i++) {
            float x = AT_X(i * 431.0f + sinf(t * 0.05f + i) * 12), y = AT_Y(i * 263.0f - t * 0.9f);
            ring_band(s, x, y, (4 + i % 5) * k, 1.6f * k, 0x0080FF60u, 130);
        }
        break;
    case STAGE_CRATES: case STAGE_BOULDER:          /* dust in the light */
        for (i = 0; i < 26; i++) {
            float x = AT_X(i * 431.0f + t * 0.25f + sinf(t * 0.01f + i) * 30),
                  y = AT_Y(i * 263.0f + sinf(t * 0.017f + i * 3) * 40);
            fill_rect(s, (int)x, (int)y, (int)x + 2 + i % 2, (int)y + 2 + i % 2, 0x00C8B088u);
        }
        break;
    default:                                        /* still air */
        break;
    }
#undef AT_X
#undef AT_Y
}

static void draw_backdrop(const Surface *s, const Game *g)
{
    Surface to;

    if (store_begin(s, &to, g->stage)) paint_scenery(&to, g);
    store_show(s);

    ambience(s, g);
}

/* Rolling water under the ship, in front of its hull. */
static void draw_sea(const Surface *s, const Game *g, const Camera *c)
{
    int i, layer;
    for (layer = 0; layer < 2; layer++) {
        float base = 470.0f + layer * 70;
        uint32_t col = layer ? 0x00103858u : 0x001C5878u;
        float prev = 0;
        for (i = 0; i <= 46; i++) {
            float x = -1400.0f + i * 62;
            float h = base + sinf(g->frame * 0.06f + i * 0.9f + layer) * 16;
            if (i) {
                Vec v[4];
                v[0] = to_screen(s, c, x - 62, prev); v[1] = to_screen(s, c, x + 1, h);
                v[2] = to_screen(s, c, x + 1, 1100);  v[3] = to_screen(s, c, x - 62, 1100);
                fill_quad(s, v, col);
            }
            prev = h;
        }
    }
}

static void draw_chain(const Surface *s, const Camera *c, float x, float y)
{
    int i;
    for (i = 1; i < 30; i++)
        world_disc(s, c, x, y - i * 22.0f, i & 1 ? 6.0f : 4.0f, 0x00120E1Au);
}

static void draw_spikes(const Surface *s, const Camera *c, const Spike *k, uint32_t col)
{
    float i;
    if (k->crush) {                                 /* piston: body then teeth */
        float bottom = k->y + k->h;
        world_rect(s, c, k->x + k->w * 0.5f - 18, k->y - 400, 36, k->h + 370, 0x00454C58u);
        world_rect(s, c, k->x, bottom - 120, k->w, 92, col);
        world_rect(s, c, k->x, bottom - 120, k->w, 14, 0x00D0A020u);
        for (i = 0; i + 30 <= k->w + 1; i += 34)
            triangle(s, c, k->x + i, bottom - 30, k->x + i + 32, bottom - 30,
                     k->x + i + 16, bottom, col);
        return;
    }
    if (k->dir == 0) {
        world_rect(s, c, k->x, k->y + 46, k->w, k->h - 46, col);
        for (i = 0; i + 24 <= k->w; i += 40)
            triangle(s, c, k->x + i, k->y + 48, k->x + i + 28, k->y + 48, k->x + i + 14, k->y, col);
    } else if (k->dir == 1) {
        for (i = 6; i + 24 <= k->w; i += 36)
            triangle(s, c, k->x + i, k->y - 2, k->x + i + 24, k->y - 2,
                     k->x + i + 12, k->y + k->h, col);
    } else {
        float base = k->dir == 2 ? k->x + k->w + 2 : k->x - 2;
        float tip = k->dir == 2 ? k->x : k->x + k->w;
        for (i = 6; i + 24 <= k->h; i += 40)
            triangle(s, c, base, k->y + i, base, k->y + i + 26, tip, k->y + i + 13, col);
    }
}

/* A tall tree, many times a fighter's height. k scales it. */
static void draw_big_tree(const Surface *s, const Camera *c, float x, float y,
                          float k, uint32_t trunk, uint32_t leaf)
{
    static const struct { float x, y, r; } PUFF[] = {
        { 0, -325, 92 }, { -82, -290, 68 }, { 84, -295, 70 }, { -48, -378, 66 },
        { 52, -374, 64 }, { -112, -342, 48 }, { 118, -346, 46 }, { 5, -262, 66 },
        { 0, -418, 46 },
    };
    int i;
    triangle(s, c, x - 26 * k, y, x + 26 * k, y, x, y - 190 * k, trunk);
    world_rect(s, c, x - 14 * k, y - 290 * k, 28 * k, 290 * k, trunk);
    triangle(s, c, x - 12 * k, y - 175 * k, x - 72 * k, y - 252 * k, x - 12 * k, y - 207 * k, trunk);
    triangle(s, c, x + 12 * k, y - 135 * k, x + 68 * k, y - 224 * k, x + 12 * k, y - 167 * k, trunk);
    for (i = 0; i < 9; i++)
        world_disc(s, c, x + PUFF[i].x * k, y + PUFF[i].y * k, PUFF[i].r * k, leaf);
}

/* A giant mushroom cap on a stem, squashing when bounced on. */
static void draw_mushroom(const Surface *s, const Camera *c, const Block *b, int i)
{
    float x = b->x + b->w / 2, y = b->y + (b->flash ? b->flash * 1.5f : 0);
    float half = b->w / 2 + (b->flash ? b->flash : 0);
    uint32_t cap = i & 1 ? 0x00E0486Au : 0x00B060E8u;
    int k;
    world_rect(s, c, x - 17, y + 14, 34, 600, 0x00D8CCB0u);
    for (k = -3; k <= 3; k++)
        world_disc(s, c, x + k * half / 4.0f, y + 16 - (k < 0 ? -k : k) * 1.0f,
                   18.0f - (k < 0 ? -k : k) * 1.6f, cap);
    world_rect(s, c, x - half, y, half * 2, 14, cap);
    for (k = -1; k <= 1; k++)
        world_disc(s, c, x + k * half * 0.55f, y + 12, 7, 0x00FFF0F8u);
}

/* One column of rolling ground, smooth along the top. */
static void draw_terrain(const Surface *s, const Camera *c, const Block *b,
                         uint32_t ground, uint32_t cap, uint32_t deep)
{
    Vec v[4];
    float l = b->y - b->slope, r = b->y + b->slope, x1 = b->x + b->w + 1.5f;
    v[0] = to_screen(s, c, b->x, l);
    v[1] = to_screen(s, c, x1, r);
    v[2] = to_screen(s, c, x1, r + 120);
    v[3] = to_screen(s, c, b->x, l + 120);
    fill_quad(s, v, ground);
    v[0] = v[3]; v[1] = v[2];
    v[2] = to_screen(s, c, x1, 1100);
    v[3] = to_screen(s, c, b->x, 1100);
    fill_quad(s, v, deep);
    v[0] = to_screen(s, c, b->x, l); v[1] = to_screen(s, c, x1, r);
    v[2] = to_screen(s, c, x1, r + 13); v[3] = to_screen(s, c, b->x, l + 13);
    fill_quad(s, v, cap);
}

static void wooden_box(const Surface *s, const Camera *c, float x, float y,
                       float ang, int flash)
{
    float h = CRATE / 2, ca = cosf(ang), sa = sinf(ang);
    uint32_t inner = flash ? 0x00F0D9A0u : 0x0076581Cu;
    if (ang == 0) {                                 /* resting: cheapest path */
        world_rect(s, c, x - h, y - h, CRATE, CRATE, 0x00A8822Cu);
        world_rect(s, c, x - h + 6, y - h + 6, CRATE - 12, CRATE - 12, inner);
    } else {
        world_square(s, c, x, y, ca, sa, h, h, 0x00A8822Cu);
        world_square(s, c, x, y, ca, sa, h - 6, h - 6, inner);
    }
    world_square(s, c, x, y, (ca + sa) * 0.7071f, (sa - ca) * 0.7071f,
                 (h - 6) * 1.36f, 3.0f, 0x00A8822Cu);
}

/* Red, striped, and it says what it does. */
static void tnt_box(const Surface *s, const Camera *c, float x, float y,
                    float ang, int flash)
{
    float h = CRATE / 2, ca = cosf(ang), sa = sinf(ang);
    uint32_t red = flash ? 0x00FFB0A0u : 0x00C82828u;
    world_square(s, c, x, y, ca, sa, h, h, 0x00701414u);
    world_square(s, c, x, y, ca, sa, h - 4, h - 4, red);
    world_square(s, c, x, y, ca, sa, h - 4, 11, 0x00F0E8D0u);
    if (ang == 0) {
        Vec v = to_screen(s, c, x, y - 8);
        int cap = (int)(17 * c->zoom);
        if (cap > 6)
            glyphs(s, v.x - str_width("TNT", cap) * 0.5f, (int)v.y, cap, "TNT", 0x00801010u, 0, 0);
    }
}

/* A point on the ship: u along the keel, v below (+) the rolling deck line. */
static void draw_ship(const Surface *s, const Game *g, const Camera *c)
{
    float tilt = g->tilt, bob = g->nblocks ? g->block[14].y - g->block[14].hy - tilt * g->block[14].x : 0;
    float sway = sinf(g->frame * 0.04f) * 14;
    int i, m;
    Vec v[4];
#define DECK(x, dv) (280.0f + bob + tilt * (x) + (dv))
#define PT(k, x, dv) v[k] = to_screen(s, c, (x), DECK((x), (dv)))
#define QUAD(x0, a0, x1, a1, x2, a2, x3, a3, col) \
    do { PT(0, x0, a0); PT(1, x1, a1); PT(2, x2, a2); PT(3, x3, a3); fill_quad(s, v, col); } while (0)

    for (m = -1; m <= 1; m += 2) {                  /* two masts and their sails */
        float x = m * 250.0f, top = -520, lean = -tilt * 800;
        float base = DECK(x, 0);
        world_line(s, c, x, base, x + lean * 0.8f, base + top, 11, 0x004A2C14u);
        for (i = 0; i < 2; i++) {
            float h0 = i ? -250.0f : -470.0f, h1 = i ? -110.0f : -290.0f, w = i ? 170.0f : 130.0f;
            float x0 = x + lean * -h0 / 650, x1 = x + lean * -h1 / 650;
            v[0] = to_screen(s, c, x0 - w, base + h0);
            v[1] = to_screen(s, c, x0 + w, base + h0);
            v[2] = to_screen(s, c, x1 + w * 0.82f + sway, base + h1);
            v[3] = to_screen(s, c, x1 - w * 0.82f + sway, base + h1);
            fill_quad(s, v, i ? 0x00E4D8BCu : 0x00F2E8D0u);
            world_line(s, c, x0 - w - 10, base + h0, x0 + w + 10, base + h0, 6, 0x004A2C14u);
        }
        triangle(s, c, x + lean * 0.8f, base + top - 4, x + lean * 0.8f, base + top + 34,
                 x + lean * 0.8f + 76 + sway, base + top + 14, 0x00E0303Cu);
    }
    for (i = -1; i <= 1; i += 2) {                  /* raised bow and stern */
        float a = i * 550.0f, b = i * 700.0f;
        QUAD(a, -60, b, -60, b, 0, a, 0, 0x00784420u);
        for (m = 0; m < 3; m++) {
            Vec w = to_screen(s, c, i * (580.0f + m * 45), DECK(i * (580.0f + m * 45), -28));
            disc(s, w.x, w.y, 9 * c->zoom, 0x00FFD870u);
        }
    }
    QUAD(-700, 0, 700, 0, 620, 120, -640, 120, 0x008A5028u);    /* the hull */
    QUAD(-640, 120, 620, 120, 470, 230, -500, 230, 0x006A3A1Cu);
    QUAD(700, -20, 860, -90, 700, 60, 660, 50, 0x006A3A1Cu);    /* bowsprit end */
    for (i = 1; i < 4; i++)
        world_line(s, c, -690 + i * 18.0f, DECK(-690 + i * 18.0f, i * 38.0f),
                   680 - i * 30.0f, DECK(680 - i * 30.0f, i * 38.0f), 2.2f, 0x00502C14u);
    for (i = 0; i < 11; i++) {                      /* portholes */
        float x = -500.0f + i * 100;
        Vec w = to_screen(s, c, x, DECK(x, 70));
        disc(s, w.x, w.y, 14 * c->zoom, 0x00C89838u);
        disc(s, w.x, w.y, 9 * c->zoom, 0x00183048u);
    }
    for (i = 0; i < 28; i++) {                      /* planked deck */
        const Block *b = &g->block[i];
        float x0 = b->x, x1 = b->x + b->w, y = b->y + b->h * 0;
        v[0] = to_screen(s, c, x0, y - b->slope);  v[1] = to_screen(s, c, x1 + 1, y + b->slope);
        v[2] = to_screen(s, c, x1 + 1, y + b->slope + 16); v[3] = to_screen(s, c, x0, y - b->slope + 16);
        fill_quad(s, v, i & 1 ? 0x00D89850u : 0x00C88840u);
        if (b->hy < 250)                            /* the step's own side */
            world_line(s, c, i < 14 ? x1 : x0, y, i < 14 ? x1 : x0, y + 60, 3, 0x00502C14u);
    }
#undef QUAD
#undef PT
#undef DECK
}

/* The shark: a fin circling, then all teeth. */
static void draw_shark(const Surface *s, const Game *g, const Camera *c)
{
    if (g->shark.t > 0) {
        float x = g->shark.side * (800.0f + sinf(g->frame * 0.12f) * 50);
        triangle(s, c, x - 34, 470, x + 34, 470, x + g->shark.side * 14, 392, 0x00586878u);
    }
    if (g->shark.on) {
        float x = g->shark.x, y = g->shark.y;
        float l = sqrtf(g->shark.vx * g->shark.vx + g->shark.vy * g->shark.vy) + 0.01f;
        float ux = g->shark.vx / l, uy = g->shark.vy / l, nx = -uy, ny = ux;
        if (ny < 0) { nx = -nx; ny = -ny; }             /* n points to the belly */
#define AT(a, b) x + ux * (a) + nx * (b), y + uy * (a) + ny * (b)
        triangle(s, c, AT(-60, 0), AT(-122, -48), AT(-100, 4), 0x00586878u);
        triangle(s, c, AT(-60, 0), AT(-118, 36), AT(-100, -4), 0x00586878u);
        world_line(s, c, AT(-66, 0), AT(20, 0), 24, 0x006C8090u);
        world_line(s, c, AT(-10, 0), AT(46, 0), 32, 0x006C8090u);
        world_line(s, c, AT(-30, 16), AT(36, 20), 13, 0x00E8F0F4u);
        triangle(s, c, AT(10, -24), AT(-30, -26), AT(-34, -70), 0x00586878u);
        triangle(s, c, AT(40, -26), AT(104, -6), AT(34, 2), 0x006C8090u);
        triangle(s, c, AT(34, 4), AT(96, 30), AT(30, 30), 0x006C8090u);
        triangle(s, c, AT(34, 2), AT(92, -4), AT(40, 22), 0x00901828u);
        {
            int i;
            for (i = 0; i < 4; i++)
                triangle(s, c, AT(46 + i * 12, -2), AT(58 + i * 12, -3), AT(52 + i * 12, 10), 0x00FFFFFFu);
        }
        world_disc(s, c, AT(46, -16), 6, 0x00080C14u);
#undef AT
    }
}

/* A stack of cubes: grass on top, two of earth, then rock, each speckled. */
static void draw_cubes(const Surface *s, const Camera *c, const Block *b)
{
    int row, i, rows = (int)(b->h / CUBE);
    int ledge = b->h <= CUBE;
    if (rows > 9) rows = 9;
    for (row = 0; row < rows; row++) {
        float x = b->x, y = b->y + row * CUBE;
        uint32_t base = ledge ? (b->flash ? 0x00F0D0A0u : 0x00B08048u) :
                        row < 3 ? 0x008A5A38u : 0x00808894u;
        unsigned int seed = (unsigned int)((int)(x + 2000) * 31 + row * 977);
        world_rect(s, c, x, y, CUBE + 1, CUBE + 1, base);
        for (i = 0; i < 6; i++) {
            seed = seed * 1103515245u + 12345u;
            world_rect(s, c, x + 4 + (seed >> 8) % 44, y + 8 + (seed >> 16) % 42, 9, 9,
                       i & 1 ? (base & 0x00FEFEFEu) >> 1 : base + 0x00141414u);
        }
        world_rect(s, c, x, y + CUBE - 4, CUBE + 1, 4, (base & 0x00FEFEFEu) >> 1);
        world_rect(s, c, x + CUBE - 3, y, 3, CUBE, (base & 0x00FEFEFEu) >> 1);
        if (row == 0 && !ledge) {
            world_rect(s, c, x, y, CUBE + 1, 14, 0x0058B040u);
            world_rect(s, c, x + 8, y + 14, 10, 8, 0x0058B040u);
            world_rect(s, c, x + 36, y + 14, 12, 5, 0x0058B040u);
            world_rect(s, c, x, y, CUBE + 1, 4, 0x0088D868u);
        }
    }
}

static void draw_world(const Surface *s, const Game *g, const Camera *cam)
{
    const Theme *th = &THEME[g->stage];
    int i, j;

    if (g->stage == STAGE_SPIKES)
        draw_big_tree(s, cam, -630, 150, 1.3f, 0x00401820u, th->top);
    if (g->stage == STAGE_FOREST) {
        draw_big_tree(s, cam, -700, 220, 1.5f, 0x00102018u, 0x00206848u);
        draw_big_tree(s, cam, 700, 220, 1.5f, 0x00102018u, 0x00206848u);
        draw_big_tree(s, cam, 0, 340, 1.2f, 0x00182820u, 0x00308050u);
        for (i = -1; i <= 1; i += 2) {              /* lanterns */
            world_rect(s, cam, i * 250.0f - 4, 170, 8, 90, 0x00020814u);
            glow(s, cam, i * 250.0f, 166, 34, 0x0040E0E0u, 160);
            world_disc(s, cam, i * 250.0f, 166, 8, 0x00B0FFFFu);
        }
    }
    if (g->stage == STAGE_RAIN)                     /* broken temple columns */
        for (i = 0; i < 7; i++) {
            float x = -750.0f + i * 250, top = -150.0f + (i * 97) % 190;
            world_rect(s, cam, x - 26, top, 52, 520, 0x00284840u);
            world_rect(s, cam, x - 38, top - 18, 76, 22, 0x00386050u);
            world_rect(s, cam, x - 8, top + 4, 6, 510, 0x00183028u);
        }
    if (g->stage == STAGE_CAVE)                     /* glowing crystals */
        for (i = 0; i < 6; i++) {
            float x = -750.0f + i * 300;
            float y = game_floor_below(g, x, -200);
            triangle(s, cam, x - 16, y + 6, x + 12, y + 6, x - 6, y - 62, i & 1 ? 0x0060E0FFu : 0x00E070FFu);
            triangle(s, cam, x + 2, y + 6, x + 30, y + 6, x + 28, y - 38, i & 1 ? 0x0040A0D0u : 0x00A050C0u);
            glow(s, cam, x, y - 24, 56, i & 1 ? 0x002080A0u : 0x00803098u, 110);
        }
    if (g->stage == STAGE_DESERT)                   /* cacti */
        for (i = -1; i <= 1; i += 2) {
            float x = i * 560.0f, y = game_floor_below(g, x, -200) + 10;
            world_line(s, cam, x, y, x, y - 170, 17, 0x002E7040u);
            world_line(s, cam, x, y - 80, x - 46, y - 80, 11, 0x002E7040u);
            world_line(s, cam, x - 46, y - 80, x - 46, y - 128, 11, 0x002E7040u);
            world_line(s, cam, x, y - 106, x + 40, y - 106, 10, 0x002E7040u);
            world_line(s, cam, x + 40, y - 106, x + 40, y - 148, 10, 0x002E7040u);
        }
    if (g->stage == STAGE_BLOCKS)                   /* torches */
        for (i = -2; i <= 2; i++) {
            float x = i * 330.0f + 40, y = game_floor_below(g, x, 40);
            if (y >= KILL_Y) continue;
            world_rect(s, cam, x - 4, y - 46, 8, 46, 0x00604020u);
            glow(s, cam, x, y - 52, 34 + (g->frame / 7 + i + 2) % 4, 0x00FFA030u, 140);
            world_rect(s, cam, x - 6, y - 58, 12, 12, 0x00FFD050u);
        }
    if (g->stage == STAGE_SHIP) draw_ship(s, g, cam);
    if (g->stage == STAGE_TOWERS) {                 /* water tower */
        world_rect(s, cam, 660, -40, 12, 180, 0x00101428u);
        world_rect(s, cam, 790, -40, 12, 180, 0x00101428u);
        world_rect(s, cam, 648, -130, 166, 96, 0x00384060u);
        triangle(s, cam, 638, -130, 824, -130, 731, -186, 0x00506088u);
    }

    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (g->stage == STAGE_SHIP && b->terrain) continue;   /* part of the hull */
        if (b->hp <= 0) continue;
        if (b->crate) {
            if (b->crate == 2)
                tnt_box(s, cam, b->x + b->w / 2, b->y + b->h / 2, 0, b->flash);
            else
                wooden_box(s, cam, b->x + b->w / 2, b->y + b->h / 2, 0, b->flash);
            continue;
        }
        if (th->style == ST_CUBE) {
            draw_cubes(s, cam, b);
            continue;
        }
        if (b->bounce) {
            draw_mushroom(s, cam, b, i);
            continue;
        }
        if (b->terrain) {
            draw_terrain(s, cam, b, th->stone, th->top, th->near);
            continue;
        }
        if (th->style == ST_DECK) {
            world_rect(s, cam, b->x, b->y, b->w + 1.5f, b->h, b->flash ? 0x00F0D9A0u : th->stone);
            world_rect(s, cam, b->x, b->y, b->w + 1.5f, 11, th->top);
            world_rect(s, cam, b->x, b->y + 46, b->w + 1.5f, 6, 0x003A2008u);
            if (!b->oneway && (i & 3) == 1)
                world_disc(s, cam, b->x + 25, b->y + 80, 13, 0x00180C04u);
        } else if (th->style == ST_SHROOM) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00E0E0F0u : th->stone);
            world_rect(s, cam, b->x, b->y, b->w, 10, th->top);
            for (j = 10; j < (int)b->w - 8; j += 24)
                world_disc(s, cam, b->x + j, b->y + 6, 4.0f + (j * 7 + i) % 7, th->top);
        } else if (th->style == ST_ICE) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00BDF2F0u : th->stone);
            world_rect(s, cam, b->x, b->y + b->h * 0.55f, b->w, b->h * 0.45f, 0x00235668u);
            world_rect(s, cam, b->x, b->y, b->w, 9, th->top);
            for (j = 18; j < (int)b->w - 8; j += 40)        /* snow drips */
                world_disc(s, cam, b->x + j, b->y + 9, 4.0f + (j * 7 + i) % 5, th->top);
        } else if (th->style == ST_WOOD) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00F0D9A0u : th->stone);
            world_rect(s, cam, b->x, b->y, b->w, 8, th->top);
            if (b->w > 400) {                           /* floor boards */
                for (j = 1; j < 6; j++)
                    world_rect(s, cam, b->x, b->y + j * 42, b->w, 3, th->near);
                for (j = 0; j < (int)b->w / 90; j++)
                    world_rect(s, cam, b->x + j * 90 + (j % 3) * 14, b->y + 8 + (j % 5) * 42, 3, 34, th->near);
            }
        } else if (th->style == ST_CHAINS) {
            if (b->oneway && b->w < 70) {               /* bridge plank and ropes */
                world_line(s, cam, b->x, b->y - 62, b->x + b->w, b->y - 62, 2.5f, 0x00B08858u);
                world_line(s, cam, b->x + b->w / 2, b->y - 62, b->x + b->w / 2, b->y, 1.5f, 0x00806040u);
                world_rect(s, cam, b->x + 2, b->y, b->w - 4, b->h, b->flash ? 0x00F0D9A0u : 0x00885828u);
                world_rect(s, cam, b->x + 2, b->y, b->w - 4, 6, 0x00C08848u);
                continue;
            }
            if (b->oneway) {
                draw_chain(s, cam, b->x + 14, b->y);
                draw_chain(s, cam, b->x + b->w - 14, b->y);
            }
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00F0E0E8u : th->stone);
            world_rect(s, cam, b->x, b->y, b->w, 8, th->top);
            for (j = 8; j < (int)b->w - 4; j += 18)
                world_disc(s, cam, b->x + j, b->y + 3, 5.0f + (j * 5 + i) % 6, th->top);
            for (j = 16; j < (int)b->w - 8; j += 28)        /* spikes underneath */
                world_line(s, cam, b->x + j, b->y + b->h, b->x + j, b->y + b->h + 10, 3.0f, th->stone);
        } else if (th->style == ST_STEEL) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00E0F0FFu : th->stone);
            if (b->belt != 0) {                             /* moving treads */
                float off = fmodf(g->frame * b->belt + 4000.0f, 36.0f);
                for (j = 0; j < (int)(b->w / 36); j++)
                    world_rect(s, cam, b->x + j * 36 + off, b->y, 18, 7, th->top);
                for (j = 24; j < (int)b->w; j += 90)
                    world_disc(s, cam, b->x + j, b->y + 26, 12, 0x003A4666u);
            } else {                                        /* lift with a light */
                world_rect(s, cam, b->x + 24, b->y + b->h / 2 - 3, b->w - 48, 6, 0x00BFEAFFu);
                glow(s, cam, b->x + b->w / 2, b->y + b->h / 2, 44, 0x003FA8FFu, 150);
            }
        } else {                                    /* dark stone, mossy top */
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00E0E0F0u : th->stone);
            if (b->w > 60 && b->x > -960 && b->x + b->w < 960 && b->y > -200) {
                world_rect(s, cam, b->x - 4, b->y, b->w + 8, 8, th->top);
                for (j = 12; j < (int)b->w - 8; j += 34)
                    world_disc(s, cam, b->x + j, b->y + 4, 5.0f + (j * 7 + i * 3) % 8, th->top);
            }
            for (j = 24; j < (int)b->w - 34; j += 96)       /* a few bricks */
                if (b->h > 70)
                    world_rect(s, cam, b->x + j + (i * 17) % 30, b->y + 34 + (j * 13) % 34,
                               26, 11, th->near);
        }
        if (b->hp <= 40) {                                  /* about to break */
            world_line(s, cam, b->x + b->w * 0.3f, b->y, b->x + b->w * 0.5f,
                       b->y + b->h * 0.6f, 1.5f, 0x000B1228u);
            world_line(s, cam, b->x + b->w * 0.5f, b->y + b->h * 0.6f,
                       b->x + b->w * 0.72f, b->y + b->h, 1.5f, 0x000B1228u);
        }
    }
    for (i = 0; i < g->nspikes; i++) {
        const Spike *k = &g->spike[i];
        if (k->fall) {                              /* stalactite */
            float shk = k->t > 0 ? (float)((k->t & 2) * 3 - 3) : 0;
            triangle(s, cam, k->x + shk, k->y, k->x + k->w + shk, k->y,
                     k->x + k->w * 0.5f + shk, k->y + k->h, 0x00706080u);
            triangle(s, cam, k->x + 8 + shk, k->y, k->x + 22 + shk, k->y,
                     k->x + k->w * 0.45f + shk, k->y + k->h * 0.8f, 0x009888A8u);
            continue;
        }
        draw_spikes(s, cam, k, k->crush ? 0x00262C36u : th->stone);
    }
    for (i = 0; i < MAX_LOOSE; i++)
        if (g->loose[i].live) {
            if (g->loose[i].ice) {              /* a lump of the floe */
                const Loose *l = &g->loose[i];
                float ca = cosf(l->ang), sa = sinf(l->ang), h = CRATE / 2;
                world_square(s, cam, l->x, l->y, ca, sa, h + 2, h * 0.8f + 2, 0x00245870u);
                world_square(s, cam, l->x, l->y, ca, sa, h, h * 0.8f, 0x008CD4E8u);
                world_square(s, cam, l->x - 6, l->y - 8, ca, sa, h * 0.55f, h * 0.2f, 0x00E8FCFFu);
            } else if (g->loose[i].tnt)
                tnt_box(s, cam, g->loose[i].x, g->loose[i].y, g->loose[i].ang + 0.001f, 0);
            else
                wooden_box(s, cam, g->loose[i].x, g->loose[i].y, g->loose[i].ang + 0.001f, 0);
        }

    for (i = 0; i < g->nsnakes; i++) {
        const Snake *sn = &g->snake[i];
        float d = sn->vx < 0 ? -1.0f : 1.0f;
        float k = sn->big ? 3.0f : 1.0f;
        uint32_t skin = sn->big ? 0x00AED434u : i & 1 ? 0x009BD24Au : 0x00C9B23Au;
        Vec pt[12];
        int n;
        if (sn->hp <= 0 || sn->life <= 0) continue;
        for (n = 0; n < 12; n++)
            pt[n] = to_screen(s, cam, sn->x - d * n * 7.4f * k,
                              sn->y - 7 * k + sinf(g->frame * 0.22f + i - n * 0.75f) * 4.2f * k *
                              (n ? 1 : 0.3f));
        for (n = 11; n > 0; n--)
            capsule(s, pt[n], pt[n - 1], (n > 8 ? 6.6f - (n - 8) * 1.1f : 6.6f) * k * cam->zoom, skin);
        disc(s, pt[0].x + d * 3 * k * cam->zoom, pt[0].y - 1.5f * k * cam->zoom, 9.0f * k * cam->zoom, skin);
        {   /* the tongue flicks out and forks */
            float out = (g->frame / 9 + i) % 3 ? 7.0f : 2.0f;
            float hx = sn->x + d * 11 * k, hy = sn->y - 8 * k;
            world_line(s, cam, hx, hy, hx + d * out * k, hy, 0.9f * k, 0x00F06070u);
            world_line(s, cam, hx + d * out * k, hy, hx + d * (out + 4) * k, hy - 3 * k, 0.8f * k, 0x00F06070u);
            world_line(s, cam, hx + d * out * k, hy, hx + d * (out + 4) * k, hy + 3 * k, 0.8f * k, 0x00F06070u);
        }
        world_disc(s, cam, sn->x + d * 6 * k, sn->y - 12 * k, 1.8f * k, 0x00182008u);
        if (sn->big) {
            world_rect(s, cam, sn->x - 30, sn->y - 74, 60, 7, 0x00101410u);
            world_rect(s, cam, sn->x - 29, sn->y - 73, 58.0f * sn->hp / 110, 5, 0x00FF4050u);
        }
    }

    for (i = 0; i < g->nsaws; i++) {
        const Saw *w = &g->saw[i];
        float a = g->frame * 0.22f;
        for (j = 0; j < 12; j++) {
            float t = a + j * 0.5236f;
            world_line(s, cam, w->x + cosf(t) * w->r * 0.7f, w->y + sinf(t) * w->r * 0.7f,
                       w->x + cosf(t + 0.25f) * w->r, w->y + sinf(t + 0.25f) * w->r,
                       5.0f, 0x00C9D2E0u);
        }
        world_disc(s, cam, w->x, w->y, w->r * 0.78f, 0x008D97AAu);
        world_disc(s, cam, w->x, w->y, w->r * 0.3f, 0x00333A4Cu);
        world_disc(s, cam, w->x + cosf(a) * w->r * 0.5f, w->y + sinf(a) * w->r * 0.5f, 6, 0x00333A4Cu);
    }
}

/* The giant spiked ball, and the black hole: both drawn over the fighters. */
static void draw_monsters(const Surface *s, const Game *g, const Camera *cam)
{
    int i;
    if (g->ball.warn > 0 && (g->ball.warn / 8) & 1) {   /* which side it comes from */
        int x = g->ball.count & 1 ? s->w / 9 : s->w - s->w / 9;
        draw_text(s, x, s->h / 2, s->h / 45, "!", 0x00FF3048u);
    }
    if (g->ball.on) {
        float x = g->ball.x, y = GROUND_Y - BALL_R, a = x / BALL_R;
        for (i = 0; i < 20; i++) {
            float t = a + i * 0.31416f;
            triangle(s, cam, x + cosf(t - 0.09f) * (BALL_R - 20), y + sinf(t - 0.09f) * (BALL_R - 20),
                     x + cosf(t + 0.09f) * (BALL_R - 20), y + sinf(t + 0.09f) * (BALL_R - 20),
                     x + cosf(t) * (BALL_R + 14), y + sinf(t) * (BALL_R + 14), 0x00040A1Cu);
        }
        world_disc(s, cam, x, y, BALL_R - 16, 0x00040A1Cu);
        world_disc(s, cam, x + cosf(a) * 80, y + sinf(a) * 80, 26, 0x000C1630u);
        world_disc(s, cam, x - cosf(a) * 110, y - sinf(a) * 110, 16, 0x000C1630u);
    }
    if (g->hole.t > 0) {
        float x = g->hole.x, y = g->hole.y;
        glow(s, cam, x, y, 120, 0x008040E0u, 170);
        for (i = 0; i < 24; i++) {                  /* spiral arms */
            float t = i * 0.8f - g->frame * 0.25f, rr = 26 + i * 4.0f;
            world_disc(s, cam, x + cosf(t) * rr, y + sinf(t) * rr, 8.0f - i * 0.25f, 0x00B070FFu);
        }
        world_disc(s, cam, x, y, 34, 0x00020006u);
    }
}

/* A death paints the fighter's colour: a gush of blobs that breaks apart. */
static void draw_splat(const Surface *s, const Game *g, const Camera *cam, int who)
{
    float dx = g->splat[who].dx, dy = g->splat[who].dy;
    int t = g->splat[who].t, fell = g->splat[who].fell, i, pass;
    uint32_t col = g->splat[who].color, dark = (col >> 2) & 0x003F3F3Fu;
    float big = (fell ? 46.0f : 24.0f), grow = t < 12 ? t / 12.0f : 1.0f;
    Vec o;

    if (t <= 0 || t > 80) return;
    o = to_screen(s, cam, g->splat[who].x, g->splat[who].y);
    o.x = fminf(fmaxf(o.x, 0), (float)s->w);    /* burst from the screen's edge */
    o.y = fminf(fmaxf(o.y, 0), (float)s->h);
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < 16; i++) {
            float side = (float)((i * 3 + who) % 5 - 2) * 0.17f;
            float far = i * big * 0.42f * grow + (t > 12 ? (t - 12) * (i % 5) * 0.9f : 0);
            float r = big * (1.0f - i * 0.045f) - (t > 16 ? (t - 16) * (0.35f + (i * 7 % 5) * 0.28f) : 0);
            float x, y;
            if (r < 1.0f) continue;
            x = o.x + (dx * far - dy * side * big * (1 + i * 0.07f)) * cam->zoom;
            y = o.y + (dy * far + dx * side * big * (1 + i * 0.07f)) * cam->zoom;
            if (pass == 0) disc(s, x + 7, y + 9, r * cam->zoom, dark);
            else           disc(s, x, y, r * cam->zoom * 0.92f, col);
        }
}


/* The main menu: a quiet moonlit night, candles flickering. */
/* One fighter standing at a screen point, for the lobby. */
void render_figure(const Surface *s, float x, float y, float k, uint32_t color,
                   int hat, int face, float t)
{
    Camera c = { 0, 0, k };
    Player pl;
    Vec zero = to_screen(s, &c, 0, 0);
    int i;
    memset(&pl, 0, sizeof(pl));
    pl.x = (x - zero.x) / k;
    pl.y = (y - zero.y) / k;
    pl.dir = 1; pl.grounded = 1; pl.hp = 100;
    pl.color = color; pl.hat = hat; pl.face = face; pl.anim = t;
    game_pose(&pl, pl.p);
    for (i = 0; i < SCARF; i++) pl.scarf[i] = pl.p[P_CHEST];
    draw_player(s, &pl, &c, -1, -2);
}

void draw_quad(const Surface *s, const Vec v[4], uint32_t c);

/* His mark: a horned dragon mask in purple on black. */
static void emblem(const Surface *s, float cx, float cy, float u)
{
    static const signed char Q[][9] = {     /* four corners, then the shade */
        { -10,-40, -86,-122, -92,-122, -40,-26, 0 },    /* great horns */
        { -40,-26, -92,-122, -74,-52, -52,-14, 1 },
        { -52,-14, -112,-34, -70,2, -50,8, 0 },         /* side fins */
        { 0,-58, -18,-36, 0,-16, 0,-58, 0 },            /* crest */
        { -14,-34, -54,-16, -42,6, 0,-10, 1 },          /* brow */
        { -54,-16, -50,30, -24,44, -20,4, 0 },          /* cheek */
        { -20,0, -26,46, 0,92, 0,-10, 0 },              /* snout */
        { -44,38, -58,76, -22,58, -24,44, 1 },          /* jaw spikes */
        { -44,-6, -14,6, -20,18, -38,10, 2 },           /* eyes */
        { -12,62, -6,66, -4,76, -10,70, 2 },            /* nostrils */
    };
    static const uint32_t SHADE[3] = { 0x00B048F0u, 0x007820C0u, 0x000A0714u };
    int i, j, side;
    for (side = -1; side <= 1; side += 2)
        for (i = 0; i < 10; i++) {
            Vec v[4];
            for (j = 0; j < 4; j++) {
                v[j].x = cx + side * Q[i][j * 2] * u;
                v[j].y = cy + Q[i][j * 2 + 1] * u;
            }
            draw_quad(s, v, SHADE[(int)Q[i][8]]);
        }
}

/* The maker's screen: his name, and a fighter waving hello. */
void render_splash(const Surface *s, int t)
{
    float k = s->h / 720.0f;
    float in = t < 40 ? 1.0f - (1.0f - t / 40.0f) * (1.0f - t / 40.0f) : 1.0f;
    int x0 = (s->w - (int)(NAME_W * k)) / 2, y0 = (int)((462 + (1 - in) * 80) * k), x, y;
    int fade = t < 30 ? t * 256 / 30 : t > SPLASH_TIME - 30 ? (SPLASH_TIME - t) * 256 / 30 : 256;
    int half = (int)(360 * k * in);
    fill_rect(s, 0, 0, s->w, s->h, 0x000A0714u);
    emblem(s, s->w * 0.5f, 225 * k, 1.75f * k * (0.6f + 0.4f * in));
    fill_rect(s, s->w / 2 - half, (int)(428 * k), s->w / 2 + half, (int)(433 * k), 0x008A30D0u);
    fill_rect(s, s->w / 2 - half, (int)(590 * k), s->w / 2 + half, (int)(595 * k), 0x008A30D0u);
    for (y = 0; y < (int)(NAME_H * k); y++)
        for (x = 0; x < (int)(NAME_W * k); x++) {
            int a = name_alpha[(int)(y / k) * NAME_W + (int)(x / k)];
            if (a && y0 + y < s->h && x0 + x >= 0 && x0 + x < s->w) {
                int v = 0x0A + ((0xF5 * a) >> 8);
                s->px[(long)(y0 + y) * s->w + x0 + x] = (uint32_t)v << 16 | (uint32_t)v << 8 | (uint32_t)v;
            }
        }
    draw_text(s, s->w / 2, (int)(630 * k), (int)(4 * k), "PRESENTS", 0x00FFD83Du);
    if (fade < 256)
        for (y = 0; y < s->h; y++) {
            uint32_t *row = s->px + (long)y * s->w;
            for (x = 0; x < s->w; x++)
                row[x] = ((((row[x] & 0x00FF00FFu) * fade) >> 8) & 0x00FF00FFu) |
                         ((((row[x] & 0x0000FF00u) * fade) >> 8) & 0x0000FF00u);
        }
}

/* The menu room: one quiet colour lit from the middle, big soft shapes
   drifting through it, and a solid ledge. */
static void paint_room(const Surface *s, int hz)
{
    int x, y;
    float cx = s->w * 0.5f, cy = s->h * 0.42f, rx = 1.0f / (s->w * 0.62f), ry = 1.0f / (s->h * 0.8f);
    for (y = 0; y < s->h; y++)
        for (x = 0; x < s->w; x++) {
            float dx = (x - cx) * rx, dy = (y - cy) * ry, q = 1.0f - dx * dx - dy * dy;
            int a = q > 0 ? (int)(q * 256.0f) : 0;
            s->px[(long)y * s->w + x] =
                (uint32_t)((0x1C + ((0x46 - 0x1C) * a >> 8)) << 16 |
                           (0x14 + ((0x3A - 0x14) * a >> 8)) << 8 |
                           (0x3C + ((0x86 - 0x3C) * a >> 8)));
        }
    (void)hz;
}

void render_room(const Surface *s, const Game *g, const Camera *cam)
{
    float t = (float)g->frame, k = s->h / 720.0f;
    int hz = (int)to_screen(s, cam, 0, ROOM_FLOOR).y, i;
    Surface to;

    if (store_begin(s, &to, NSTAGES + 1)) paint_room(&to, hz);
    store_show(s);

    for (i = 0; i < 14; i++) {
        float x = fmodf(i * 367.0f + t * (0.25f + (i % 3) * 0.12f), 1500.0f) - 110;
        float y = 90 + (i * 197) % 470 + sinf(t * 0.012f + i * 2) * 26;
        soft_disc(s, x * s->w / 1280.0f, y * k, (22 + (i * 13) % 46) * k,
                  i % 3 ? 0x007C6CD8u : 0x0050B8D0u, 46, 1);
    }
    fill_rect(s, 0, hz, s->w, s->h, 0x000C0A1Au);
    fill_rect(s, 0, hz, s->w, (int)(hz + 7 * k), 0x00B8B0E0u);
}

/* The walking fighter, drawn after the furniture so he stands in front. */
void render_actor(const Surface *s, const Game *g, const Camera *cam)
{
    draw_player(s, &g->pl[0], cam, -1, -2);
}

Vec render_point(const Surface *s, const Camera *cam, float x, float y)
{
    return to_screen(s, cam, x, y);
}

void draw_box(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c)
{
    fill_rect(s, x0, y0, x1, y1, c);
}

void draw_quad(const Surface *s, const Vec v[4], uint32_t c)
{
    fill_quad(s, v, c);
}

void draw_disc(const Surface *s, float x, float y, float r, uint32_t c)
{
    disc(s, x, y, r, c);
}

/* Darkens what is behind, so panels float over the scenery. */
void draw_shade(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c, int a)
{
    int x, y;
    uint32_t crb = c & 0x00FF00FFu, cg = c & 0x0000FF00u;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        for (x = x0; x < x1; x++) {
            uint32_t d = row[x];
            row[x] = ((((d & 0x00FF00FFu) * (256 - a) + crb * a) >> 8) & 0x00FF00FFu) |
                     ((((d & 0x0000FF00u) * (256 - a) + cg * a) >> 8) & 0x0000FF00u);
        }
    }
}

void draw_line(const Surface *s, float x0, float y0, float x1, float y1, float r, uint32_t c)
{
    Vec a = { x0, y0 }, b = { x1, y1 };
    capsule(s, a, b, r, c);
}

/* Rounded letters: drop shadow, dark rim, then a two-tone fill. */
static void lettering(const Surface *s, float x, int y, int cap, const char *str, uint32_t c)
{
    int e = cap / 14 + 1;
    glyphs(s, x + e, y + e, cap, str, 0x00020308u, 0, 1);
    glyphs(s, x, y, cap, str, 0x000C1020u, 0, 1);
    glyphs(s, x, y, cap, str, c, 1, 0);
}

/* Name tags and scores repeat every frame, so small strings are drawn once
   and kept: colour already weighted, with coverage in the top byte. */
#define CACHE_N 24
#define CACHE_W 320
#define CACHE_H 80
typedef struct {
    char str[28];
    int cap, w, h;
    uint32_t color, used, px[CACHE_W * CACHE_H];
} Label;

void draw_text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c)
{
    static Label cache[CACHE_N];
    static uint32_t black[CACHE_W * CACHE_H], white[CACHE_W * CACHE_H], clock;
    int cap = px * 8, e = cap / 14 + 1, pad = e + cap / 6 + 2, n = 0, i, j, w, h, x0, y0;
    int width = str_width(str, cap);
    Label *l = 0, *old = &cache[0];

    if (width > s->w * 88 / 100) {          /* never run off the screen */
        cap = cap * (s->w * 88 / 100) / width;
        e = cap / 14 + 1; pad = e + cap / 6 + 2;
        width = str_width(str, cap);
    }

    while (str[n]) n++;
    w = width + pad * 2 + e;
    h = cap + cap / 4 + pad * 2 + e * 2;
    if (cap > 40 || n >= 28 || w > CACHE_W || h > CACHE_H || cap <= 0) {
        lettering(s, cx - width * 0.5f, y, cap, str, c);    /* big: draw direct */
        return;
    }
    for (i = 0; i < CACHE_N; i++) {
        Label *k = &cache[i];
        if (k->cap == cap && k->color == c) {
            for (j = 0; j <= n && k->str[j] == str[j]; j++) ;
            if (j > n) { l = k; break; }
        }
        if (k->used < old->used) old = k;
    }
    if (!l) {                   /* drawn over black and over white: the
                                   difference tells how see-through each dot is */
        Surface b = { black, w, h }, a = { white, w, h };
        l = old;
        for (i = 0; i < w * h; i++) { black[i] = 0; white[i] = 0x00FFFFFFu; }
        lettering(&b, (float)pad, pad, cap, str, c);
        lettering(&a, (float)pad, pad, cap, str, c);
        for (i = 0; i < w * h; i++) {
            int through = (int)((white[i] >> 8) & 255) - (int)((black[i] >> 8) & 255);
            int cover = 255 - (through < 0 ? 0 : through);
            l->px[i] = (black[i] & 0x00FFFFFFu) | ((uint32_t)cover << 24);
        }
        for (j = 0; j <= n; j++) l->str[j] = str[j];
        l->cap = cap; l->color = c; l->w = w; l->h = h;
    }
    l->used = ++clock;
    x0 = cx - width / 2 - pad;
    y0 = y - pad;
    for (j = 0; j < l->h; j++) {
        const uint32_t *src = l->px + j * l->w;
        uint32_t *row;
        if (y0 + j < 0 || y0 + j >= s->h) continue;
        row = s->px + (long)(y0 + j) * s->w;
        for (i = 0; i < l->w; i++) {
            uint32_t v = src[i], a = v >> 24, d, t;
            if (!a || x0 + i < 0 || x0 + i >= s->w) continue;
            if (a == 255) { row[x0 + i] = v & 0x00FFFFFFu; continue; }
            d = row[x0 + i];
            t = 255 - a;
            row[x0 + i] = (v & 0x00FFFFFFu) +
                          ((((d & 0x00FF00FFu) * t) >> 8) & 0x00FF00FFu) +
                          ((((d & 0x0000FF00u) * t) >> 8) & 0x0000FF00u);
        }
    }
}

static void text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c)
{
    draw_text(s, cx, y, px, str, c);
}

/* The dragon: bat wings on bones, a tapering neck and tail, horns, jaws
   that open when it breathes. It flashes white when shot. */
static void draw_dragon(const Surface *s, const Game *g, const Camera *c)
{
    Vec d = game_dragon(g);
    float f = game_dragon_face(g), t = (float)g->frame, flap = sinf(t * 0.17f) * 52;
    int hurt = g->drg_hurt > 3, inhale = game_dragon_inhale(g), i, w;
    int age = (g->round_t - g->ev_at) % 120, open = age >= 75 && age < 115 ? 16 : inhale ? 7 : 2;
    uint32_t skin = hurt ? 0x00FFFFFFu : 0x00A8262Eu, dark = hurt ? 0x00E0E0E0u : 0x006A121Cu;
    uint32_t belly = hurt ? 0x00FFFFFFu : 0x00E8A848u, wing = hurt ? 0x00E8E8E8u : 0x00481020u;
#define DX(v) (d.x + f * (v))
#define TRI(ax, ay, bx, by, cx_, cy_, col) \
    triangle(s, c, DX(ax), d.y + (ay), DX(bx), d.y + (by), DX(cx_), d.y + (cy_), col)

    for (w = 0; w < 2; w++) {                   /* far wing first, then near */
        float ox = w ? 4.0f : -22.0f, lift = w ? flap : flap * 0.8f;
        uint32_t col = w ? wing : dark;
        if (w == 1) {                           /* the body goes between them */
            for (i = 16; i >= 0; i--) {         /* tail */
                float u = i / 16.0f, y = d.y + sinf(t * 0.11f - i * 0.45f) * 16 * u + u * 14;
                world_disc(s, c, DX(-30 - i * 9.5f), y, 24 - 20 * u, skin);
                if (i % 3 == 1) triangle(s, c, DX(-24 - i * 9.5f), y - 20 + 17 * u,
                                         DX(-38 - i * 9.5f), y - 20 + 17 * u,
                                         DX(-40 - i * 9.5f), y - 34 + 24 * u, dark);
            }
            TRI(-182, 8, -205, -10, -196, 30, dark);                /* tail blade */
            for (i = 0; i <= 8; i++)            /* chest to neck */
                world_disc(s, c, DX(-28 + i * 7.0f), d.y + (i > 5 ? 0 : 3), 32 - i * 1.4f, skin);
            for (i = 0; i <= 6; i++)
                world_disc(s, c, DX(24 + i * 8.0f), d.y - i * 5.0f, 21 - i * 1.1f, skin);
            for (i = 0; i < 7; i++)
                world_disc(s, c, DX(-22 + i * 11.0f), d.y + 17 - (i > 4 ? (i - 4) * 9 : 0),
                           14 - i, belly);
            for (i = 0; i < 4; i++)             /* spines */
                TRI(-20 + i * 17, -26 - i * 3, -6 + i * 17, -28 - i * 4, -18 + i * 17, -46 - i * 3, dark);
            TRI(-18, 24, 2, 22, -16, 52, dark);                     /* legs */
            TRI(18, 22, 34, 18, 26, 46, dark);
        }
        /* wing: arm up to the wrist, three fingers, skin between them */
        TRI(ox, -12, ox - 26, -62 - lift, ox - 120, -52 - lift * 1.2f, col);
        TRI(ox, -12, ox - 120, -52 - lift * 1.2f, ox - 82, -16 - lift * .45f, col);
        TRI(ox, -12, ox - 82, -16 - lift * .45f, ox - 58, 2 - lift * .15f, col);
        TRI(ox, -12, ox - 26, -62 - lift, ox + 24, -16, col);
        world_line(s, c, DX(ox), d.y - 12, DX(ox - 26), d.y - 62 - lift, 7, skin);
        world_line(s, c, DX(ox - 26), d.y - 62 - lift, DX(ox - 120), d.y - 52 - lift * 1.2f, 5, skin);
        world_line(s, c, DX(ox - 26), d.y - 62 - lift, DX(ox - 82), d.y - 16 - lift * .45f, 4, skin);
    }
    /* head */
    TRI(68, -46, 52, -40, 34, -74, 0x00F0E4C8u);                    /* horns */
    TRI(82, -48, 68, -44, 58, -72, 0x00F0E4C8u);
    TRI(66, -20, 126, -8 + open, 70, -6 + open, dark);              /* lower jaw */
    if (open > 4) TRI(74, -22, 122, -20, 118, -10 + open, 0x00FF9020u);
    world_disc(s, c, DX(74), d.y - 34, 21, skin);
    TRI(70, -52, 132, -28, 72, -18, skin);                          /* snout */
    for (i = 0; i < 4; i++)
        TRI(88 + i * 10, -22, 94 + i * 10, -22, 91 + i * 10, -13, 0x00FFFFFFu);
    TRI(70, -44, 90, -40, 76, -33, 0x00FFD820u);                    /* mean eye */
    world_disc(s, c, DX(81), d.y - 39, 2.6f, 0x00100408u);
    world_disc(s, c, DX(121), d.y - 30, 2.4f, 0x00200408u);
    if (inhale) glow(s, c, DX(106), d.y - 12, 20 + (age - 30) * 1.1f, 0x00FF8020u, 190);
    if (g->drg_hp < DRAGON_HP) {                                    /* how much is left */
        world_rect(s, c, d.x - 61, d.y - 124, 122, 10, 0x00100408u);
        world_rect(s, c, d.x - 58, d.y - 122, 116 * g->drg_hp / (float)DRAGON_HP, 6, 0x00FF5040u);
    }
#undef DX
#undef TRI
}

/* A bundle of dynamite; once it lands it counts you down. */
static void draw_bombs(const Surface *s, const Camera *c, const Game *g)
{
    int i, k;
    for (i = 0; i < MAX_BOMBS; i++) {
        float x = g->bomb[i].x, y = g->bomb[i].y;
        int t = g->bomb[i].t, left = 3 - (t ? (t - 1) / BOMB_COUNT : 0);
        int blink;
        if (!g->bomb[i].live) continue;
        if (left < 1) left = 1;
        blink = t && (t / (left * 4)) & 1;
        for (k = -1; k <= 1; k++) {
            world_rect(s, c, x + k * 20 - 11, y - 60, 22, 60, 0x00501018u);
            world_rect(s, c, x + k * 20 - 8, y - 57, 16, 54, blink ? 0x00FFF0F0u : 0x00E83840u);
            world_rect(s, c, x + k * 20 - 5, y - 54, 4, 46, 0x00FF8088u);
            world_rect(s, c, x + k * 20 - 8, y - 66, 16, 8, 0x00B0A890u);
        }
        world_rect(s, c, x - 34, y - 39, 68, 20, 0x00241C30u);
        {
            Vec m = to_screen(s, c, x, y - 29);
            int px = s->h / 270 < 1 ? 1 : s->h / 270;
            text(s, (int)m.x, (int)m.y - 4 * px, px, "TNT", 0x00FFE05Au);
        }
        world_line(s, c, x, y - 66, x + 12, y - 86, 4, 0x00D8C8A0u);
        glow(s, c, x + 12, y - 86, 17 + (g->frame + i) % 5, 0x00FFC040u, 200);
        if (t) {                                            /* 3... 2... 1... */
            char n[2] = { (char)('0' + left), 0 };
            int in = (t - 1) % BOMB_COUNT, px = s->h / 90 + (in < 8 ? (8 - in) / 2 : 0);
            Vec m = to_screen(s, c, x, y - 134);
            text(s, (int)m.x + 3, (int)m.y - 4 * px + 3, px, n, 0x00200810u);
            text(s, (int)m.x, (int)m.y - 4 * px, px, n, left == 1 ? 0x00FF4040u : 0x00FFE05Au);
        }
    }
}

/* A hanging tendril: thick at the root, swaying more towards the tip. */
static void strand(const Surface *s, float x, float y, float dx, float dy, float sway,
                   float phase, float r, uint32_t c)
{
    float px = x, py = y;
    int i;
    for (i = 1; i <= 6; i++) {
        float u = i / 6.0f;
        float nx = x + dx * u + sinf(phase - u * 3.0f) * sway * u;
        float ny = y + dy * u + cosf(phase * 0.8f - u * 2.0f) * sway * 0.4f * u;
        draw_line(s, px, py, nx, ny, r * (1.0f - 0.75f * u), c);
        px = nx; py = ny;
    }
}

/* The ghost girl of green light, red light: hair to us, or eyes. */
static void draw_ghost(const Surface *s, const Game *g, const Camera *cam)
{
    float k = s->h / 520.0f, f = (float)g->frame;
    float cx = s->w / 2 + sinf(f * 0.021f) * 60 * k;
    float cy = (118 + sinf(f * 0.06f) * 8) * k, turn, w, wild;
    int phase = g->lights.phase, i, face;
    uint32_t aura = phase == L_RED ? 0x00FF1830u : phase == L_TURN ? 0x00FFC830u : 0x0050D8FFu;
    uint32_t dress = phase == L_RED ? 0x00E8C8D8u : 0x00E4F0FFu;
    uint32_t shade = phase == L_RED ? 0x00B07890u : 0x0098B4E0u;
    uint32_t hair = 0x00141020u, gloss = phase == L_RED ? 0x00702040u : 0x00384878u;

    /* 0 back, 1 front; she thins to an edge halfway through a turn */
    turn = phase == L_RED ? 1.0f : phase == L_TURN ? g->lights.t / (float)g->lights.len :
           (g->lights.t < 12 && g->round_t > 200 ? 1.0f - g->lights.t / 12.0f : 0.0f);
    face = turn > 0.5f;
    w = (0.25f + 0.75f * fabsf(1.0f - 2.0f * turn)) * k;
    wild = phase == L_RED ? 2.2f : phase == L_TURN ? 3.0f : 1.0f;

    if (phase == L_RED) {                       /* the whole world blushes */
        int e = s->h / 30;
        for (i = 0; i < 3; i++) {
            int d = e * (i + 1) / 2;
            draw_shade(s, 0, 0, s->w, d, 0x00D00820u, 46);
            draw_shade(s, 0, s->h - d, s->w, s->h, 0x00D00820u, 46);
            draw_shade(s, 0, 0, d, s->h, 0x00D00820u, 46);
            draw_shade(s, s->w - d, 0, s->w, s->h, 0x00D00820u, 46);
        }
    }
    for (i = 0; i < 3; i++)                     /* aura */
        soft_disc(s, cx, cy + 4 * k, (112 - i * 26 + sinf(f * 0.09f + i) * 5) * k, aura,
                  28 + i * 14, 0);
    for (i = 0; i < 12; i++) {                  /* wisps circling her */
        float a = f * 0.025f * (phase == L_RED ? 2.4f : 1.0f) + i * 0.524f;
        float x = cx + cosf(a) * (74 + (i % 3) * 14) * k;
        float y = cy + sinf(a * 1.3f + i) * 30 * k + sinf(a) * 24 * k;
        soft_disc(s, x, y, (6 + i % 3 * 2) * k, aura, 90, 0);
        draw_disc(s, x, y, (1.6f + i % 2) * k, 0x00FFFFFFu);
    }
    for (i = -4; i <= 4; i++)                   /* long hair behind */
        strand(s, cx + i * 7 * w, cy - 34 * k, i * (7 + 4 * wild) * w,
               (phase == L_RED ? 52 - abs(i) * 8 : 76 - abs(i) * 4) * k,
               7 * wild * k, f * 0.11f + i * 0.9f, 8 * k, hair);

    {   /* the dress: two layers, ending in tatters */
        Vec q[4] = { { cx - 19 * w, cy - 6 * k }, { cx + 19 * w, cy - 6 * k },
                     { cx + 46 * w, cy + 62 * k }, { cx - 46 * w, cy + 62 * k } };
        Vec in[4] = { { cx - 9 * w, cy - 4 * k }, { cx + 9 * w, cy - 4 * k },
                      { cx + 24 * w, cy + 62 * k }, { cx - 24 * w, cy + 62 * k } };
        for (i = -3; i <= 3; i++)
            strand(s, cx + i * 13 * w, cy + 58 * k, i * 4 * w, (30 + (i & 1) * 12) * k,
                   8 * k, f * 0.14f + i, 9 * k, i & 1 ? shade : dress);
        draw_quad(s, q, shade);
        for (i = 0; i < 4; i++) q[i].x = cx + (q[i].x - cx) * 0.86f;
        draw_quad(s, q, dress);
        draw_quad(s, in, 0x00FFFFFFu);
        draw_line(s, cx - 20 * w, cy + 14 * k, cx + 20 * w, cy + 14 * k, 4 * k,
                  phase == L_RED ? 0x00C01830u : 0x00E8456Au);           /* sash */
        strand(s, cx + 12 * w, cy + 15 * k, 26 * w, 34 * k, 10 * k, f * 0.16f, 5 * k,
               phase == L_RED ? 0x00C01830u : 0x00E8456Au);
    }
    for (i = -1; i <= 1; i += 2) {              /* sleeves and thin pale hands */
        float lift = phase == L_RED ? -18.0f : sinf(f * 0.08f + i) * 8;
        float hx = cx + i * 60 * w, hy = cy + (20 + lift) * k;
        int n;
        draw_line(s, cx + i * 16 * w, cy + 2 * k, cx + i * 40 * w, cy + (16 + lift * 0.6f) * k, 10 * k, dress);
        draw_line(s, cx + i * 40 * w, cy + (16 + lift * 0.6f) * k, hx, hy, 4 * k, 0x00F4ECF0u);
        for (n = -1; n <= 1; n++)
            draw_line(s, hx, hy, hx + i * 10 * w, hy + (n * 5 + 3) * k, 1.6f * k, 0x00F4ECF0u);
    }

    draw_disc(s, cx, cy - 30 * k, 32 * (w + k) / 2, hair);
    if (face) {
        draw_disc(s, cx, cy - 24 * k, 23 * w, 0x00F8F0F4u);
        for (i = -1; i <= 1; i += 2) {          /* curtains of hair and a fringe */
            strand(s, cx + i * 24 * w, cy - 40 * k, i * 6 * w, 66 * k, 5 * k * wild, f * 0.1f + i, 10 * k, hair);
            strand(s, cx + i * 4 * w, cy - 54 * k, i * 22 * w, 20 * k, 1 * k, f * 0.1f, 8 * k, hair);
            strand(s, cx + i * 2 * w, cy - 52 * k, i * 5 * w, 24 * k, 1 * k, f * 0.13f, 5 * k, hair);
        }
        for (i = -1; i <= 1; i += 2) {
            float ex = cx + i * 10 * w, ey = cy - 24 * k;
            draw_disc(s, ex, ey, 7 * w, 0x00300010u);
            soft_disc(s, ex, ey, (9 + (g->frame / 3) % 3) * k, 0x00FF1020u, 110, 0);
            draw_disc(s, ex, ey, 4.2f * w, 0x00FF2838u);
            draw_disc(s, ex, ey, 1.6f * w, 0x00FFF0F0u);
            draw_line(s, ex - i * 7 * w, ey - 8 * k, ex + i * 7 * w, ey - 13 * k, 1.8f * k, hair);
            draw_line(s, ex, ey + 6 * k, ex - i * 1 * w, ey + 17 * k, 1.2f * k, 0x00C05068u);
            draw_disc(s, cx + i * 15 * w, cy - 12 * k, 3.4f * w, 0x00F0B8C4u);
        }
        draw_line(s, cx - 5 * w, cy - 8 * k, cx, cy - 10 * k, 1.6f * k, 0x00902038u);
        draw_line(s, cx, cy - 10 * k, cx + 5 * w, cy - 8 * k, 1.6f * k, 0x00902038u);
    } else {
        {
            Vec q[4] = { { cx - 29 * w, cy - 32 * k }, { cx + 29 * w, cy - 32 * k },
                         { cx + 34 * w, cy + 22 * k }, { cx - 34 * w, cy + 22 * k } };
            draw_quad(s, q, hair);
        }
        for (i = -2; i <= 2; i++)               /* hair over everything, with a shine */
            strand(s, cx + i * 11 * w, cy - 36 * k, i * 6 * w, (70 - abs(i) * 5) * k,
                   6 * k, f * 0.09f + i, 10 * k, hair);
        draw_line(s, cx - 20 * w, cy - 40 * k, cx - 8 * w, cy - 52 * k, 3 * k, gloss);
        draw_line(s, cx - 8 * w, cy - 52 * k, cx + 10 * w, cy - 52 * k, 3 * k, gloss);
        strand(s, cx - 14 * w, cy - 6 * k, -3 * w, 30 * k, 2 * k, f * 0.1f, 2.5f * k, gloss);
        for (i = -1; i <= 1; i += 2) {          /* her ribbon */
            Vec q[4] = { { cx, cy - 58 * k }, { cx + i * 24 * w, cy - 72 * k },
                         { cx + i * 28 * w, cy - 50 * k }, { cx, cy - 53 * k } };
            draw_quad(s, q, 0x00E8456Au);
            strand(s, cx + i * 4 * w, cy - 55 * k, i * 16 * w, 28 * k, 8 * k, f * 0.15f + i, 4 * k, 0x00C82850u);
        }
        draw_disc(s, cx, cy - 57 * k, 7 * k, 0x00FF7090u);
    }
    if (phase == L_TURN) {                      /* about to look! */
        float y = cy - 96 * k - (g->frame / 3 % 2) * 5 * k;
        draw_line(s, cx, y - 14 * k, cx, y + 6 * k, 6 * k, 0x00FFD030u);
        draw_disc(s, cx, y + 20 * k, 6 * k, 0x00FFD030u);
    }

    for (i = 0; i < NPLAYERS; i++) {            /* the lasers from her eyes */
        Vec p;
        int e, n, t = g->lights.zap[i].t;
        if (t <= 0) continue;
        p = to_screen(s, cam, g->lights.zap[i].x, g->lights.zap[i].y);
        for (e = -1; e <= 1; e += 2) {
            float x = cx + e * 10 * w, y = cy - 24 * k;
            draw_line(s, x, y, p.x, p.y, (3 + t / 3.0f) * k, 0x00A80018u);
            draw_line(s, x, y, p.x, p.y, (1.5f + t / 5.0f) * k, 0x00FF3048u);
            draw_line(s, x, y, p.x, p.y, 1.5f * k, 0x00FFF4F4u);
            soft_disc(s, x, y, (6 + t / 3) * k, 0x00FF4050u, 120, 0);
        }
        soft_disc(s, p.x, p.y, (12 + t) * k, 0x00FF3040u, 130, 0);
        for (n = 0; n < 8; n++) {
            float a = n * 0.785f + t * 0.3f, r = (14 + (24 - t) * 3) * k;
            draw_line(s, p.x + cosf(a) * r, p.y + sinf(a) * r, p.x + cosf(a) * (r + 14 * k),
                      p.y + sinf(a) * (r + 14 * k), 2.5f * k, n & 1 ? 0x00FFE0A0u : 0x00FF4050u);
        }
    }
    if (g->count == 0 && g->over_t == 0) {
        const char *word = phase == L_GREEN ? "GREEN" : phase == L_RED ? "RED" : "...";
        uint32_t col = phase == L_GREEN ? 0x0050E870u : phase == L_RED ? 0x00FF3848u : 0x00FFE05Au;
        text(s, s->w / 2 + 3, s->h * 46 / 100 + 3, s->h / 120, word, 0x00101018u);
        text(s, s->w / 2, s->h * 46 / 100, s->h / 120, word, col);
    }
}

void render_game(const Surface *s, const Game *g)
{
    Camera c = g->cam;
    const Camera *cam = &c;
    int i, j, leader = -1, best = 0, tie = 0;

    if (g->shake > 0.5f) {              /* screen shake */
        c.x += sinf(g->frame * 2.9f) * g->shake;
        c.y += cosf(g->frame * 3.7f) * g->shake;
    }

    draw_backdrop(s, g);

    {   /* between rounds the whole stage slides past the fighters */
        float off = 0;
        if (g->over_t > WIN_HOLD)
            off = -(float)(g->over_t - WIN_HOLD) / SLIDE * s->w * 1.15f;
        else if (g->count > 3 * COUNT_STEP)
            off = (float)(g->count - 3 * COUNT_STEP) / SLIDE * s->w * 1.15f;
        stage_x = -off / c.zoom;
        c.x += stage_x;
    }
    draw_world(s, g, cam);
    if (g->stage == STAGE_SHIP)
        draw_sea(s, g, cam);

    if (g->stage == STAGE_LAVA) {
        Vec v = to_screen(s, cam, 0, g->lava);
        for (j = 0; j < 34; j++)                        /* rolling surface */
            world_disc(s, cam, -700.0f + j * 43, g->lava + 8 +
                       sinf(g->frame * 0.08f + j * 1.3f) * 6, 27, 0x00FF7A1Eu);
        fill_rect(s, 0, (int)(v.y + 14 * cam->zoom), s->w, s->h, 0x00E04A12u);
        fill_rect(s, 0, (int)(v.y + 70 * cam->zoom), s->w, s->h, 0x00A82A0Au);
    }

    if (g->laser_t > 0) {
        float x = g->laser_x;
        if (g->laser_t > LASER_FIRE) {          /* thin blinking warning */
            if ((g->laser_t / 5) & 1)
                world_rect(s, cam, x - 1.5f, -900, 3, 2000, 0x00E0405Au);
        } else {
            world_rect(s, cam, x - 30, -900, 60, 2000, 0x00A8243Cu);
            world_rect(s, cam, x - 17, -900, 34, 2000, 0x00FF5C6Au);
            world_rect(s, cam, x - 6, -900, 12, 2000, 0x00FFF0E8u);
        }
    }

    for (i = 0; i < MAX_DROPS; i++) {
        const Drop *d = &g->drop[i];
        if (d->type == W_NONE) continue;
        if (d->vy > 0)                  /* light beam: everyone sees it coming */
            world_rect(s, cam, d->x - 2, d->y - 190, 4, 170, 0x008A84B8u);
        glow(s, cam, d->x, d->y - 9, 36.0f + (g->frame / 8) % 5,
             d->type == W_HOLE ? 0x00B070FFu : 0x00B8C8F0u, 120);
        draw_gun(s, cam, d->type, d->x - 6, d->y - 8, cosf(d->spin), sinf(d->spin));
    }

    if (g->box.state) {                             /* the mystery box */
        float x = g->box.x, y = g->box.y, lid = g->box.state == 2 ? 20.0f : 0.0f;
        float jig = g->box.state == 2 ? sinf(g->frame * 1.7f) * 2.5f : 0.0f;
        world_rect(s, cam, x - 3, y - 260, 6, 210, 0x009048D0u);
        glow(s, cam, x, y - 24, 62 + (g->frame / 6) % 6, 0x009030FFu, 130);
        world_rect(s, cam, x - 36 + jig, y - 40, 72, 40, 0x00201030u);
        world_rect(s, cam, x - 39 + jig, y - 52 - lid, 78, 14, 0x00382058u);
        world_rect(s, cam, x - 26 + jig, y - 52 - lid, 8, 14, 0x00E8C060u);
        world_rect(s, cam, x + 18 + jig, y - 52 - lid, 8, 14, 0x00E8C060u);
        world_rect(s, cam, x - 26 + jig, y - 40, 8, 40, 0x00E8C060u);
        world_rect(s, cam, x + 18 + jig, y - 40, 8, 40, 0x00E8C060u);
        world_disc(s, cam, x + jig, y - 22, 9, 0x00C060FFu);
        world_disc(s, cam, x + jig, y - 22, 4, 0x00E8FFFFu);
        if (g->box.state == 2) {                    /* what will it be? */
            int left = ROLL_TIME - g->box.t;
            int show = left < 24 ? g->box.roll :
                       W_PISTOL + (int)((g->box.t * (g->box.t < 60 ? 4u : 2u)) / 12) % (NWEAPONS - 1);
            draw_gun(s, cam, show, x - 14, y - 92, 1, 0);
        }
    }

    for (i = 0; i < NPLAYERS; i++) {
        if (g->pl[i].score > best) { best = g->pl[i].score; leader = i; tie = 0; }
        else if (g->pl[i].score == best && best > 0) tie = 1;
    }
    if (tie) leader = -1;

    c.x -= stage_x;
    for (i = 0; i < NPLAYERS; i++)
        if (!g->pl[i].out && !g->pl[i].dead && !g->pl[i].ragdoll &&
            g->pl[i].weapon == W_SNIPER && g->count == 0 && g->over_t <= WIN_HOLD)
            sight_line(s, g, cam, i);
    for (i = 0; i < NPLAYERS; i++)
        if (g->over_t <= WIN_HOLD || !g->pl[i].dead)
            draw_player(s, &g->pl[i], cam, i, leader);
    for (i = 0; i < NPLAYERS; i++) {                /* the frozen ones */
        const Player *pl = &g->pl[i];
        Vec a, b;
        if (pl->ice_t <= 0 || pl->dead || pl->out) continue;
        a = to_screen(s, cam, pl->x - 36 + (pl->ice_t < 40 && (pl->ice_t & 4) ? 3 : 0), pl->p[P_HEAD].y - 24);
        b = to_screen(s, cam, pl->x + 36, pl->y + 3);
        draw_shade(s, (int)a.x, (int)a.y, (int)b.x, (int)b.y, 0x0090E0FFu, 120);
        fill_rect(s, (int)a.x, (int)a.y, (int)b.x, (int)a.y + 3, 0x00F0FCFFu);
        fill_rect(s, (int)a.x, (int)b.y - 3, (int)b.x, (int)b.y, 0x0070B8E8u);
        fill_rect(s, (int)a.x, (int)a.y, (int)a.x + 3, (int)b.y, 0x00D8F4FFu);
        fill_rect(s, (int)b.x - 3, (int)a.y, (int)b.x, (int)b.y, 0x0070B8E8u);
        world_line(s, cam, pl->x - 24, pl->p[P_HEAD].y + 2, pl->x - 8, pl->p[P_HEAD].y - 14, 4, 0x00FFFFFFu);
    }

    if ((g->rule == MODE_SURVIVE || g->rule == RULE_BLAST) && g->over_t <= WIN_HOLD)
        draw_bombs(s, cam, g);

    if (game_dragon_here(g) && g->over_t <= WIN_HOLD)
        draw_dragon(s, g, cam);

    if (g->beam.t > 0) {                            /* laser rifle */
        float w = g->beam.t * 1.1f;
        world_line(s, cam, g->beam.x0, g->beam.y0, g->beam.x1, g->beam.y1, w, 0x0018A8D0u);
        world_line(s, cam, g->beam.x0, g->beam.y0, g->beam.x1, g->beam.y1, w * 0.45f, 0x00E0FFFFu);
        glow(s, cam, g->beam.x1, g->beam.y1, 50, 0x0040E0FFu, g->beam.t * 18);
    }

    for (i = 0; i < MAX_BULLETS; i++) {
        const Bullet *b = &g->bullet[i];
        if (b->life <= 0) continue;
        if (b->kind == B_FLAME) {           /* young flame is bright, old is smoke-red */
            int age = b->life < 18 ? 18 - b->life : 0;
            float r = (7.0f + age * 1.3f) * PS;
            if (b->owner < 0) r = 15.0f + (34 - b->life) * 0.55f;     /* dragon fire */
            if ((i & 1) == 0 || b->owner < 0)
                glow(s, cam, b->x, b->y, r * 1.8f, 0x00FF5010u, 120);
            world_disc(s, cam, b->x, b->y, r * 0.8f,
                       age < 5 ? 0x00FFE060u : age < 10 ? 0x00FF9020u : 0x00D84010u);
            continue;
        }
        if (b->kind == B_GRENADE) {
            world_disc(s, cam, b->x, b->y, 8.0f, 0x00556B45u);
            if ((b->life / 6) & 1) glow(s, cam, b->x, b->y, 18, 0x00FF4030u, 220);
            continue;
        }
        if (b->kind == B_HOLE) {
            world_disc(s, cam, b->x, b->y, 12.0f, 0x00B070FFu);
            world_disc(s, cam, b->x, b->y, 9.0f, 0x00080A12u);
            continue;
        }
        if (b->kind == B_ICE) {
            glow(s, cam, b->x, b->y, 26, 0x0060C8FFu, 200);
            world_disc(s, cam, b->x, b->y, 9.0f, 0x00B8ECFFu);
            world_disc(s, cam, b->x - b->vx * 0.7f, b->y - b->vy * 0.7f, 5.0f, 0x0070C8FFu);
            world_disc(s, cam, b->x, b->y, 4.0f, 0x00FFFFFFu);
            continue;
        }
        if (b->kind == B_BOUNCE) {
            glow(s, cam, b->x, b->y, 22, 0x0050FF80u, 200);
            world_disc(s, cam, b->x, b->y, 7.0f, 0x00C0FFD0u);
            continue;
        }
        if (b->kind == B_BIGSNAKE) {
            world_disc(s, cam, b->x, b->y, 17.0f, 0x00205010u);
            world_disc(s, cam, b->x, b->y, 13.0f, 0x009BD24Au);
            continue;
        }
        if (b->kind == B_SNAKE) {
            for (j = 0; j < 5; j++)
                world_disc(s, cam, b->x - b->vx * j * 0.5f, b->y - b->vy * j * 0.5f +
                           sinf(g->frame * 0.6f + j) * 4, 6.0f - j * 0.7f, 0x009BD24Au);
            continue;
        }
        if (b->kind == B_ROCKET) {
            glow(s, cam, b->x, b->y, 34, 0x00FFA63Au, 190);
            world_line(s, cam, b->x - b->vx, b->y - b->vy, b->x, b->y, 6.0f, 0x00E9EEF5u);
            world_disc(s, cam, b->x, b->y, 6.0f, 0x00FF6A3Du);
        } else {
            tracer(s, cam, b);
        }
    }
    for (i = 0; i < MAX_PARTS; i++) {
        const Part *p = &g->part[i];
        float k, rad;
        Vec v;
        if (p->life <= 0) continue;
        k = (float)p->life / (float)p->max;         /* 1 -> 0 over its life */
        v = to_screen(s, cam, p->x, p->y);
        rad = p->size * cam->zoom;
        switch (p->kind) {
        case FX_SPARK: {                    /* white hot, cooling to orange */
            uint32_t col = p->color;
            if (k > 0.7f) col = 0x00FFFCE0u;
            else if (k < 0.3f) col = ((col >> 1) & 0x007F7F7Fu) + 0x00601000u;
            world_line(s, cam, p->x - p->vx * 1.7f, p->y - p->vy * 1.7f, p->x, p->y,
                       p->size * (0.3f + 0.7f * k), col);
            break;
        }
        case FX_STREAK:
            world_line(s, cam, p->x - p->vx * 3.0f, p->y - p->vy * 3.0f, p->x, p->y,
                       p->size * k, p->color);
            break;
        case FX_PUFF: {                     /* cartoon dust: pops, then shrinks */
            float q = k > 0.8f ? (1.0f - k) * 3.0f + 0.4f : k * 1.25f;
            soft_disc(s, v.x, v.y, rad * q, p->color, 70 + (int)(150 * k), 0);
            break;
        }
        case FX_SMOKE:
            soft_disc(s, v.x, v.y, rad, p->color, (int)(130 * k), 0);
            break;
        case FX_GLOW:                       /* a floating ember */
            soft_disc(s, v.x, v.y, rad * 2.2f * (0.5f + 0.5f * k), p->color, (int)(90 * k), 1);
            disc(s, v.x, v.y, rad * 0.5f * (0.4f + k), p->color);
            break;
        case FX_STAR: {                     /* a spinning four-point star */
            float a = p->life * 0.22f, q = p->size * (k > 0.4f ? 1.0f : k * 2.5f);
            int n;
            for (n = 0; n < 4; n++) {
                float t = a + n * 1.5708f;
                triangle(s, cam, p->x + cosf(t) * q, p->y + sinf(t) * q,
                         p->x - sinf(t) * q * 0.3f, p->y + cosf(t) * q * 0.3f,
                         p->x + sinf(t) * q * 0.3f, p->y - cosf(t) * q * 0.3f, p->color);
            }
            break;
        }
        case FX_SQUARE: {                   /* tumbling chips */
            float a = p->life * 0.3f + i, q = p->size * (k > 0.3f ? 1.0f : k / 0.3f);
            world_square(s, cam, p->x, p->y, cosf(a), sinf(a), q * 0.62f, q * 0.42f, p->color);
            world_square(s, cam, p->x - q * 0.1f, p->y - q * 0.1f, cosf(a), sinf(a),
                         q * 0.3f, q * 0.18f, ((p->color >> 1) & 0x007F7F7Fu) + 0x00707070u);
            break;
        }
        case FX_RING:
            ring_band(s, v.x, v.y, p->size * (1.0f - k * k) * cam->zoom,
                      (1.5f + 9.0f * k) * cam->zoom, p->color, (int)(230 * k));
            break;
        default:
            disc(s, v.x, v.y, rad * (0.4f + 0.6f * k), p->color);
        }
    }

    if (g->stage == STAGE_SHIP) draw_shark(s, g, cam);
    draw_monsters(s, g, cam);
    for (i = 0; i < NPLAYERS; i++)
        draw_splat(s, g, cam, i);

    /* scoreboard: a crown and a number in each fighter's colour */
    {
        int n = 0, px = s->h >= 700 ? 5 : 3, seen = 0;
        for (i = 0; i < NPLAYERS; i++) n += !g->pl[i].out;
        for (i = 0; i < NPLAYERS; i++) {
            char num[4];
            int x, y = s->h / 14, k = 0, v = g->pl[i].score % 1000;
            uint32_t col = g->pl[i].color;
            if (g->pl[i].out) continue;
            x = seen < (n + 1) / 2 ? s->w / 22 + seen * s->w / 16
                                   : s->w - s->w / 22 - (n - 1 - seen) * s->w / 16;
            seen++;
            if (v >= 100) num[k++] = (char)('0' + v / 100);
            if (v >= 10) num[k++] = (char)('0' + v / 10 % 10);
            num[k++] = (char)('0' + v % 10);
            num[k] = 0;
            fill_rect(s, x - 2 * px, y - 2 * px, x + 2 * px, y - px, col);
            for (j = -1; j <= 1; j++)
                fill_rect(s, x + j * px * 3 / 2 - px / 2, y - 3 * px,
                          x + j * px * 3 / 2 + px / 2, y - 2 * px, col);
            text(s, x, y, px + 1, num, col);
        }
    }
    if (g->over_t == 0 &&
        ((g->count > 0 && g->count <= 3 * COUNT_STEP) || (g->count == 0 && g->round_t < 30))) {
        char num[2] = { (char)('0' + (g->count + COUNT_STEP - 1) / COUNT_STEP), 0 };
        int left = g->count % COUNT_STEP;               /* numbers pop in */
        int px = s->h / 40 + (left > COUNT_STEP - 8 ? (left - COUNT_STEP + 8) / 2 : 0);
        const char *word = g->count > 0 ? num : "FIGHT!";
        text(s, s->w / 2, s->h / 4, px, word, g->count > 0 ? 0x00FFFFFFu : 0x00FFD83Du);
    }
    if (g->rule == MODE_LIGHTS && g->over_t <= WIN_HOLD)
        draw_ghost(s, g, cam);
    if (g->rule == MODE_SURVIVE && g->count == 0 && g->over_t == 0) {
        char clock[16];
        int sec = g->round_t / 60;
        snprintf(clock, sizeof(clock), "%d:%02d", sec / 60, sec % 60);
        text(s, s->w / 2, s->h / 16, s->h / 100, clock, 0x00FFE05Au);
    }
    if (g->count > 0) {                                 /* which stage this is */
        static const char *const NAME[NSTAGES] = {
            "FROZEN LAKE", "WAREHOUSE", "SPIKES", "ROPE BRIDGE", "BIG BALL", "FOREST", "ROOFTOPS",
            "SNAKE PIT", "ARENA", "CRUSHERS", "FACTORY", "OLD TEMPLE", "LAVA",
            "DESERT", "CAVE", "PIRATE SHIP", "MUSHROOMS", "BLOCK HILLS"
        };
        draw_text(s, s->w / 2, s->h / 24, s->h / 180, NAME[g->stage], 0x00E8ECF8u);
        if (g->mode == MODE_RANDOM) {                   /* what did we get? */
            const char *r = g->rule == MODE_SURVIVE ? "SURVIVAL!" :
                            g->rule == MODE_LIGHTS ? "GREEN & RED!" :
                            g->rule == RULE_BLAST ? "DYNAMITE RAIN!" :
                            g->rule == RULE_DRAGON ? "DRAGON!" : "NORMAL FIGHT";
            draw_text(s, s->w / 2, s->h * 52 / 100, s->h / 130, r,
                      g->rule == MODE_FIGHT ? 0x00FFFFFFu : 0x00FF8840u);
        }
    }
    if (g->over_t > 0 && g->over_t < KO_SLOW) {         /* cinema bars */
        int bar = s->h * (g->over_t < 8 ? g->over_t : 8) / 80;
        fill_rect(s, 0, 0, s->w, bar, 0);
        fill_rect(s, 0, s->h - bar, s->w, s->h, 0);
        draw_text(s, s->w / 2, s->h * 72 / 100, s->h / 50 + (g->over_t < 6 ? 6 - g->over_t : 0),
                  "K.O!", 0x00FF5040u);
    }
    if (g->over_t >= KO_SLOW && g->over_t <= WIN_HOLD + SLIDE && g->winner >= 0) {
        static const char *const PRAISE[4] = {
            "LEGENDARY!", "TOO EASY!", "UNTOUCHABLE!", "STICKTASTIC!"
        };
        int big = s->h / 55, t = g->over_t - KO_SLOW;        /* slams in, settles */
        int px = t < 8 ? big + (8 - t) : big;
        draw_text(s, s->w / 2, s->h / 3, px, PRAISE[g->praise], g->pl[g->winner].color);
    }
}
