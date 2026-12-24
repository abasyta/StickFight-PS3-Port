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

/* Thick line with round ends; a == b draws a disc. */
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

static void draw_player(const Surface *s, const Camera *cam, const Player *pl)
{
    static const int limb[][2] = {
        { P_CHEST, P_ELBOW_L }, { P_ELBOW_L, P_HAND_L },
        { P_HIP, P_KNEE_L },    { P_KNEE_L, P_FOOT_L },
        { P_CHEST, P_HIP },     { P_HEAD, P_CHEST },
        { P_HIP, P_KNEE_R },    { P_KNEE_R, P_FOOT_R },
        { P_CHEST, P_ELBOW_R }, { P_ELBOW_R, P_HAND_R },
    };
    Vec w[NPOINTS], p[NPOINTS];
    int i;

    if (pl->ragdoll) {
        for (i = 0; i < NPOINTS; i++) w[i] = pl->p[i];
    } else {
        game_pose(pl, w);
        if (pl->getup_t > 0) {          /* blend from where the body lay */
            float k = pl->getup_t / 14.0f;
            for (i = 0; i < NPOINTS; i++) {
                w[i].x += (pl->p[i].x - w[i].x) * k;
                w[i].y += (pl->p[i].y - w[i].y) * k;
            }
        }
    }
    for (i = 0; i < NPOINTS; i++)
        p[i] = to_screen(s, cam, w[i].x, w[i].y - 4);   /* lift by limb radius */
    for (i = 0; i < 10; i++)
        capsule(s, p[limb[i][0]], p[limb[i][1]], 4.5f * cam->zoom, pl->color);
    capsule(s, p[P_HEAD], p[P_HEAD], 14.0f * cam->zoom, pl->color);
}

void render_game(const Surface *s, const Game *g)
{
    const Camera *c = &g->cam;
    int i, j;

    /* sky in horizontal bands */
    for (i = 0; i < 16; i++) {
        uint32_t col = ((uint32_t)(18 + i * 3) << 16) |
                       ((uint32_t)(16 + i * 2) << 8) | (uint32_t)(40 + i * 4);
        fill_rect(s, 0, s->h * i / 16, s->w, s->h * (i + 1) / 16, col);
    }

    /* distant towers, moving slower than the arena */
    for (i = -6; i <= 6; i++) {
        Camera far = *c;
        float h = 180.0f + (float)(((i + 6) * 97) % 230);
        far.x *= 0.35f; far.y *= 0.35f;
        far.zoom = (c->zoom + s->h / 720.0f) * 0.5f;
        world_rect(s, &far, i * 210.0f - 60, 420 - h, 120, h + 900, 0x00231F45u);
    }

    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        world_rect(s, c, b->x, b->y, b->w, b->h, 0x006B5B95u);
        world_rect(s, c, b->x, b->y, b->w, 7, 0x00F2C14Eu);
    }

    for (i = 0; i < NPLAYERS; i++)
        draw_player(s, c, &g->pl[i]);

    /* score: one square per knock-out, up to 10 */
    for (i = 0; i < NPLAYERS; i++) {
        int u = s->h / 40;
        for (j = 0; j < g->pl[i].score && j < 10; j++) {
            int x = i ? s->w - (j + 3) * (u + 6) : (j + 2) * (u + 6);
            fill_rect(s, x, s->h / 12, x + u, s->h / 12 + u, g->pl[i].color);
        }
    }
}
