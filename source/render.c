#include <math.h>
#include "render.h"

static void fill_rect(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c)
{
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    for (y = y0; y < y1; y++) {
        uint32_t *row = s->px + (long)y * s->w;
        for (x = x0; x < x1; x++) row[x] = c;
    }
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
        fill_rect(s, (int)(cx - half + 0.5f), y, (int)(cx + half + 0.5f), y + 1, c);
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
            if (ex * ex + ey * ey <= r * r) row[x] = c;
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

/* 5x7 pixel letters, only the ones the game prints. */
static const struct { char ch; unsigned char row[7]; } FONT[] = {
    { 'A', { 14, 17, 17, 31, 17, 17, 17 } },
    { 'B', { 30, 17, 17, 30, 17, 17, 30 } },
    { 'C', { 14, 17, 16, 16, 16, 17, 14 } },
    { 'D', { 30, 17, 17, 17, 17, 17, 30 } },
    { 'E', { 31, 16, 16, 30, 16, 16, 31 } },
    { 'F', { 31, 16, 16, 30, 16, 16, 16 } },
    { 'G', { 14, 17, 16, 23, 17, 17, 15 } },
    { 'H', { 17, 17, 17, 31, 17, 17, 17 } },
    { 'I', { 14, 4, 4, 4, 4, 4, 14 } },
    { 'J', { 7, 2, 2, 2, 2, 18, 12 } },
    { 'K', { 17, 18, 20, 24, 20, 18, 17 } },
    { 'L', { 16, 16, 16, 16, 16, 16, 31 } },
    { 'M', { 17, 27, 21, 21, 17, 17, 17 } },
    { 'N', { 17, 25, 21, 19, 17, 17, 17 } },
    { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
    { 'P', { 30, 17, 17, 30, 16, 16, 16 } },
    { 'Q', { 14, 17, 17, 17, 21, 18, 13 } },
    { 'R', { 30, 17, 17, 30, 20, 18, 17 } },
    { 'S', { 15, 16, 16, 14, 1, 1, 30 } },
    { 'T', { 31, 4, 4, 4, 4, 4, 4 } },
    { 'U', { 17, 17, 17, 17, 17, 17, 14 } },
    { 'V', { 17, 17, 17, 17, 17, 10, 4 } },
    { 'W', { 17, 17, 17, 21, 21, 21, 10 } },
    { 'X', { 17, 17, 10, 4, 10, 17, 17 } },
    { 'Y', { 17, 17, 10, 4, 4, 4, 4 } },
    { 'Z', { 31, 1, 2, 4, 8, 16, 31 } },
    { '0', { 14, 17, 19, 21, 25, 17, 14 } },
    { '1', { 4, 12, 4, 4, 4, 4, 14 } },
    { '2', { 14, 17, 1, 2, 4, 8, 31 } },
    { '3', { 30, 1, 1, 14, 1, 1, 30 } },
    { '4', { 2, 6, 10, 18, 31, 2, 2 } },
    { '5', { 31, 16, 30, 1, 1, 17, 14 } },
    { '6', { 6, 8, 16, 30, 17, 17, 14 } },
    { '7', { 31, 1, 2, 4, 8, 8, 8 } },
    { '8', { 14, 17, 17, 14, 17, 17, 14 } },
    { '9', { 14, 17, 17, 15, 1, 2, 12 } },
    { '!', { 4, 4, 4, 4, 4, 0, 4 } },
    { ':', { 0, 4, 0, 0, 0, 4, 0 } },
    { '-', { 0, 0, 0, 31, 0, 0, 0 } },
    { '<', { 2, 4, 8, 16, 8, 4, 2 } },
    { '>', { 8, 4, 2, 1, 2, 4, 8 } },
    { '.', { 0, 0, 0, 0, 0, 0, 4 } },
    { '/', { 1, 1, 2, 4, 8, 16, 16 } },
};

static void text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c)
{
    int n = 0, i, k, r, b, x;
    while (str[n]) n++;
    x = cx - (n * 6 - 1) * px / 2;
    for (i = 0; i < n; i++, x += 6 * px)
        for (k = 0; k < (int)(sizeof(FONT) / sizeof(FONT[0])); k++) {
            if (FONT[k].ch != str[i]) continue;
            for (r = 0; r < 7; r++)
                for (b = 0; b < 5; b++)
                    if (FONT[k].row[r] & (16 >> b))
                        fill_rect(s, x + b * px, y + r * px,
                                  x + (b + 1) * px, y + (r + 1) * px, c);
        }
}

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

/* Weapons are plain black shapes with a pale rim: known at a glance.
   Coordinates are (along the aim, below the barrel) from the grip. */
typedef struct { float q[8]; } Piece;

static void draw_pieces(const Surface *s, const Camera *c, const Piece *pc, int n,
                        float x, float y, float ax, float ay)
{
    float nx = -ay, ny = ax;
    Vec v[8][4];
    int i, k, pass;
    if (ax < 0) { nx = -nx; ny = -ny; }
    for (i = 0; i < n; i++)
        for (k = 0; k < 4; k++) {
            float u = pc[i].q[k * 2], w = pc[i].q[k * 2 + 1];
            v[i][k] = to_screen(s, c, x + ax * u + nx * w, y + ay * u + ny * w);
        }
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < n; i++) {
            if (pass) { fill_quad(s, v[i], 0x00080A12u); continue; }
            for (k = 0; k < 4; k++)
                capsule(s, v[i][k], v[i][(k + 1) & 3], 1.7f * c->zoom, 0x00C4CCDCu);
        }
}

/* (x,y) is the grip; (ax,ay) is where the barrel points. */
static void draw_gun(const Surface *s, const Camera *c, int type,
                     float x, float y, float ax, float ay)
{
    static const Piece PISTOL[] = {
        {{ -5,-10, 25,-10, 25,-1, -5,-1 }}, {{ -4,-2, 6,-2, 1,12, -9,12 }} };
    static const Piece SHOTGUN[] = {
        {{ -2,-8, 42,-8, 42,-2, -2,-2 }}, {{ 15,-3, 30,-3, 30,4, 15,4 }},
        {{ -9,-8, 8,-8, 8,2, -9,2 }}, {{ -9,-6, -9,2, -26,11, -26,1 }} };
    static const Piece ROCKET[] = {
        {{ -22,-15, 32,-15, 32,-1, -22,-1 }}, {{ 32,-19, 42,-19, 42,3, 32,3 }},
        {{ -30,-18, -22,-15, -22,-1, -30,2 }}, {{ -2,-2, 7,-2, 4,11, -5,11 }} };
    static const Piece SMG[] = {
        {{ -11,-11, 22,-11, 22,-1, -11,-1 }}, {{ 22,-9, 33,-9, 33,-4, 22,-4 }},
        {{ 8,-2, 15,-2, 18,16, 11,16 }}, {{ -5,-2, 3,-2, -1,12, -9,12 }} };
    static const Piece LAUNCHER[] = {
        {{ 2,-15, 30,-15, 30,2, 2,2 }}, {{ -12,-10, 4,-10, 4,0, -12,0 }},
        {{ -12,-9, -12,0, -26,8, -26,-3 }}, {{ -4,-1, 4,-1, 1,12, -7,12 }} };
    static const Piece SWORD[] = {
        {{ 8,-5, 60,-4, 60,4, 8,5 }}, {{ 60,-4, 76,0, 76,0, 60,4 }},
        {{ 3,-13, 9,-13, 9,13, 3,13 }}, {{ -11,-3, 4,-3, 4,3, -11,3 }} };
    static const Piece SPEAR[] = {
        {{ -38,-2.5f, 62,-2.5f, 62,2.5f, -38,2.5f }}, {{ 58,-10, 88,0, 88,0, 58,10 }} };
    int i;
#define GUN(a) draw_pieces(s, c, a, (int)(sizeof(a) / sizeof(a[0])), x, y, ax, ay)
    switch (type) {
    case W_PISTOL:  GUN(PISTOL); break;
    case W_SHOTGUN: GUN(SHOTGUN); break;
    case W_ROCKET:  GUN(ROCKET); break;
    case W_SMG:     GUN(SMG); break;
    case W_GRENADE: GUN(LAUNCHER); break;
    case W_SWORD:   GUN(SWORD); break;
    case W_SPEAR:   GUN(SPEAR); break;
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
    {   /* dark backing makes the fighters stand out, then the scarf */
        uint32_t dark = (pl->color >> 1) & 0x007F7F7Fu;
        for (i = 0; i < SCARF - 1; i++)
            world_line(s, cam, pl->scarf[i].x, pl->scarf[i].y,
                       pl->scarf[i + 1].x, pl->scarf[i + 1].y, 3.6f - i * 0.7f, dark);
        for (i = 0; i < 10; i++)
            capsule(s, p[limb[i][0]], p[limb[i][1]], 4.2f * cam->zoom, 0x00080C18u);
        disc(s, p[P_HEAD].x, p[P_HEAD].y, 11.6f * cam->zoom, 0x00080C18u);
    }
    for (i = 0; i < 10; i++)
        capsule(s, p[limb[i][0]], p[limb[i][1]], 2.8f * cam->zoom, body);
    disc(s, p[P_HEAD].x, p[P_HEAD].y, 9.8f * cam->zoom, body);
    if (pl->ragdoll && !pl->dead)               /* seeing stars */
        for (i = 0; i < 3; i++) {
            float a = pl->rag_t * 0.25f + i * 2.094f;
            world_disc(s, cam, w[P_HEAD].x + cosf(a) * 20, w[P_HEAD].y - 14 + sinf(a) * 6,
                       3.0f, 0x00FFE45Au);
        }

    disc(s, p[P_HAND_L].x, p[P_HAND_L].y, 3.5f * cam->zoom, pl->color);
    disc(s, p[P_HAND_R].x, p[P_HAND_R].y, 3.5f * cam->zoom, pl->color);

    {   /* eyes follow the aim; crosses when knocked out */
        float ex = w[P_HEAD].x + pl->ax * 3, ey = w[P_HEAD].y - 4 + pl->ay * 2;
        for (i = -1; i <= 1; i += 2) {
            float x = ex + i * 3.0f;
            if (pl->dead) {
                world_line(s, cam, x - 2.5f, ey - 2.5f, x + 2.5f, ey + 2.5f, 1.0f, 0x00080C18u);
                world_line(s, cam, x - 2.5f, ey + 2.5f, x + 2.5f, ey - 2.5f, 1.0f, 0x00080C18u);
            } else {
                world_disc(s, cam, x, ey, pl->ragdoll ? 2.2f : 1.7f, 0x00080C18u);
            }
        }
    }

    if (pl->dead) return;
    if (pl->weapon != W_NONE) {                 /* gun shrunk around the grip */
        float gx = w[P_HAND_R].x, gy = w[P_HAND_R].y - 3;
        Camera small = *cam;
        small.zoom = cam->zoom * PS;
        small.x = gx - (gx - cam->x) / PS;
        small.y = gy - (gy - cam->y) / PS;
        float ax = pl->ax, ay = pl->ay;
        if (pl->punch_t > 0 && (pl->weapon == W_SWORD || pl->weapon == W_SPEAR)) {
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
    }

    head = w[P_HEAD];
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

enum { ST_ICE, ST_WOOD, ST_CHAINS, ST_STEEL, ST_STONE };
enum { BG_PEAKS, BG_HILLS, BG_CASTLE, BG_CHIMNEY, BG_CLOUDS };
typedef struct {
    uint32_t sky0, sky1, far, near, stone, top, dust;
    int style, shape;
} Theme;

static const Theme THEME[NSTAGES] = {
    { 0x00080E24, 0x00182C50, 0x00172A4A, 0x00122038, 0x002C6C80, 0x00E8FBF8, 0x00C9D8F5, ST_ICE, BG_PEAKS },
    { 0x00161008, 0x00403018, 0x002E2214, 0x0022190E, 0x00302418, 0x008A6A34, 0x00E0B060, ST_WOOD, BG_HILLS },
    { 0x0037322A, 0x006A6052, 0x00575044, 0x00484238, 0x00040E28, 0x00D4143C, 0x00B0A890, ST_STONE, BG_CLOUDS },
    { 0x00241C28, 0x0052383A, 0x00433040, 0x0032222E, 0x00171226, 0x00C8324E, 0x00E08A50, ST_CHAINS, BG_CASTLE },
    { 0x00302C28, 0x00645C50, 0x00504A42, 0x00433E37, 0x00040E28, 0x00C4183C, 0x00A89880, ST_STONE, BG_CLOUDS },
    { 0x00061428, 0x00123050, 0x000E2440, 0x000A1C34, 0x00020814, 0x00B89C64, 0x0070D0D0, ST_STONE, BG_HILLS },
    { 0x00100C10, 0x00382818, 0x00281C14, 0x001E1510, 0x00241C10, 0x00B89428, 0x00E0B060, ST_STONE, BG_CLOUDS },
    { 0x00081210, 0x001A2E22, 0x00183028, 0x0012241E, 0x00142018, 0x0086B05A, 0x008AC060, ST_STONE, BG_HILLS },
    { 0x001A0E22, 0x0046223E, 0x003E2448, 0x002E1A38, 0x00180C24, 0x00E58AC0, 0x00C890E0, ST_STONE, BG_CASTLE },
    { 0x00101214, 0x00303840, 0x00242A32, 0x001A1F26, 0x0012161C, 0x00D0A020, 0x00909AA8, ST_STONE, BG_CHIMNEY },
    { 0x0010141C, 0x002C3440, 0x00232B38, 0x001A212C, 0x000E1430, 0x007D8AA8, 0x00707C94, ST_STEEL, BG_CHIMNEY },
    { 0x000C161E, 0x001E3A34, 0x00163530, 0x00102824, 0x000E201C, 0x004FC08A, 0x0060D0A0, ST_STONE, BG_HILLS },
    { 0x00180808, 0x005C1C0E, 0x003A1210, 0x00280C0A, 0x00241416, 0x00FF8A3A, 0x00FF9A3C, ST_STONE, BG_CASTLE },
};

static void draw_backdrop(const Surface *s, const Game *g, const Camera *c)
{
    const Theme *th = &THEME[g->stage];
    Camera far = *c;
    int i, j;

    for (i = 0; i < 24; i++) {
        uint32_t col = 0;
        for (j = 16; j >= 0; j -= 8) {
            int a = (th->sky0 >> j) & 255, b = (th->sky1 >> j) & 255;
            col |= (uint32_t)(a + (b - a) * i / 23) << j;
        }
        fill_rect(s, 0, s->h * i / 24, s->w, s->h * (i + 1) / 24, col);
    }
    for (i = 0; i < 36; i++) {                      /* drifting motes */
        int x = (int)((i * 431u + g->frame / (1 + i % 3)) % (uint32_t)s->w);
        int fall = g->stage == STAGE_ICE ? (int)g->frame : -(int)(g->frame / 2);
        int y = (((int)(i * 263) + fall) % s->h + s->h) % s->h;
        fill_rect(s, x, y, x + 2 + i % 2, y + 2 + i % 2, th->dust);
    }
    far.x *= 0.2f; far.y *= 0.2f;
    far.zoom = (c->zoom + s->h / 720.0f) * 0.5f;
    for (i = 0; i < 8; i++) {                       /* distant shapes */
        float x = -900.0f + i * 260, top = 40.0f + (i * 83) % 170;
        switch (th->shape) {
        case BG_PEAKS:
            for (j = 0; j < 10; j++)
                world_rect(s, &far, x - j * 17, top + j * 34, 20 + j * 34, 36, th->far);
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
            break;
        default:                                    /* heaped clouds */
            world_disc(s, &far, x, top + 180, 170, th->far);
            world_disc(s, &far, x + 120, top + 240, 140, th->far);
        }
    }
    far = *c;
    far.x *= 0.45f; far.y *= 0.45f;
    far.zoom = (c->zoom + s->h / 720.0f) * 0.5f;
    for (i = 0; i < 7; i++)                         /* nearer ground */
        world_disc(s, &far, -780.0f + i * 270, 700.0f + (i * 47) % 90,
                   210.0f + (i * 37) % 80, th->near);
}

static void draw_chain(const Surface *s, const Camera *c, float x, float y)
{
    int i;
    for (i = 1; i < 30; i++)
        world_disc(s, c, x, y - i * 22.0f, i & 1 ? 6.0f : 4.0f, 0x00120E1Au);
}

static void triangle(const Surface *s, const Camera *c, float ax, float ay,
                     float bx, float by, float tx, float ty, uint32_t col)
{
    Vec v[4];
    v[0] = to_screen(s, c, ax, ay);
    v[1] = to_screen(s, c, bx, by);
    v[2] = v[3] = to_screen(s, c, tx, ty);
    fill_quad(s, v, col);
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

/* A little tree of our own for the outdoor stages. */
static void draw_tree(const Surface *s, const Camera *c, float x, float y,
                      uint32_t trunk, uint32_t leaf)
{
    world_rect(s, c, x - 7, y - 110, 14, 110, trunk);
    world_disc(s, c, x, y - 135, 42, leaf);
    world_disc(s, c, x - 32, y - 112, 28, leaf);
    world_disc(s, c, x + 32, y - 114, 30, leaf);
}

/* The tall red tree of the spike stage: several times a fighter's height. */
static void draw_big_tree(const Surface *s, const Camera *c, float x, float y,
                          uint32_t trunk, uint32_t leaf)
{
    static const struct { float x, y, r; } PUFF[] = {
        { 0, -325, 78 }, { -66, -290, 55 }, { 68, -295, 58 }, { -34, -360, 55 },
        { 40, -358, 52 }, { -80, -335, 38 }, { 86, -340, 36 }, { 5, -270, 55 },
    };
    int i;
    world_rect(s, c, x - 11, y - 280, 22, 280, trunk);
    triangle(s, c, x - 9, y - 185, x - 52, y - 240, x - 9, y - 208, trunk);
    triangle(s, c, x + 9, y - 150, x + 46, y - 210, x + 9, y - 172, trunk);
    for (i = 0; i < 8; i++)
        world_disc(s, c, x + PUFF[i].x, y + PUFF[i].y, PUFF[i].r, leaf);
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

static void draw_world(const Surface *s, const Game *g, const Camera *cam)
{
    const Theme *th = &THEME[g->stage];
    int i, j;

    if (g->stage == STAGE_SPIKES)
        draw_big_tree(s, cam, -610, 150, 0x00401820u, th->top);
    if (g->stage == STAGE_FOREST) {
        draw_tree(s, cam, -660, 320, 0x00020814u, th->top);
        draw_tree(s, cam, 660, 320, 0x00020814u, th->top);
        for (i = -1; i <= 1; i += 2) {              /* lanterns */
            world_rect(s, cam, i * 130.0f - 4, 110, 8, 90, 0x00020814u);
            glow(s, cam, i * 130.0f, 106, 30, 0x0040E0E0u, 160);
            world_disc(s, cam, i * 130.0f, 106, 7, 0x00B0FFFFu);
        }
    }

    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp <= 0) continue;
        if (b->crate) {
            wooden_box(s, cam, b->x + b->w / 2, b->y + b->h / 2, 0, b->flash);
            continue;
        }
        if (th->style == ST_ICE) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00BDF2F0u : th->stone);
            world_rect(s, cam, b->x, b->y + b->h * 0.55f, b->w, b->h * 0.45f, 0x00235668u);
            world_rect(s, cam, b->x, b->y, b->w, 9, th->top);
            for (j = 18; j < (int)b->w - 8; j += 40)        /* snow drips */
                world_disc(s, cam, b->x + j, b->y + 9, 4.0f + (j * 7 + i) % 5, th->top);
        } else if (th->style == ST_WOOD) {
            world_rect(s, cam, b->x, b->y, b->w, b->h, b->flash ? 0x00F0D9A0u : th->stone);
            world_rect(s, cam, b->x, b->y, b->w, 8, th->top);
        } else if (th->style == ST_CHAINS) {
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
            if (b->w > 60 && b->x > -780 && b->x + b->w < 780) {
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
    for (i = 0; i < g->nspikes; i++)
        draw_spikes(s, cam, &g->spike[i], g->spike[i].crush ? 0x00262C36u : th->stone);
    for (i = 0; i < MAX_LOOSE; i++)
        if (g->loose[i].live)
            wooden_box(s, cam, g->loose[i].x, g->loose[i].y, g->loose[i].ang + 0.001f, 0);

    for (i = 0; i < g->nsnakes; i++) {
        const Snake *sn = &g->snake[i];
        float d = sn->vx >= 0 ? 1.0f : -1.0f, t = g->frame * 0.25f + i * 1.7f;
        uint32_t skin = i & 1 ? 0x009BD24Au : 0x00C9B23Au;
        if (sn->hp <= 0) continue;
        for (j = 6; j >= 0; j--)
            world_disc(s, cam, sn->x - d * j * 8, sn->y - 6 - sinf(t - j * 0.9f) * 4,
                       7.0f - j * 0.7f, skin);
        world_disc(s, cam, sn->x + d * 5, sn->y - 12, 7.5f, skin);
        world_disc(s, cam, sn->x + d * 7, sn->y - 14, 2.0f, 0x00101410u);
        if (sn->bite > 24 || ((g->frame / 9 + i) & 3) == 0)     /* tongue */
            world_line(s, cam, sn->x + d * 11, sn->y - 10,
                       sn->x + d * 21, sn->y - 9, 1.2f, 0x00FF4A5Au);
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

/* The menu room: wall, floor and the fighter. The menu draws the boxes. */
void render_room(const Surface *s, const Game *g, const Camera *cam, int show_player)
{
    int i;
    Vec floor = to_screen(s, cam, 0, ROOM_FLOOR);
    for (i = 0; i < 16; i++)
        fill_rect(s, 0, s->h * i / 16, s->w, s->h * (i + 1) / 16,
                  ((uint32_t)(40 + i * 2) << 16) | ((uint32_t)(34 + i) << 8) | (uint32_t)(44 + i));
    for (i = -480; i < 480; i += 80)                /* wallpaper */
        world_rect(s, cam, i, -400, 34, 700, 0x00453A50u);
    fill_rect(s, 0, (int)floor.y, s->w, s->h, 0x00211A24u);
    fill_rect(s, 0, (int)floor.y, s->w, (int)floor.y + s->h / 90, 0x008A6F5Au);
    world_rect(s, cam, -520, -600, 40, 900, 0x00120E18u);
    world_rect(s, cam, 480, -600, 40, 900, 0x00120E18u);
    if (show_player) draw_player(s, &g->pl[0], cam, -1, -2);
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

void draw_line(const Surface *s, float x0, float y0, float x1, float y1, float r, uint32_t c)
{
    Vec a = { x0, y0 }, b = { x1, y1 };
    capsule(s, a, b, r, c);
}

void draw_text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c)
{
    text(s, cx + (px + 1) / 2, y + (px + 1) / 2, px, str, 0x00080C18u);
    text(s, cx, y, px, str, c);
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

    draw_backdrop(s, g, &c);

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

    for (i = 0; i < NPLAYERS; i++) {
        if (g->pl[i].score > best) { best = g->pl[i].score; leader = i; tie = 0; }
        else if (g->pl[i].score == best && best > 0) tie = 1;
    }
    if (tie) leader = -1;

    c.x -= stage_x;
    for (i = 0; i < NPLAYERS; i++)
        if (g->over_t <= WIN_HOLD || !g->pl[i].dead)
            draw_player(s, &g->pl[i], cam, i, leader);

    for (i = 0; i < MAX_BULLETS; i++) {
        const Bullet *b = &g->bullet[i];
        if (b->life <= 0) continue;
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
        if (b->kind == B_SNAKE) {
            for (j = 0; j < 5; j++)
                world_disc(s, cam, b->x - b->vx * j * 0.5f, b->y - b->vy * j * 0.5f +
                           sinf(g->frame * 0.6f + j) * 4, 6.0f - j * 0.7f, 0x009BD24Au);
            continue;
        }
        glow(s, cam, b->x, b->y, b->kind == B_ROCKET ? 34 : 18, 0x00FFA63Au, 190);
        if (b->kind == B_ROCKET) {
            world_line(s, cam, b->x - b->vx, b->y - b->vy, b->x, b->y, 6.0f, 0x00E9EEF5u);
            world_disc(s, cam, b->x, b->y, 6.0f, 0x00FF6A3Du);
        } else {
            world_line(s, cam, b->x - b->vx * 2.0f, b->y - b->vy * 2.0f,
                       b->x, b->y, 2.6f, 0x00FFC24Au);
            world_disc(s, cam, b->x, b->y, 4.0f, 0x00FFF8D0u);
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
        case FX_SPARK:
            world_line(s, cam, p->x - p->vx * 1.6f, p->y - p->vy * 1.6f, p->x, p->y,
                       p->size * k, p->color);
            soft_disc(s, v.x, v.y, rad * 3, p->color, (int)(110 * k), 1);
            break;
        case FX_SMOKE:
            soft_disc(s, v.x, v.y, rad, p->color, (int)(130 * k), 0);
            break;
        case FX_SQUARE: {
            float a = p->life * 0.3f, q = p->size * (k > 0.3f ? 1.0f : k / 0.3f);
            world_line(s, cam, p->x - cosf(a) * q * 0.6f, p->y - sinf(a) * q * 0.6f,
                       p->x + cosf(a) * q * 0.6f, p->y + sinf(a) * q * 0.6f, q * 0.55f, p->color);
            break;
        }
        case FX_RING: {
            int n;
            float rr2 = p->size * (1.0f - k * k);
            for (n = 0; n < 28; n++)
                soft_disc(s, v.x + cosf(n * 0.2244f) * rr2 * cam->zoom,
                          v.y + sinf(n * 0.2244f) * rr2 * cam->zoom,
                          (2.0f + 7.0f * k) * cam->zoom, p->color, (int)(200 * k), 1);
            break;
        }
        default:
            soft_disc(s, v.x, v.y, rad * 2.2f * k, p->color, 90, 1);
            disc(s, v.x, v.y, rad * (0.4f + 0.6f * k), p->color);
        }
    }

    draw_monsters(s, g, cam);
    for (i = 0; i < NPLAYERS; i++)
        draw_splat(s, g, cam, i);

    /* dark frame pulls the eye to the fight */
    for (i = 0; i < 4; i++) {
        int t = s->h / 90 * (4 - i);
        uint32_t edge = 0x0004060Cu + (uint32_t)i * 0x00020304u;
        fill_rect(s, 0, 0, s->w, t / 2, edge);
        fill_rect(s, 0, s->h - t / 2, s->w, s->h, edge);
        fill_rect(s, 0, 0, t / 2, s->h, edge);
        fill_rect(s, s->w - t / 2, 0, s->w, s->h, edge);
    }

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
            text(s, x, y, px, num, col);
        }
    }
    if (g->over_t == 0 &&
        ((g->count > 0 && g->count <= 3 * COUNT_STEP) || (g->count == 0 && g->round_t < 30))) {
        char num[2] = { (char)('0' + (g->count + COUNT_STEP - 1) / COUNT_STEP), 0 };
        int left = g->count % COUNT_STEP;               /* numbers pop in */
        int px = s->h / 40 + (left > COUNT_STEP - 8 ? (left - COUNT_STEP + 8) / 2 : 0);
        const char *word = g->count > 0 ? num : "FIGHT!";
        text(s, s->w / 2 + px / 2, s->h / 4 + px / 2, px, word, 0x00080C18u);
        text(s, s->w / 2, s->h / 4, px, word, g->count > 0 ? 0x00FFFFFFu : 0x00FFD83Du);
    }
    if (g->count > 0) {                                 /* which stage this is */
        static const char *const NAME[NSTAGES] = {
            "ICE", "WAREHOUSE", "SPIKES", "CHAINS", "BIG BALL", "FOREST", "TOWERS",
            "SNAKE PIT", "ARENA", "CRUSHERS", "FACTORY", "SNAKE RAIN", "LAVA"
        };
        draw_text(s, s->w / 2, s->h / 24, s->h / 180, NAME[g->stage], 0x00E8ECF8u);
    }
    if (g->over_t > 8 && g->over_t <= WIN_HOLD + SLIDE && g->winner >= 0) {
        static const char *const PRAISE[4] = {
            "LEGENDARY!", "TOO EASY!", "UNTOUCHABLE!", "STICKTASTIC!"
        };
        int big = s->h / 55, t = g->over_t - 8;         /* slams in, settles */
        int px = t < 8 ? big + (8 - t) : big;
        draw_text(s, s->w / 2, s->h / 3, px, PRAISE[g->praise], g->pl[g->winner].color);
    }
}
