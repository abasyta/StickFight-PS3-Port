#include <math.h>
#include <string.h>
#include "game.h"

#define GRAVITY     0.7f
#define RUN_SPEED   7.0f
#define JUMP_SPEED  15.5f
#define MAX_FALL    24.0f
#define HARD_FALL   19.0f   /* landing faster than this knocks you down */
#define HALF_W      16.0f
#define BODY_H      100.0f
#define KILL_Y      1100.0f
#define PUNCH_LEN   18
#define GETUP_LEN   14

const Block g_blocks[] = {
    {  -520,   300, 1040, 80, 0 },   /* main floor */
    {  -470,   130,  220, 24, 1 },   /* left ledge  */
    {   250,   130,  220, 24, 1 },   /* right ledge */
    {  -130,   -40,  260, 24, 1 },   /* top ledge   */
};
const int g_nblocks = sizeof(g_blocks) / sizeof(g_blocks[0]);

static const struct { int a, b; float len; } BONES[] = {
    { P_HEAD,  P_CHEST,   20 }, { P_CHEST,   P_HIP,     34 },
    { P_CHEST, P_ELBOW_L, 22 }, { P_ELBOW_L, P_HAND_L,  22 },
    { P_CHEST, P_ELBOW_R, 22 }, { P_ELBOW_R, P_HAND_R,  22 },
    { P_HIP,   P_KNEE_L,  24 }, { P_KNEE_L,  P_FOOT_L,  24 },
    { P_HIP,   P_KNEE_R,  24 }, { P_KNEE_R,  P_FOOT_R,  24 },
    { P_HEAD,  P_HIP,     52 },      /* stops the torso folding in half */
};
#define NBONES ((int)(sizeof(BONES) / sizeof(BONES[0])))

static void spawn(Player *pl, int idx)
{
    int score = pl->score;
    uint32_t color = pl->color;
    memset(pl, 0, sizeof(*pl));
    pl->score = score;
    pl->color = color;
    pl->x = idx ? 250.0f : -250.0f;
    pl->y = 300.0f;
    pl->dir = idx ? -1 : 1;
    pl->grounded = 1;
}

void game_init(Game *g)
{
    int i;
    memset(g, 0, sizeof(*g));
    g->pl[0].color = 0x00FF5A4Eu;
    g->pl[1].color = 0x0049B6FFu;
    for (i = 0; i < NPLAYERS; i++)
        spawn(&g->pl[i], i);
    g->cam.y = 180.0f;
    g->cam.zoom = 1.0f;
}

static void set(Vec *v, float x, float y) { v->x = x; v->y = y; }

/* Skeleton for a character that is standing, running, jumping or punching. */
void game_pose(const Player *pl, Vec o[NPOINTS])
{
    float x = pl->x, y = pl->y, d = (float)pl->dir;
    float s = sinf(pl->walk), c = cosf(pl->walk);
    float run = fabsf(pl->vx) / RUN_SPEED;

    set(&o[P_HIP],   x, y - 46);
    set(&o[P_CHEST], x + d * run * 5, y - 80);
    set(&o[P_HEAD],  x + d * run * 8, y - 100);

    if (!pl->grounded) {
        set(&o[P_KNEE_L], x + d * 16, y - 32);
        set(&o[P_FOOT_L], x + d * 4,  y - 12);
        set(&o[P_KNEE_R], x - d * 6,  y - 24);
        set(&o[P_FOOT_R], x - d * 20, y - 6);
        set(&o[P_ELBOW_L], x + d * 20, y - 82);
        set(&o[P_HAND_L],  x + d * 30, y - 100);
        set(&o[P_ELBOW_R], x - d * 20, y - 82);
        set(&o[P_HAND_R],  x - d * 30, y - 100);
    } else {
        set(&o[P_KNEE_L], x + s * 16 * run - 6, y - 23 - fmaxf(c, 0) * 8 * run);
        set(&o[P_FOOT_L], x + s * 26 * run - 10, y - fmaxf(c, 0) * 14 * run);
        set(&o[P_KNEE_R], x - s * 16 * run + 6, y - 23 - fmaxf(-c, 0) * 8 * run);
        set(&o[P_FOOT_R], x - s * 26 * run + 10, y - fmaxf(-c, 0) * 14 * run);
        set(&o[P_ELBOW_L], x - s * 18 * run - 12, y - 62);
        set(&o[P_HAND_L],  x - s * 28 * run - 16, y - 44);
        set(&o[P_ELBOW_R], x + s * 18 * run + 12, y - 62);
        set(&o[P_HAND_R],  x + s * 28 * run + 16, y - 44);
    }

    if (pl->punch_t > 0) {
        int t = PUNCH_LEN - pl->punch_t;
        float ext = t < 6 ? t / 6.0f : (PUNCH_LEN - t) / 12.0f;
        set(&o[P_ELBOW_R], x + d * (4 + 24 * ext), y - 76);
        set(&o[P_HAND_R],  x + d * (16 + 40 * ext), y - 78);
    }
}

static void knock_down(Player *pl, float ix, float iy)
{
    int i;
    Vec pose[NPOINTS];
    game_pose(pl, pose);
    for (i = 0; i < NPOINTS; i++) {
        /* upper body gets more of the hit, so the body spins */
        float k = pose[i].y < pl->y - 60 ? 1.25f : 0.8f;
        pl->p[i] = pose[i];
        pl->old[i].x = pose[i].x - (pl->vx + ix * k);
        pl->old[i].y = pose[i].y - (pl->vy + iy * k);
    }
    pl->ragdoll = 1;
    pl->rag_t = 0;
    pl->punch_t = 0;
    pl->getup_t = 0;
    pl->grounded = 0;
}

/* Returns the top of the first surface under (x,y), or KILL_Y if none. */
static float floor_below(float x, float y)
{
    float best = KILL_Y;
    int i;
    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        if (x >= b->x && x <= b->x + b->w && b->y >= y && b->y < best)
            best = b->y;
    }
    return best;
}

static void collide_point(Vec *p, Vec *old)
{
    int i;
    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        if (p->x <= b->x || p->x >= b->x + b->w || p->y <= b->y || p->y >= b->y + b->h)
            continue;
        if (old->y <= b->y + 0.5f) {                /* landed on top */
            p->y = b->y;
            old->x = p->x - (p->x - old->x) * 0.7f; /* friction */
        } else if (!b->oneway) {
            if (old->x <= b->x)             p->x = b->x;
            else if (old->x >= b->x + b->w) p->x = b->x + b->w;
            else if (old->y >= b->y + b->h) p->y = b->y + b->h;
            else                            p->y = b->y;
        }
    }
}

static void update_ragdoll(Player *pl)
{
    int i, it;
    float speed = 0, under;

    for (i = 0; i < NPOINTS; i++) {
        Vec cur = pl->p[i];
        float vx = (cur.x - pl->old[i].x) * 0.99f;
        float vy = (cur.y - pl->old[i].y) * 0.99f + GRAVITY;
        if (vy > MAX_FALL) vy = MAX_FALL;
        pl->old[i] = cur;
        pl->p[i].x += vx;
        pl->p[i].y += vy;
    }
    for (it = 0; it < 6; it++) {
        for (i = 0; i < NBONES; i++) {
            Vec *a = &pl->p[BONES[i].a], *b = &pl->p[BONES[i].b];
            float dx = b->x - a->x, dy = b->y - a->y;
            float d = sqrtf(dx * dx + dy * dy), k;
            if (d < 0.001f) continue;
            k = (d - BONES[i].len) / d * 0.5f;
            a->x += dx * k; a->y += dy * k;
            b->x -= dx * k; b->y -= dy * k;
        }
        for (i = 0; i < NPOINTS; i++)
            collide_point(&pl->p[i], &pl->old[i]);
    }

    pl->rag_t++;
    pl->x = pl->p[P_HIP].x;
    pl->y = pl->p[P_HIP].y;
    speed = fabsf(pl->p[P_HIP].x - pl->old[P_HIP].x) +
            fabsf(pl->p[P_HIP].y - pl->old[P_HIP].y);

    /* get up once the body has settled on something */
    under = floor_below(pl->x, pl->y - 2);
    if (pl->rag_t > 60 && under - pl->y < 30 && (speed < 1.5f || pl->rag_t > 180)) {
        pl->y = under;
        pl->grounded = 1;
    } else if (pl->rag_t > 240) {
        /* snagged on an edge: recover in the air and let normal physics drop it */
        float feet = pl->y + 46, top = floor_below(pl->x, pl->y - 30);
        pl->y = top < feet ? top : feet;
        pl->grounded = 0;
    } else {
        return;
    }
    pl->ragdoll = 0;
    pl->vx = pl->vy = 0;
    pl->getup_t = GETUP_LEN;
}

static void update_walking(Player *pl, const Input *in)
{
    float prev_y, fall;
    int i;

    if (pl->getup_t > 0) { pl->getup_t--; return; }

    pl->vx += (in->move * RUN_SPEED - pl->vx) * (pl->grounded ? 0.35f : 0.15f);
    if (in->move > 0.2f)  pl->dir = 1;
    if (in->move < -0.2f) pl->dir = -1;

    if (in->jump && !pl->prev_jump && pl->grounded) {
        pl->vy = -JUMP_SPEED;
        pl->grounded = 0;
    }
    if (in->punch && !pl->prev_punch && pl->punch_t == 0) {
        pl->punch_t = PUNCH_LEN;
        pl->has_hit = 0;
    } else if (pl->punch_t > 0) {
        pl->punch_t--;
    }

    pl->vy += GRAVITY;
    if (pl->vy > MAX_FALL) pl->vy = MAX_FALL;

    /* horizontal, then vertical */
    pl->x += pl->vx;
    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        if (b->oneway) continue;
        if (pl->x + HALF_W > b->x && pl->x - HALF_W < b->x + b->w &&
            pl->y > b->y && pl->y - BODY_H < b->y + b->h) {
            pl->x = pl->x < b->x + b->w * 0.5f ? b->x - HALF_W : b->x + b->w + HALF_W;
            pl->vx = 0;
        }
    }

    prev_y = pl->y;
    fall = pl->vy;
    pl->y += pl->vy;
    pl->grounded = 0;
    for (i = 0; i < g_nblocks; i++) {
        const Block *b = &g_blocks[i];
        if (pl->x + HALF_W <= b->x || pl->x - HALF_W >= b->x + b->w)
            continue;
        if (pl->vy >= 0 && prev_y <= b->y && pl->y >= b->y) {
            pl->y = b->y;
            pl->vy = 0;
            pl->grounded = 1;
        } else if (!b->oneway && pl->vy < 0 &&
                   prev_y - BODY_H >= b->y + b->h && pl->y - BODY_H < b->y + b->h) {
            pl->y = b->y + b->h + BODY_H;
            pl->vy = 0;
        }
    }

    if (pl->grounded && fabsf(pl->vx) > 0.5f) pl->walk += fabsf(pl->vx) * 0.045f;
    else if (pl->grounded) pl->walk = 0;

    if (pl->grounded && fall > HARD_FALL)
        knock_down(pl, 0, -3);
}

static void check_punches(Game *g)
{
    int i, j;
    for (i = 0; i < NPLAYERS; i++) {
        Player *a = &g->pl[i];
        int t = PUNCH_LEN - a->punch_t;
        if (a->ragdoll || a->punch_t == 0 || a->has_hit || t < 4 || t > 9)
            continue;
        for (j = 0; j < NPLAYERS; j++) {
            Player *b = &g->pl[j];
            float fwd = (b->x - a->x) * a->dir;
            if (i == j || b->ragdoll) continue;
            if (fwd > 0 && fwd < 80 && fabsf(b->y - a->y) < 70) {
                a->has_hit = 1;
                knock_down(b, a->dir * 11.0f, -8.0f);
            }
        }
    }
}

static void push_apart(Game *g)
{
    Player *a = &g->pl[0], *b = &g->pl[1];
    float dx = b->x - a->x, overlap = HALF_W * 2 - fabsf(dx), s;
    if (a->ragdoll || b->ragdoll || overlap <= 0 || fabsf(b->y - a->y) >= BODY_H)
        return;
    s = dx >= 0 ? 1.0f : -1.0f;
    a->x -= s * overlap * 0.5f;
    b->x += s * overlap * 0.5f;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void update_camera(Game *g, int sw, int sh)
{
    const Player *a = &g->pl[0], *b = &g->pl[1];
    float ax = clampf(a->x, -800, 800), bx = clampf(b->x, -800, 800);
    float ay = clampf(a->y, -450, 500), by = clampf(b->y, -450, 500);
    float base = sh / 720.0f;
    float tx = (ax + bx) * 0.5f, ty = (ay + by) * 0.5f - 50;
    float zx = sw / (fabsf(ax - bx) + 560), zy = sh / (fabsf(ay - by) + 420);
    float tz = clampf(zx < zy ? zx : zy, 0.6f * base, 1.5f * base);

    g->cam.x += (tx - g->cam.x) * 0.08f;
    g->cam.y += (ty - g->cam.y) * 0.08f;
    g->cam.zoom += (tz - g->cam.zoom) * 0.06f;
}

void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h)
{
    int i;
    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        if (pl->ragdoll) update_ragdoll(pl);
        else             update_walking(pl, &in[i]);
        pl->prev_jump = in[i].jump;
        pl->prev_punch = in[i].punch;
    }
    check_punches(g);
    push_apart(g);
    for (i = 0; i < NPLAYERS; i++) {
        if (g->pl[i].y > KILL_Y) {
            g->pl[1 - i].score++;
            spawn(&g->pl[i], i);
        }
    }
    update_camera(g, screen_w, screen_h);
}
