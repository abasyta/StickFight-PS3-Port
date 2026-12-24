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
        for (x = x0; x < x1; x++) {
            float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
            float t = len2 > 0 ? (px * dx + py * dy) / len2 : 0, ex, ey;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            ex = px - dx * t; ey = py - dy * t;
            if (ex * ex + ey * ey <= r * r) row[x] = c;
        }
    }
}

/* 5x7 pixel letters, only the ones the game prints. */
static const struct { char ch; unsigned char row[7]; } FONT[] = {
    { 'B', { 30, 17, 17, 30, 17, 17, 30 } }, { 'I', { 14, 4, 4, 4, 4, 4, 14 } },
    { 'N', { 17, 25, 21, 19, 17, 17, 17 } }, { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
    { 'P', { 30, 17, 17, 30, 16, 16, 16 } }, { 'S', { 15, 16, 16, 14, 1, 1, 30 } },
    { 'T', { 31, 4, 4, 4, 4, 4, 4 } },       { 'W', { 17, 17, 17, 21, 21, 21, 10 } },
    { '1', { 4, 12, 4, 4, 4, 4, 14 } },      { '2', { 14, 17, 1, 2, 4, 8, 31 } },
    { '3', { 30, 1, 1, 14, 1, 1, 30 } },     { '4', { 2, 6, 10, 18, 31, 2, 2 } },
    { '!', { 4, 4, 4, 4, 4, 0, 4 } },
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

static void world_line(const Surface *s, const Camera *c, float x0, float y0,
                       float x1, float y1, float r, uint32_t col)
{
    capsule(s, to_screen(s, c, x0, y0), to_screen(s, c, x1, y1), r * c->zoom, col);
}

/* (x,y) is the grip; dir is where the barrel points. */
static void draw_gun(const Surface *s, const Camera *c, int type,
                     float x, float y, int dir)
{
    float len = type == W_SHOTGUN ? 34 : 18;
    world_line(s, c, x - dir * 3, y - 3, x + dir * len, y - 3,
               type == W_SHOTGUN ? 4.5f : 3.5f, 0x00E9EEF5u);
    world_line(s, c, x, y - 2, x - dir * 4, y + 7, 3.0f, 0x00E9EEF5u);
    if (type == W_SHOTGUN)
        world_line(s, c, x - dir * 4, y - 2, x - dir * 15, y + 5, 4.0f, 0x00C08552u);
}

static void draw_player(const Surface *s, const Game *g, int idx, int leader)
{
    static const int limb[][2] = {
        { P_CHEST, P_ELBOW_L }, { P_ELBOW_L, P_HAND_L },
        { P_HIP, P_KNEE_L },    { P_KNEE_L, P_FOOT_L },
        { P_CHEST, P_HIP },     { P_HEAD, P_CHEST },
        { P_HIP, P_KNEE_R },    { P_KNEE_R, P_FOOT_R },
        { P_CHEST, P_ELBOW_R }, { P_ELBOW_R, P_HAND_R },
    };
    const Camera *cam = &g->cam;
    const Player *pl = &g->pl[idx];
    Vec w[NPOINTS], p[NPOINTS], head;
    int i;

    if (pl->ragdoll) {
        for (i = 0; i < NPOINTS; i++) w[i] = pl->p[i];
    } else {
        game_pose(pl, w);
        if (pl->getup_t > 0) {          /* blend from where the body lay */
            float k = pl->getup_t / (float)GETUP_LEN;
            for (i = 0; i < NPOINTS; i++) {
                w[i].x += (pl->p[i].x - w[i].x) * k;
                w[i].y += (pl->p[i].y - w[i].y) * k;
            }
        }
    }
    for (i = 0; i < NPOINTS; i++)
        p[i] = to_screen(s, cam, w[i].x, w[i].y - 3);   /* lift by limb radius */
    for (i = 0; i < 10; i++)
        capsule(s, p[limb[i][0]], p[limb[i][1]], 3.3f * cam->zoom, pl->color);
    disc(s, p[P_HEAD].x, p[P_HEAD].y, 12.5f * cam->zoom, pl->color);

    if (pl->dead) return;
    if (pl->weapon != W_NONE)
        draw_gun(s, cam, pl->weapon, w[P_HAND_R].x, w[P_HAND_R].y, pl->dir);

    head = w[P_HEAD];
    if (idx == leader) {                /* crown for whoever is ahead */
        int k;
        world_rect(s, cam, head.x - 11, head.y - 26, 22, 7, 0x00FFD83Du);
        for (k = -1; k <= 1; k++)
            world_line(s, cam, head.x + k * 9, head.y - 25,
                       head.x + k * 10, head.y - 33, 2.5f, 0x00FFD83Du);
    }
    {   /* name tag and health bar */
        char tag[4] = { 'P', (char)('1' + idx), 0, 0 };
        Vec t = to_screen(s, cam, head.x, head.y - 56);
        int px = s->h >= 700 ? 2 : 1, half = 14 * px;
        text(s, (int)t.x, (int)t.y, px, pl->human ? tag : "BOT", pl->color);
        fill_rect(s, (int)t.x - half, (int)t.y + 9 * px,
                  (int)t.x + half, (int)t.y + 11 * px, 0x003A4060u);
        fill_rect(s, (int)t.x - half, (int)t.y + 9 * px,
                  (int)t.x - half + 2 * half * pl->hp / 100, (int)t.y + 11 * px,
                  pl->color);
    }
}

void render_game(const Surface *s, const Game *g)
{
    Camera c = g->cam;
    Game view_game;
    const Camera *cam = &c;
    int i, j, leader = -1, best = 0, tie = 0;

    if (g->shake > 0.5f) {              /* screen shake */
        c.x += sinf(g->frame * 2.9f) * g->shake;
        c.y += cosf(g->frame * 3.7f) * g->shake;
    }

    /* night sky */
    for (i = 0; i < 12; i++) {
        uint32_t col = ((uint32_t)(10 + i) << 16) |
                       ((uint32_t)(17 + i * 2) << 8) | (uint32_t)(38 + i * 3);
        fill_rect(s, 0, s->h * i / 12, s->w, s->h * (i + 1) / 12, col);
    }
    /* far-off rounded hills, moving slower than the stage */
    for (i = 0; i < 7; i++) {
        Camera far = c;
        far.x *= 0.3f; far.y *= 0.3f;
        far.zoom = (c.zoom + s->h / 720.0f) * 0.5f;
        world_disc(s, &far, -780.0f + i * 260, 520.0f + (i * 83) % 140,
                   190.0f + (i * 61) % 90, 0x00172244u);
    }
    /* drifting dust */
    for (i = 0; i < 60; i++) {
        int x = (int)((i * 397u + g->frame / (2 + i % 3)) % (uint32_t)s->w);
        int y = (int)((i * 211u + g->frame / 4) % (uint32_t)s->h);
        fill_rect(s, x, y, x + 2, y + 2, 0x005B6C9Cu);
    }

    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        world_rect(s, cam, b->x, b->y, b->w, b->h, 0x00275A6Eu);
        world_rect(s, cam, b->x, b->y, b->w, 8, 0x00A8E6D9u);
        for (j = 20; j < (int)b->w - 10; j += 44)       /* little drips */
            world_disc(s, cam, b->x + j, b->y + 8,
                       4.0f + (j * 7 + i) % 5, 0x00A8E6D9u);
    }

    for (i = 0; i < MAX_DROPS; i++) {
        const Drop *d = &g->drop[i];
        if (d->type == W_NONE) continue;
        if (d->vy > 0)                  /* light beam: everyone sees it coming */
            world_rect(s, cam, d->x - 2, d->y - 190, 4, 170, 0x008A84B8u);
        world_disc(s, cam, d->x, d->y - 9, 15.0f + (g->frame / 8) % 4, 0x004A4A78u);
        draw_gun(s, cam, d->type, d->x - 6, d->y - 8, 1);
    }

    for (i = 0; i < NPLAYERS; i++) {
        if (g->pl[i].score > best) { best = g->pl[i].score; leader = i; tie = 0; }
        else if (g->pl[i].score == best && best > 0) tie = 1;
    }
    if (tie) leader = -1;

    view_game.cam = c;                  /* shaken camera for the fighters */
    for (i = 0; i < NPLAYERS; i++) {
        view_game.pl[i] = g->pl[i];
        draw_player(s, &view_game, i, leader);
    }

    for (i = 0; i < MAX_BULLETS; i++) {
        const Bullet *b = &g->bullet[i];
        if (b->life <= 0) continue;
        world_line(s, cam, b->x - b->vx * 1.6f, b->y - b->vy * 1.6f,
                   b->x, b->y, 3.0f, 0x00FF9A2Eu);
        world_disc(s, cam, b->x, b->y, 4.5f, 0x00FFF3A8u);
    }
    for (i = 0; i < MAX_PARTS; i++) {
        const Part *p = &g->part[i];
        if (p->life > 0)
            world_disc(s, cam, p->x, p->y,
                       p->size * (p->life > 12 ? 1.0f : p->life / 12.0f), p->color);
    }

    /* scoreboard */
    for (i = 0; i < NPLAYERS; i++) {
        int px = s->h >= 700 ? 4 : 2, x = s->w * (2 * i + 1) / 8;
        char tag[3] = { 'P', (char)('1' + i), 0 };
        text(s, x, s->h / 18, px, tag, g->pl[i].color);
        for (j = 0; j < g->pl[i].score && j < 10; j++)
            fill_rect(s, x - 50 + j * 10, s->h / 18 + 9 * px,
                      x - 50 + j * 10 + 7, s->h / 18 + 9 * px + 7, g->pl[i].color);
    }
    if (g->over_t > 0 && g->winner >= 0) {
        char msg[9] = "P1 WINS!";
        msg[1] = (char)('1' + g->winner);
        text(s, s->w / 2, s->h / 6, s->h / 72, msg, g->pl[g->winner].color);
    }
}
