#include <math.h>
#include <string.h>
#include "game.h"

#define GRAVITY     0.65f
#define RUN_SPEED   7.0f
#define JUMP_SPEED  16.4f
#define MAX_FALL    22.0f
#define HARD_FALL   20.0f   /* landing faster than this knocks you down */
#define HALF_W      (16.0f * PS)
#define AIR_RECOVER 18      /* frames of tumbling before you can act again */
#define BODY_H      (100.0f * PS)

static const struct { int a, b; float len; } BONES[] = {
    { P_HEAD,  P_CHEST,   20 }, { P_CHEST,   P_HIP,     34 },
    { P_CHEST, P_ELBOW_L, 22 }, { P_ELBOW_L, P_HAND_L,  22 },
    { P_CHEST, P_ELBOW_R, 22 }, { P_ELBOW_R, P_HAND_R,  22 },
    { P_HIP,   P_KNEE_L,  24 }, { P_KNEE_L,  P_FOOT_L,  24 },
    { P_HIP,   P_KNEE_R,  24 }, { P_KNEE_R,  P_FOOT_R,  24 },
    { P_HEAD,  P_HIP,     52 },      /* stops the torso folding in half */
};
#define NBONES ((int)(sizeof(BONES) / sizeof(BONES[0])))

/* How hard each joint pulls towards the pose. Loose arms give the wobble. */
static const float MUSCLE[NPOINTS] = {
    0.17f, 0.27f, 0.48f, 0.11f, 0.08f, 0.11f, 0.08f, 0.24f, 0.32f, 0.24f, 0.32f
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void set(Vec *v, float x, float y) { v->x = x; v->y = y; }

int game_rand(Game *g, int n)
{
    g->seed ^= g->seed << 13;
    g->seed ^= g->seed >> 17;
    g->seed ^= g->seed << 5;
    return (int)(g->seed % (uint32_t)n);
}

/* ---------------------------------------------------------------- stages */

static Block *add_block(Game *g, float x, float y, float w, float h, int oneway, int hp)
{
    Block *b = &g->block[g->nblocks++];
    memset(b, 0, sizeof(*b));
    b->x = b->hx = x; b->y = b->hy = y; b->w = w; b->h = h;
    b->oneway = oneway; b->hp = hp;
    return b;
}

/* A crate standing on the grid is simply a solid block. */
static void put_crate(Game *g, float x, float y, int hp)
{
    Block *b = 0;
    int i;
    for (i = 0; i < g->nblocks && !b; i++)
        if (g->block[i].crate && g->block[i].hp <= 0) b = &g->block[i];
    if (!b) {
        if (g->nblocks >= MAX_BLOCKS) return;
        b = &g->block[g->nblocks++];
    }
    memset(b, 0, sizeof(*b));
    b->x = b->hx = x; b->y = b->hy = y; b->w = b->h = CRATE;
    b->hp = hp; b->crate = 1;
}

/* A column of n crates standing on the surface at y. */
static void stack(Game *g, float x, float y, int n)
{
    while (n-- > 0) {
        y -= CRATE;
        put_crate(g, x, y, 70);
    }
}

static void add_spikes(Game *g, float x, float y, float w, float h, int dir)
{
    Spike *s = &g->spike[g->nspikes++];
    memset(s, 0, sizeof(*s));
    s->x = x; s->y = y; s->w = w; s->h = h; s->dir = dir;
}

static void add_walls(Game *g, float half)
{
    add_block(g, -half - 40, -700, 40, 1000, 0, 99999);
    add_block(g, half, -700, 40, 1000, 0, 99999);
}

static void swing(Block *b, float ax, float ay, float phase)
{
    b->ax = ax; b->ay = ay; b->phase = phase;
}

static void add_saw(Game *g, float x, float y, float r, float ax, float phase)
{
    Saw *s = &g->saw[g->nsaws++];
    s->x = s->hx = x; s->y = s->hy = y; s->r = r; s->ax = ax; s->phase = phase;
}

static Snake *add_snake(Game *g, float x, float y, int owner, int life)
{
    Snake *s = 0;
    int i;
    for (i = 0; i < g->nsnakes && !s; i++)
        if (g->snake[i].hp <= 0) s = &g->snake[i];
    if (!s) {
        if (g->nsnakes >= MAX_SNAKES) return 0;
        s = &g->snake[g->nsnakes++];
    }
    memset(s, 0, sizeof(*s));
    s->x = x; s->y = y; s->vx = x < 0 ? 1.0f : -1.0f;
    s->hp = 34; s->bite = 50; s->owner = owner; s->life = life;
    return s;
}

static void build_stage(Game *g)
{
    int i, s;
    Block *b;
    g->nblocks = g->nspikes = g->nsaws = g->nsnakes = 0;
    memset(g->loose, 0, sizeof(g->loose));
    memset(&g->ball, 0, sizeof(g->ball));
    memset(&g->hole, 0, sizeof(g->hole));
    switch (g->stage) {
    case STAGE_ICE:                                 /* breakable everything */
        for (i = 0; i < 12; i++)
            add_block(g, -780.0f + i * 130, 300, 130, 70, 0, 100);
        for (s = -1; s <= 1; s += 2) {
            add_block(g, s * 600.0f - 110, 150, 110, 24, 1, 70);
            add_block(g, s * 600.0f, 150, 110, 24, 1, 70);
            add_block(g, s * 260.0f - 110, 150, 110, 24, 1, 70);
            add_block(g, s * 260.0f, 150, 110, 24, 1, 70);
            add_block(g, s * 430.0f - 100, 0, 200, 24, 1, 70);
        }
        add_block(g, -130, -130, 130, 24, 1, 70);
        add_block(g, 0, -130, 130, 24, 1, 70);
        break;
    case STAGE_CRATES: {                            /* a warehouse gone mad */
        static const int H[24] = { 2, 3, 3, 1, 2, 5, 5, 2, 1, 3, 4, 2,
                                   2, 4, 3, 1, 2, 5, 5, 2, 1, 3, 3, 2 };
        add_block(g, -672, 420, 1344, 280, 0, 99999);
        for (i = 0; i < 24; i++)
            stack(g, -672.0f + i * CRATE, 420, H[i]);
        for (s = -1; s <= 1; s += 2)                /* bridges up high */
            for (i = 0; i < 4; i++)
                add_block(g, s * 320.0f - 112 + i * CRATE, 20, CRATE, 24, 1, 70);
        break;
    }
    case STAGE_SPIKES:                              /* one slip and you are kebab */
        add_block(g, -720, 150, 300, 600, 0, 99999);
        add_block(g, 420, 150, 300, 600, 0, 99999);
        add_block(g, -170, 150, 340, 60, 0, 99999);
        add_block(g, -350, 0, 120, 24, 1, 120);
        add_block(g, 230, 0, 120, 24, 1, 120);
        add_block(g, -80, -130, 160, 24, 1, 120);
        add_spikes(g, -170, 210, 340, 26, 1);
        add_spikes(g, -420, 210, 24, 310, 3);
        add_spikes(g, 396, 210, 24, 310, 2);
        add_spikes(g, -420, 500, 840, 140, 0);
        break;
    case STAGE_CHAINS:                              /* hanging decks and saws */
        add_block(g, -300, 300, 600, 36, 0, 500);
        for (s = -1; s <= 1; s += 2) {
            b = add_block(g, s * 620.0f - 120, 300, 240, 30, 1, 140); swing(b, 34, 0, s + 1.0f);
            b = add_block(g, s * 390.0f - 110, 150, 220, 26, 1, 110); swing(b, 0, 26, s * 2.0f);
            add_block(g, s * 600.0f - 90, 0, 180, 26, 1, 110);
        }
        b = add_block(g, -130, 0, 260, 26, 1, 130); swing(b, 120, 0, 1.6f);
        b = add_block(g, -100, -150, 200, 26, 1, 110);
        add_saw(g, 0, 500, 60, 600, 0.0f);
        add_saw(g, 0, -330, 46, 450, 2.0f);
        break;
    case STAGE_BOULDER:                             /* hide in a hole, keep low */
        add_block(g, -750, GROUND_Y, 422, 400, 0, 99999);
        add_block(g, -272, GROUND_Y, 244, 400, 0, 99999);
        add_block(g, 28, GROUND_Y, 244, 400, 0, 99999);
        add_block(g, 328, GROUND_Y, 422, 400, 0, 99999);
        for (i = -1; i <= 1; i++)                   /* the bottoms of the holes */
            add_block(g, i * 300.0f - 28, GROUND_Y + 62, 56, 338, 0, 99999);
        add_walls(g, 750);
        break;
    case STAGE_FOREST:                              /* terraces and lanterns */
        add_block(g, -700, 320, 520, 90, 0, 99999);
        add_block(g, 180, 320, 520, 90, 0, 99999);
        add_block(g, -180, 200, 360, 60, 0, 99999);
        for (s = -1; s <= 1; s += 2) {
            add_block(g, s * 640.0f - 90, 150, 180, 30, 1, 130);
            add_block(g, s * 400.0f - 85, 60, 170, 30, 1, 130);
            add_block(g, s * 160.0f - 70, -60, 140, 30, 1, 130);
            add_block(g, s * 540.0f - 70, -100, 140, 30, 1, 130);
        }
        break;
    case STAGE_TOWERS: {                            /* tall, wobbly, breakable */
        static const int H[6] = { 4, 6, 5, 3, 6, 4 };
        for (i = 0; i < 6; i++) {
            float x = -640.0f + i * 240;
            add_block(g, x - 8, 420, CRATE * 2 + 16, 300, 0, 99999);
            stack(g, x, 420, H[i]);
            stack(g, x + CRATE, 420, H[i] - (i & 1));
        }
        break;
    }
    case STAGE_PIT:                                 /* guns below, snakes too */
        add_block(g, -760, 130, 360, 450, 0, 99999);
        add_block(g, 400, 130, 360, 450, 0, 99999);
        add_block(g, -400, PIT_FLOOR, 800, 220, 0, 99999);
        add_block(g, -240, 120, 130, 24, 1, 110);
        add_block(g, 110, 120, 130, 24, 1, 110);
        add_block(g, -90, -10, 180, 24, 1, 110);
        for (i = 0; i < 8; i++)
            add_snake(g, -350.0f + i * 100, PIT_FLOOR, -1, 0);
        break;
    case STAGE_ARENA:                               /* walled ring, huge saw */
        add_block(g, -750, 300, 1500, 90, 0, 99999);
        add_walls(g, 750);
        for (s = -1; s <= 1; s += 2) {
            add_block(g, s * 500.0f - 120, 150, 240, 26, 1, 140);
            add_block(g, s * 250.0f - 90, 0, 180, 26, 1, 140);
        }
        add_block(g, -100, -150, 200, 26, 1, 140);
        add_saw(g, 0, 302, 58, 600, 1.57f);
        break;
    case STAGE_CRUSHERS:                            /* mind your head */
        add_block(g, -750, 300, 1500, 90, 0, 99999);
        add_walls(g, 750);
        for (i = 0; i < 4; i++) {
            add_spikes(g, -610.0f + i * 350, -700, 170, 0, 1);
            g->spike[i].crush = 1;
            g->spike[i].phase = (i & 1) * 160 + i * 20;
        }
        break;
    case STAGE_RAIN:                                /* it is raining snakes */
        add_block(g, -700, 300, 1400, 80, 0, 99999);
        add_walls(g, 700);
        add_block(g, -520, 150, 220, 26, 1, 120);
        add_block(g, 300, 150, 220, 26, 1, 120);
        add_block(g, -120, 20, 240, 26, 1, 120);
        break;
    case STAGE_LAVA:                                /* climb: the floor is rising */
        add_block(g, -700, 300, 300, 400, 0, 99999);
        add_block(g, 400, 300, 300, 400, 0, 99999);
        add_block(g, -260, 300, 520, 34, 0, 200);
        add_block(g, -560, 160, 200, 26, 1, 150);
        add_block(g, 360, 160, 200, 26, 1, 150);
        add_block(g, -150, 130, 300, 26, 1, 150);
        add_block(g, -350, -20, 200, 26, 1, 150);
        add_block(g, 150, -20, 200, 26, 1, 150);
        add_block(g, -110, -170, 220, 26, 1, 150);
        break;
    default:                                        /* factory: belts and lifts */
        b = add_block(g, -760, 300, 730, 44, 0, 900); b->belt = -1.5f;
        b = add_block(g,   30, 300, 730, 44, 0, 900); b->belt = 1.5f;
        b = add_block(g, -600, 150, 180, 40, 1, 130); swing(b, 0, 34, 0.0f);
        b = add_block(g,  420, 150, 180, 40, 1, 130); swing(b, 0, 34, 3.1f);
        b = add_block(g,  -90,  40, 180, 40, 1, 130); swing(b, 220, 0, 0.0f);
        add_block(g, -360, -100, 180, 30, 1, 130);
        add_block(g,  180, -100, 180, 30, 1, 130);
        add_saw(g, 0, 318, 34, 0, 0.0f);
        break;
    }
}

static const int AMMO[NWEAPONS] = { 0, 7, 4, 3, 30, 3, 3, 14, 10, 1 };

/* Where the four start: x, and a height to look for ground from. */
static const float SPAWN[NSTAGES][NPLAYERS][2] = {
    { { -600, 100 }, { 600, 100 }, { -150, 250 }, { 150, 250 } },       /* ice */
    { { -600, -100 }, { 600, -100 }, { -200, -100 }, { 200, -100 } },   /* crates */
    { { -600, 100 }, { 600, 100 }, { -110, 100 }, { 110, 100 } },       /* spikes */
    { { -390, 100 }, { 390, 100 }, { -200, 250 }, { 200, 250 } },       /* chains */
    { { -600, 200 }, { 600, 200 }, { -150, 200 }, { 150, 200 } },       /* boulder */
    { { -600, 250 }, { 600, 250 }, { -100, 150 }, { 100, 150 } },       /* forest */
    { { -584, -300 }, { 616, -300 }, { -104, -300 }, { 136, -300 } },   /* towers */
    { { -600, 50 }, { 600, 50 }, { -480, 50 }, { 480, 50 } },           /* pit */
    { { -500, 100 }, { 500, 100 }, { -250, -50 }, { 250, -50 } },       /* arena */
    { { -690, 200 }, { 690, 200 }, { -250, 200 }, { 100, 200 } },       /* crushers */
    { { -500, 100 }, { 500, 100 }, { -250, 200 }, { 250, 200 } },       /* factory */
    { { -420, 100 }, { 420, 100 }, { -200, 250 }, { 200, 250 } },       /* rain */
    { { -550, 200 }, { 550, 200 }, { -130, 250 }, { 130, 250 } },       /* lava */
};

static void update_world(Game *g);

const uint32_t game_colors[NCOLORS] = {
    0x00FF5C57u, 0x004FB8FFu, 0x007EE06Au, 0x00FFC93Cu,
    0x00E070FFu, 0x00FF8A2Eu, 0x0040E8D0u, 0x00F0F2F8u
};

static void new_round(Game *g)
{
    int i, k;

    g->stage = g->round % NSTAGES;
    build_stage(g);
    update_world(g);
    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        int score = pl->score, human = pl->human;
        memset(pl, 0, sizeof(*pl));
        pl->score = score;
        pl->human = human;
        pl->color = game_colors[g->color[i]];
        pl->x = SPAWN[g->stage][i][0];
        pl->y = SPAWN[g->stage][i][1];
        {   /* stand on whatever is there right now */
            float top = game_floor_below(g, pl->x, pl->y);
            if (top < KILL_Y) pl->y = top;
        }
        pl->dir = pl->x < 0 ? 1 : -1;
        pl->ax = (float)pl->dir;
        pl->grounded = 1;
        pl->hp = 100;
        pl->on_block = pl->on_crate = -1;
        game_pose(pl, pl->p);
        for (k = 0; k < NPOINTS; k++)
            pl->old[k] = pl->p[k];
        for (k = 0; k < SCARF; k++)
            pl->scarf[k] = pl->scarf_old[k] = pl->p[P_CHEST];
    }
    for (i = g->fighters; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        pl->out = pl->dead = pl->ragdoll = 1;
        pl->hp = 0;
        pl->y = pl->p[P_HIP].y = KILL_Y + 500;
        for (k = 0; k < NPOINTS; k++) pl->p[k].y = pl->old[k].y = KILL_Y + 500;
    }
    memset(g->drop, 0, sizeof(g->drop));
    if (g->stage == STAGE_PIT)
        for (i = 0; i < MAX_DROPS; i++) {
            Drop *d = &g->drop[i];
            d->type = i == 0 ? W_ROCKET : i == 1 ? W_SMG : i == 2 ? W_SHOTGUN : W_PISTOL;
            d->ammo = AMMO[d->type];
            d->x = -240.0f + i * 160; d->y = PIT_FLOOR; d->age = 20;
        }
    memset(g->bullet, 0, sizeof(g->bullet));
    memset(g->part, 0, sizeof(g->part));
    g->drop_timer = 75;
    g->laser_t = 0;
    g->lava = 640.0f;
    g->over_t = 0;
    g->round_t = 0;
    g->count = 3 * COUNT_STEP + SLIDE;
    memset(g->splat, 0, sizeof(g->splat));
    g->winner = -1;
    g->round++;
}

void game_next_round(Game *g) { new_round(g); }

void game_start(Game *g, int fighters, const int color[NPLAYERS])
{
    uint32_t seed = g->seed ? g->seed : 0x2F6E2B1u;
    int i;
    memset(g, 0, sizeof(*g));
    g->seed = seed;
    g->fighters = fighters;
    for (i = 0; i < NPLAYERS; i++) g->color[i] = color[i];
    new_round(g);
    g->cam.y = 130.0f;
    g->cam.zoom = 0.9f;
}

void game_init(Game *g)
{
    memset(g, 0, sizeof(*g));
    int i;
    g->seed = 0x2F6E2B1u;
    g->fighters = NPLAYERS;
    for (i = 0; i < NPLAYERS; i++) g->color[i] = i;
    new_round(g);
    g->cam.y = 130.0f;
    g->cam.zoom = 0.9f;
}

/* --------------------------------------------------------------- effects */

static Part *new_part(Game *g, int kind, float x, float y, uint32_t color)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        Part *p = &g->part[i];
        if (p->life > 0) continue;
        memset(p, 0, sizeof(*p));
        p->kind = kind; p->x = x; p->y = y; p->color = color;
        return p;
    }
    return 0;
}

static void emit(Game *g, int kind, float x, float y, uint32_t color, int n,
                 float speed, float size, int life)
{
    while (n-- > 0) {
        Part *p = new_part(g, kind, x, y, color);
        float a, v;
        if (!p) return;
        a = game_rand(g, 628) / 100.0f;
        v = speed * (30 + game_rand(g, 71)) / 100.0f;
        p->vx = cosf(a) * v;
        p->vy = sinf(a) * v - (kind == FX_SQUARE ? speed * 0.5f : 0);
        p->size = size * (60 + game_rand(g, 81)) / 100.0f;
        p->life = p->max = life * (60 + game_rand(g, 81)) / 100;
    }
}

static void burst(Game *g, float x, float y, uint32_t color, int n, float speed)
{
    emit(g, FX_DOT, x, y, color, n, speed, 4.0f, 30);
}

static void ring(Game *g, float x, float y, float size, uint32_t color)
{
    Part *p = new_part(g, FX_RING, x, y, color);
    if (p) { p->size = size; p->life = p->max = 14; }
}

static void impact(Game *g, float x, float y, uint32_t color)
{
    emit(g, FX_SPARK, x, y, 0x00FFE9A8u, 14, 12.0f, 3.0f, 14);
    emit(g, FX_DOT, x, y, color, 10, 6.0f, 4.0f, 34);
    ring(g, x, y, 46, 0x00FFFFFFu);
}

static void shatter(Game *g, float x, float y, float w, float h)
{
    uint32_t color = g->stage == STAGE_ICE ? 0x0063C3D6u :
                     w == CRATE && h == CRATE ? 0x00B0813Fu : 0x00707C94u;
    int i;
    for (i = 0; i < 20; i++)
        emit(g, FX_SQUARE, x + game_rand(g, (int)w), y + game_rand(g, (int)h),
             color, 1, 7.0f, 9.0f, 70);
    emit(g, FX_SMOKE, x + w / 2, y + h / 2, 0x009AA6BCu, 8, 2.5f, 20.0f, 36);
    if (g->shake < 10) g->shake = 10;
    g->sfx |= SFX_SMASH;
}

static void hurt_block(Game *g, Block *b, int dmg)
{
    if (b->hp <= 0) return;
    b->hp -= dmg;
    b->flash = 5;
    if (b->hp <= 0)
        shatter(g, b->x, b->y, b->w, b->h);
}

/* ------------------------------------------------------------- platforms */

static void update_world(Game *g)
{
    float t = g->frame * 0.018f;
    int i;
    for (i = 0; i < g->nblocks; i++) {
        Block *b = &g->block[i];
        float nx = b->hx + sinf(t + b->phase) * b->ax;
        float ny = b->hy + sinf(t + b->phase) * b->ay;
        b->dx = nx - b->x; b->dy = ny - b->y;
        b->x = nx; b->y = ny;
    }
    for (i = 0; i < g->nsaws; i++) {
        Saw *s = &g->saw[i];
        s->x = s->hx + sinf(t * 0.8f + s->phase) * s->ax;
        if (g->stage == STAGE_ARENA)    /* rises out of the floor, giving time */
            s->y = s->hy + fmaxf(0, 120.0f - g->round_t) * 1.5f;
    }
}

/* ------------------------------------------------------------------ body */

static void pose_full(const Player *pl, Vec o[NPOINTS])
{
    float x = pl->x, y = pl->y, d = (float)pl->dir;
    float s = sinf(pl->walk), c = cosf(pl->walk);
    float run = clampf(fabsf(pl->vx) / RUN_SPEED, 0, 1);
    float lean = clampf(pl->vx * 1.4f, -12, 12);

    set(&o[P_HIP],   x, y - 46);
    set(&o[P_CHEST], x + lean * 0.6f, y - 80);
    set(&o[P_HEAD],  x + lean, y - 100);

    if (pl->hang) {                                 /* dangling from a ledge */
        float sw = sinf(pl->walk) * 6;
        set(&o[P_HIP],   x - d * 4 + sw * 0.5f, y - 44);
        set(&o[P_CHEST], x, y - 76);
        set(&o[P_HEAD],  x - d * 4, y - 94);
        set(&o[P_ELBOW_L], x + d * 6,  y - 92);
        set(&o[P_HAND_L],  x + d * 18, y - 86);
        set(&o[P_ELBOW_R], x + d * 10, y - 90);
        set(&o[P_HAND_R],  x + d * 20, y - 84);
        set(&o[P_KNEE_L], x - d * 6 + sw, y - 22);
        set(&o[P_FOOT_L], x - d * 12 + sw * 1.6f, y);
        set(&o[P_KNEE_R], x + d * 4 + sw, y - 22);
        set(&o[P_FOOT_R], x + sw * 1.4f, y - 2);
        return;
    }

    if (!pl->grounded) {
        set(&o[P_KNEE_L], x + d * 14, y - 30);
        set(&o[P_FOOT_L], x + d * 2,  y - 10);
        set(&o[P_KNEE_R], x - d * 8,  y - 24);
        set(&o[P_FOOT_R], x - d * 18, y - 4);
        set(&o[P_ELBOW_L], x + d * 20, y - 84);
        set(&o[P_HAND_L],  x + d * 34, y - 98);
        set(&o[P_ELBOW_R], x - d * 20, y - 84);
        set(&o[P_HAND_R],  x - d * 34, y - 98);
    } else {
        set(&o[P_KNEE_L], x + s * 18 * run - 8, y - 23 - fmaxf(c, 0) * 10 * run);
        set(&o[P_FOOT_L], x + s * 30 * run - 12, y - fmaxf(c, 0) * 18 * run);
        set(&o[P_KNEE_R], x - s * 18 * run + 8, y - 23 - fmaxf(-c, 0) * 10 * run);
        set(&o[P_FOOT_R], x - s * 30 * run + 12, y - fmaxf(-c, 0) * 18 * run);
        set(&o[P_ELBOW_L], x - s * 20 * run - 14, y - 62);
        set(&o[P_HAND_L],  x - s * 32 * run - 18, y - 46);
        set(&o[P_ELBOW_R], x + s * 20 * run + 14, y - 62);
        set(&o[P_HAND_R],  x + s * 32 * run + 18, y - 46);
    }

    if (pl->duck && pl->grounded) {                 /* squat under the bullets */
        set(&o[P_HIP],   x - d * 8, y - 22);
        set(&o[P_CHEST], x + d * 4, y - 42);
        set(&o[P_HEAD],  x + d * 14, y - 54);
        set(&o[P_KNEE_L], x + d * 14, y - 24);
        set(&o[P_FOOT_L], x + d * 2,  y);
        set(&o[P_KNEE_R], x - d * 22, y - 14);
        set(&o[P_FOOT_R], x - d * 14, y);
        set(&o[P_ELBOW_L], x + d * 16, y - 38);
        set(&o[P_HAND_L],  x + d * 28, y - 50);
        set(&o[P_ELBOW_R], x - d * 6,  y - 34);
        set(&o[P_HAND_R],  x + d * 12, y - 30);
    } else if (pl->duck) {                          /* knees up over the danger */
        set(&o[P_HIP],   x - d * 4, y - 64);
        set(&o[P_CHEST], x + d * 2, y - 90);
        set(&o[P_HEAD],  x + d * 8, y - 106);
        set(&o[P_KNEE_L], x + d * 24, y - 74);
        set(&o[P_FOOT_L], x + d * 6,  y - 60);
        set(&o[P_KNEE_R], x + d * 18, y - 60);
        set(&o[P_FOOT_R], x - d * 8,  y - 54);
    }

    if (pl->weapon != W_NONE) {
        set(&o[P_ELBOW_R], o[P_CHEST].x + pl->ax * 21, o[P_CHEST].y + pl->ay * 21 + 3);
        set(&o[P_HAND_R],  o[P_CHEST].x + pl->ax * 42, o[P_CHEST].y + pl->ay * 42);
    } else if (pl->punch_t > 0) {
        int t = PUNCH_LEN - pl->punch_t;
        float ext = t < 4 ? t / 4.0f : (PUNCH_LEN - t) / 12.0f;
        int elbow = pl->arm ? P_ELBOW_L : P_ELBOW_R;
        int hand  = pl->arm ? P_HAND_L  : P_HAND_R;
        set(&o[elbow], o[P_CHEST].x + pl->ax * (8 + 24 * ext), o[P_CHEST].y + pl->ay * (8 + 24 * ext) + 4);
        set(&o[hand],  o[P_CHEST].x + pl->ax * (14 + 46 * ext), o[P_CHEST].y + pl->ay * (14 + 46 * ext));
    }
    if (pl->dash_t > 0) {                           /* flying kick */
        set(&o[P_KNEE_R], o[P_HIP].x + pl->ax * 24, o[P_HIP].y + pl->ay * 24);
        set(&o[P_FOOT_R], o[P_HIP].x + pl->ax * 48, o[P_HIP].y + pl->ay * 48);
        set(&o[P_HEAD], o[P_HEAD].x - pl->ax * 12, o[P_HEAD].y + 6);
    }
}

/* Where the muscles try to put the joints. */
void game_pose(const Player *pl, Vec o[NPOINTS])
{
    int i;
    pose_full(pl, o);
    for (i = 0; i < NPOINTS; i++) {
        o[i].x = pl->x + (o[i].x - pl->x) * PS;
        o[i].y = pl->y + (o[i].y - pl->y) * PS;
    }
}

static void keep_bones(Player *pl, float stiffness)
{
    int i;
    for (i = 0; i < NBONES; i++) {
        Vec *a = &pl->p[BONES[i].a], *b = &pl->p[BONES[i].b];
        float dx = b->x - a->x, dy = b->y - a->y;
        float d = sqrtf(dx * dx + dy * dy), k;
        if (d < 0.001f) continue;
        k = (d - BONES[i].len * PS) / d * 0.5f * stiffness;
        a->x += dx * k; a->y += dy * k;
        b->x -= dx * k; b->y -= dy * k;
    }
}

/* Standing bodies are still physical: joints chase the pose and overshoot. */
static void animate_body(Player *pl, float root_dx, float root_dy)
{
    Vec pose[NPOINTS];
    float strength = 1.0f;
    int i;

    game_pose(pl, pose);
    if (pl->getup_t > 0)
        strength = 0.25f + 0.75f * (1.0f - pl->getup_t / 20.0f);

    for (i = 0; i < NPOINTS; i++) {
        float vx, vy, k = MUSCLE[i] * strength;
        int punching = pl->punch_t > 0 &&
            (pl->arm ? (i == P_HAND_L || i == P_ELBOW_L) : (i == P_HAND_R || i == P_ELBOW_R));
        int aiming = pl->weapon != W_NONE && (i == P_HAND_R || i == P_ELBOW_R);
        if (punching || aiming) k = 0.70f;

        /* carry the body with the fighter, but let part of the motion lag */
        pl->p[i].x += root_dx * 0.74f;   pl->p[i].y += root_dy * 0.74f;
        pl->old[i].x += root_dx * 0.74f; pl->old[i].y += root_dy * 0.74f;

        vx = (pl->p[i].x - pl->old[i].x) * 0.84f;
        vy = (pl->p[i].y - pl->old[i].y) * 0.84f;
        pl->old[i] = pl->p[i];
        pl->p[i].x += vx + (pose[i].x - pl->p[i].x) * k;
        pl->p[i].y += vy + (pose[i].y - pl->p[i].y) * k;
    }
    keep_bones(pl, 0.7f);
    keep_bones(pl, 0.7f);
}

/* The weapon flies out of the hand and anyone may grab it. */
static void add_drop(Game *g, int type, int ammo, float x, float y, float vx, float vy)
{
    int i;
    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        if (d->type != W_NONE) continue;
        d->type = type; d->ammo = ammo; d->age = 0; d->hot = 0; d->spin = 0;
        d->x = x; d->y = y; d->vx = vx; d->vy = vy;
        return;
    }
}

static void lose_weapon(Game *g, Player *pl, float vx)
{
    if (pl->weapon != W_NONE && pl->ammo > 0)
        add_drop(g, pl->weapon, pl->ammo, pl->x, pl->y - 80, vx, -9);
    pl->weapon = W_NONE;
    pl->ammo = 0;
}

/* Adds velocity to the whole body; the upper half takes more, so it spins. */
static void shove_body(Player *pl, float ix, float iy)
{
    float mid = pl->p[P_HIP].y;
    int i;
    for (i = 0; i < NPOINTS; i++) {
        float k = pl->p[i].y < mid - 8 ? 1.3f : 0.7f;
        pl->old[i].x -= ix * k;
        pl->old[i].y -= iy * k;
    }
}

static void knock_down(Player *pl, float ix, float iy)
{
    int i;
    for (i = 0; i < NPOINTS; i++) {
        pl->old[i].x = pl->p[i].x - pl->vx;
        pl->old[i].y = pl->p[i].y - pl->vy;
    }
    shove_body(pl, ix, iy);
    pl->ragdoll = 1;
    pl->rag_t = 0;
    pl->punch_t = 0;
    pl->getup_t = 0;
    pl->grounded = 0;
}

/* Returns the top of the first surface under (x,y), or KILL_Y if none. */
float game_floor_below(const Game *g, float x, float y)
{
    float best = KILL_Y;
    int i;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp > 0 && x >= b->x && x <= b->x + b->w && b->y >= y && b->y < best)
            best = b->y;
    }
    return best;
}

static void collide_point(const Game *g, Vec *p, Vec *old)
{
    int i;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        float vy;
        if (b->hp <= 0 ||
            p->x <= b->x || p->x >= b->x + b->w || p->y <= b->y || p->y >= b->y + b->h)
            continue;
        if (old->y <= b->y + 0.5f) {                /* landed on top */
            vy = p->y - old->y;
            p->y = b->y;
            old->y = vy > 5 ? b->y + vy * 0.35f : b->y;     /* a little bounce */
            old->x = p->x - (p->x - old->x) * 0.75f;        /* friction */
        } else if (!b->oneway) {
            if (old->x <= b->x)             p->x = b->x;
            else if (old->x >= b->x + b->w) p->x = b->x + b->w;
            else if (old->y >= b->y + b->h) p->y = b->y + b->h;
            else                            p->y = b->y;
        }
    }
}

static void update_ragdoll(Game *g, Player *pl)
{
    int i, it;
    float speed, under;

    for (i = 0; i < NPOINTS; i++) {
        Vec cur = pl->p[i];
        float vx = (cur.x - pl->old[i].x) * 0.992f;
        float vy = (cur.y - pl->old[i].y) * 0.992f + GRAVITY;
        vx = clampf(vx, -30, 30);
        vy = clampf(vy, -30, MAX_FALL);
        pl->old[i] = cur;
        pl->p[i].x += vx;
        pl->p[i].y += vy;
    }
    for (it = 0; it < 5; it++) {
        keep_bones(pl, 1.0f);
        for (i = 0; i < NPOINTS; i++)
            collide_point(g, &pl->p[i], &pl->old[i]);
    }
    pl->rag_t++;
    pl->x = pl->p[P_HIP].x;
    pl->y = pl->p[P_HIP].y;
    speed = fabsf(pl->p[P_HIP].x - pl->old[P_HIP].x) +
            fabsf(pl->p[P_HIP].y - pl->old[P_HIP].y);

    if (pl->dead)
        return;
    under = game_floor_below(g, pl->x, pl->y - 2);
    if (pl->rag_t > AIR_RECOVER && under - pl->y > 70) {
        /* still in the air: take control back and keep the momentum */
        pl->y += 46 * PS;
        pl->grounded = 0;
        pl->air_punched = 0;
        pl->ragdoll = 0;
        pl->vx = clampf(pl->p[P_HIP].x - pl->old[P_HIP].x, -12, 12);
        pl->vy = clampf(pl->p[P_HIP].y - pl->old[P_HIP].y, -12, 12);
        pl->getup_t = 12;
        return;
    }
    if (pl->rag_t > 34 && under - pl->y < 30 && (speed < 2.5f || pl->rag_t > 100)) {
        pl->y = under;
        pl->grounded = 1;
    } else if (pl->rag_t > 120) {
        /* snagged or still flying: recover and let normal physics take over */
        float feet = pl->y + 46 * PS, top = game_floor_below(g, pl->x, pl->y - 30);
        pl->y = top < feet ? top : feet;
        pl->grounded = 0;
    } else {
        return;
    }
    pl->ragdoll = 0;
    pl->vx = clampf(pl->p[P_HIP].x - pl->old[P_HIP].x, -6, 6);
    pl->vy = 0;
    pl->getup_t = 20;                       /* muscles come back gradually */
}

/* ----------------------------------------------------------------- ledges */

/* Falling past an edge: catch it with both hands. */
static void try_grab(Game *g, Player *pl)
{
    int i, side;
    if (pl->grounded || pl->vy <= 0 || pl->hang_cd > 0 || pl->dash_t > 0)
        return;
    if (game_floor_below(g, pl->x, pl->y) - pl->y < 50)
        return;                                 /* about to land anyway */
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp <= 0 || pl->y < b->y + 26 || pl->y > b->y + 150)
            continue;
        if (b->crate || (b->y < 250 && g->stage != STAGE_PIT && g->stage != STAGE_SPIKES))
            continue;                           /* upper ledges never catch you */
        for (side = -1; side <= 1; side += 2) {     /* -1: its left edge */
            float ex = side < 0 ? b->x : b->x + b->w;
            float out = (pl->x - ex) * side;        /* how far off the edge */
            if (out < -6 || out > 40 ||
                game_floor_below(g, ex + side * 8.0f, b->y - 3) < b->y + 3)
                continue;                           /* not a real edge */
            pl->hang = 1;
            pl->hang_t = 180;
            pl->hang_block = i;
            pl->hang_x = ex;
            pl->dir = -side;
            pl->x = ex + side * HALF_W;
            pl->y = b->y + 84 * PS;
            pl->vx = pl->vy = 0;
            pl->air_punched = 0;
            g->sfx |= SFX_PICKUP;
            return;
        }
    }
}

static void update_hang(Game *g, Player *pl, const Input *in)
{
    const Block *b = &g->block[pl->hang_block];
    float ox = pl->x, oy = pl->y;

    pl->walk += 0.08f;
    pl->hang_x += b->dx;
    pl->x += b->dx;
    pl->y = b->y + 84 * PS;
    if ((in->jump && (!pl->prev_jump || pl->hang_t < 172)) ||
        pl->hang_t < 160) {                         /* haul up and hop */
        pl->hang = 0;
        pl->x = pl->hang_x + pl->dir * (HALF_W + 6);
        pl->y = b->y;
        pl->vx = pl->dir * 3.0f;
        pl->vy = -11.0f;
        pl->hang_cd = 12;
        g->sfx |= SFX_JUMP;
    } else if (b->hp <= 0 || --pl->hang_t <= 0 || in->ay > 0.6f) {
        pl->hang = 0;                               /* let go */
        pl->hang_cd = 30;
    }
    animate_body(pl, pl->x - ox, pl->y - oy);
}

/* --------------------------------------------------------------- control */

static void update_walking(Game *g, Player *pl, const Input *in)
{
    float prev_y, fall, ox = pl->x, oy = pl->y;
    float len = sqrtf(in->ax * in->ax + in->ay * in->ay);
    int i;

    pl->duck = in->down;
    if (pl->getup_t > 0) pl->getup_t--;
    if (pl->dash_cd > 0) pl->dash_cd--;
    if (pl->hang_cd > 0) pl->hang_cd--;
    if (pl->hang) { update_hang(g, pl, in); return; }

    /* ride whatever we are standing on */
    if (pl->grounded && pl->on_block >= 0) {
        const Block *b = &g->block[pl->on_block];
        if (b->hp > 0) { pl->x += b->dx + b->belt; pl->y += b->dy; }
    }

    /* momentum: quick on the ground, floaty in the air */
    if (pl->grounded)
        pl->vx += (in->move * (pl->duck ? RUN_SPEED * 0.3f : RUN_SPEED) - pl->vx) *
                  (pl->duck && fabsf(pl->vx) > 4 ? 0.04f : 0.25f);    /* slide */
    else if (in->move != 0 && in->move * pl->vx < RUN_SPEED)
        pl->vx += in->move * 0.8f;
    else
        pl->vx *= 0.99f;
    if (in->move > 0.2f)  pl->dir = 1;
    if (in->move < -0.2f) pl->dir = -1;

    if (len > 0.3f) {
        pl->ax = in->ax / len;
        pl->ay = in->ay / len;
        if (pl->ax > 0.25f)  pl->dir = 1;
        if (pl->ax < -0.25f) pl->dir = -1;
    } else {
        pl->ax = (float)pl->dir;
        pl->ay = 0;
    }

    if (pl->duck && pl->grounded && pl->ay > 0.3f) {   /* crouch fire goes forward */
        pl->ax = (float)pl->dir;
        pl->ay = 0;
    }

    if (pl->grounded) { pl->coyote = 6; pl->air_punched = 0; }
    else if (pl->coyote > 0) pl->coyote--;

    if (in->jump && !pl->prev_jump && pl->coyote > 0) {
        pl->vy = -JUMP_SPEED;
        pl->coyote = 0;
        pl->grounded = 0;
        emit(g, FX_SMOKE, pl->x, pl->y, 0x00B8C4DCu, 4, 2.0f, 9.0f, 20);
        g->sfx |= SFX_JUMP;
    }
    if (!in->jump && pl->prev_jump && pl->vy < -6)
        pl->vy *= 0.6f;                     /* short tap, short hop */

    if (in->attack && !pl->prev_attack && pl->punch_t <= 4 && pl->weapon == W_NONE) {
        pl->punch_t = PUNCH_LEN;
        pl->arm ^= 1;
        pl->has_hit = 0;
        g->sfx |= SFX_JUMP;
        /* throwing a punch throws you too */
        pl->vx += pl->ax * 5.0f;
        if (!pl->grounded && !pl->air_punched) {
            pl->vy += pl->ay * 7.0f - 2.0f;
            pl->air_punched = 1;
        }
    } else if (pl->punch_t > 0) {
        pl->punch_t--;
    }

    if (in->dash && !pl->prev_dash && pl->dash_cd == 0) {
        pl->dash_t = 12;
        pl->dash_cd = 50;
        pl->has_hit = 0;
        pl->vx = pl->ax * 17.0f;
        pl->vy = pl->ay * 13.0f - 3.0f;
        g->sfx |= SFX_JUMP;
        emit(g, FX_SMOKE, pl->x, pl->y - 40, pl->color, 8, 3.0f, 10.0f, 22);
    }
    if (pl->dash_t > 0) {
        pl->dash_t--;
        emit(g, FX_DOT, pl->p[P_HIP].x, pl->p[P_HIP].y, pl->color, 1, 0.5f, 7.0f, 14);
    }

    pl->vy += GRAVITY;
    pl->vy = clampf(pl->vy, -26, MAX_FALL);

    /* horizontal, then vertical */
    pl->x += pl->vx;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp <= 0 || b->oneway) continue;
        if (pl->x + HALF_W > b->x && pl->x - HALF_W < b->x + b->w &&
            pl->y > b->y && pl->y - BODY_H < b->y + b->h) {
            pl->x = pl->x < b->x + b->w * 0.5f ? b->x - HALF_W : b->x + b->w + HALF_W;
            pl->vx = 0;
        }
    }

    prev_y = pl->y;
    fall = pl->vy;
    {
        int ob = -1;
        pl->y += pl->vy;
        pl->grounded = 0;
        for (i = 0; i < g->nblocks; i++) {
            const Block *b = &g->block[i];
            if (b->hp <= 0 || pl->x + HALF_W <= b->x || pl->x - HALF_W >= b->x + b->w)
                continue;
            if (pl->vy >= 0 && prev_y <= b->y + fabsf(b->dy) + 0.5f && pl->y >= b->y) {
                pl->y = b->y;
                pl->vy = 0;
                pl->grounded = 1;
                ob = i;
            } else if (!b->oneway && pl->vy < 0 &&
                       prev_y - BODY_H >= b->y + b->h && pl->y - BODY_H < b->y + b->h) {
                pl->y = b->y + b->h + BODY_H;
                if (pl->vy < -6) {                  /* bonk! */
                    emit(g, FX_SPARK, pl->x, b->y + b->h, 0x00FFE9A8u, 8, 7.0f, 2.5f, 14);
                    pl->old[P_HEAD].y += pl->vy;
                    g->sfx |= SFX_PUNCH;
                }
                pl->vy = 0;
            }
        }
        pl->on_block = ob;
        pl->on_crate = -1;
    }

    try_grab(g, pl);

    if (pl->grounded && fabsf(pl->vx) > 5.0f && g->frame % 9 == 0)
        emit(g, FX_SMOKE, pl->x - pl->dir * 10, pl->y - 3, 0x008E9AB4u, 1, 1.0f, 7.0f, 20);
    if (pl->grounded && fabsf(pl->vx) > 0.5f) pl->walk += fabsf(pl->vx) * 0.05f;
    else if (pl->grounded) pl->walk = 0;

    animate_body(pl, pl->x - ox, pl->y - oy);

    if (pl->grounded && fall > 6) {
        burst(g, pl->x, pl->y, 0x00C9D6E8u, 6, 2.5f);
        for (i = P_HEAD; i <= P_HAND_R; i++)
            pl->old[i].y -= fall * 0.3f;    /* the upper body squashes down */
    }
    if (pl->grounded && fall > HARD_FALL)
        knock_down(pl, 0, -3);
}

/* ---------------------------------------------------------------- combat */

static void splat(Game *g, int who, float x, float y, float dx, float dy, int fell)
{
    float len = sqrtf(dx * dx + dy * dy) + 0.01f;
    g->splat[who].x = x; g->splat[who].y = y;
    g->splat[who].dx = dx / len; g->splat[who].dy = dy / len;
    g->splat[who].color = g->pl[who].color;
    g->splat[who].fell = fell;
    g->splat[who].t = 1;
}

static void damage(Game *g, int victim, int dmg, float ix, float iy)
{
    Player *b = &g->pl[victim];
    if (b->dead) {                      /* bodies still get thrown around */
        shove_body(b, ix * 0.5f, iy * 0.5f);
        return;
    }
    b->hp -= dmg;
    b->hurt_t = 7;
    b->dash_t = 0;
    b->hang = 0;
    b->hang_cd = 20;
    g->sfx |= SFX_PUNCH;
    lose_weapon(g, b, ix * 0.4f);
    if (!b->ragdoll)
        knock_down(b, ix, iy);
    else
        shove_body(b, ix * 0.7f, iy * 0.7f);
    if (b->hp <= 0) {
        b->hp = 0;
        b->dead = 1;
        splat(g, victim, b->p[P_CHEST].x, b->p[P_CHEST].y, ix, iy - 6, 0);
        shove_body(b, ix * 0.6f, iy * 0.6f - 3);
        burst(g, b->x, b->y - 60, b->color, 46, 11.0f);
        emit(g, FX_SPARK, b->x, b->y - 60, b->color, 18, 16.0f, 3.5f, 18);
        ring(g, b->x, b->y - 60, 110, b->color);
        g->shake = 18;
        g->freeze = 7;
    }
}

static void explode(Game *g, float x, float y, int owner);
static void knock_crate(Game *g, int i, float vx, float vy, int dmg);
static void melee(Game *g, int who);
static void hurt_snake(Game *g, Snake *s, int dmg);
static void damage(Game *g, int victim, int dmg, float ix, float iy);

static int body_hit(const Player *pl, float x, float y, float r)
{
    static const int pts[] = { P_HEAD, P_CHEST, P_HIP, P_KNEE_L, P_KNEE_R };
    int i;
    for (i = 0; i < 5; i++) {
        float dx = x - pl->p[pts[i]].x, dy = y - pl->p[pts[i]].y;
        float rr = r + (i == 0 ? 14 : i < 3 ? 17 : 9) * PS;
        if (dx * dx + dy * dy < rr * rr) return 1;
    }
    return 0;
}

static void check_punches(Game *g)
{
    int i, j, k;
    for (i = 0; i < NPLAYERS; i++) {
        Player *a = &g->pl[i];
        int t = PUNCH_LEN - a->punch_t;
        int punching = a->punch_t > 0 && t >= 2 && t <= 9;
        float fx, fy;
        if (a->ragdoll || a->dead || a->has_hit || (!punching && a->dash_t == 0))
            continue;
        if (a->dash_t > 0) { fx = a->x + a->ax * 50 * PS; fy = a->y - (46 - a->ay * 50) * PS; }
        else               { fx = a->x + a->ax * 58 * PS; fy = a->y - (80 - a->ay * 58) * PS; }
        for (j = 0; j < NPLAYERS && !a->has_hit; j++) {
            Player *b = &g->pl[j];
            if (i == j) continue;
            if (!body_hit(b, fx, fy, 22) && !body_hit(b, (fx + a->x) / 2, (fy + a->y - 70 * PS) / 2, 16))
                continue;
            a->has_hit = 1;
            impact(g, fx, fy, b->color);
            if (!b->dead) {
                g->freeze = 5;
                if (g->shake < 9) g->shake = 9;
            }
            damage(g, j, a->dash_t ? 19 : 13, a->ax * 16.0f + a->vx * 0.5f, a->ay * 14.0f - 6.0f);
        }
        for (k = 0; k < g->nsnakes && !a->has_hit; k++) {   /* stomp snakes */
            Snake *sn = &g->snake[k];
            if (sn->hp > 0 && fabsf(a->x + a->ax * 30 - sn->x) < 40 &&
                fabsf(a->y - sn->y) < 40) {
                a->has_hit = 1;
                hurt_snake(g, sn, 34);
                g->sfx |= SFX_PUNCH;
            }
        }
        for (k = 0; k < g->nblocks && !a->has_hit; k++) {   /* smash the floor */
            Block *b = &g->block[k];
            if (b->hp > 0 && fx > b->x && fx < b->x + b->w && fy > b->y - 6 && fy < b->y + b->h) {
                a->has_hit = 1;
                hurt_block(g, b, 25);
                impact(g, fx, fy, 0x00A8E6D9u);
                g->sfx |= SFX_PUNCH;
            }
        }
        for (k = 0; k < g->nblocks && !a->has_hit; k++) {   /* punt crates */
            const Block *bl = &g->block[k];
            if (bl->crate && bl->hp > 0 && fx > bl->x - 10 && fx < bl->x + bl->w + 10 &&
                fy > bl->y - 10 && fy < bl->y + bl->h + 10) {
                a->has_hit = 1;
                g->sfx |= SFX_PUNCH;
                emit(g, FX_SPARK, fx, fy, 0x00FFE9A8u, 6, 7.0f, 2.0f, 12);
                knock_crate(g, k, a->ax * 11.0f, a->ay * 11.0f - 5.0f, 24);
            }
        }
    }
}

static void explode(Game *g, float x, float y, int owner)
{
    int i, k;
    g->sfx |= SFX_BOOM;
    g->shake = 22;
    g->freeze = 4;
    ring(g, x, y, 190, 0x00FFD98Au);
    ring(g, x, y, 110, 0x00FFFFFFu);
    emit(g, FX_SPARK, x, y, 0x00FFC24Au, 36, 20.0f, 4.0f, 22);
    emit(g, FX_DOT, x, y, 0x00FF7A2Eu, 34, 9.0f, 12.0f, 26);
    emit(g, FX_SMOKE, x, y, 0x005A5666u, 22, 4.0f, 30.0f, 60);
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        float dx = p->p[P_CHEST].x - x, dy = p->p[P_CHEST].y - y;
        float d = sqrtf(dx * dx + dy * dy) + 0.01f, f = 1.0f - d / 170.0f;
        if (f <= 0) continue;
        damage(g, i, (int)(f * (i == owner ? 40 : 90)) + 5,
               dx / d * 26 * f, dy / d * 22 * f - 8);
    }
    for (k = 0; k < g->nsnakes; k++)
        if (fabsf(g->snake[k].x - x) < 120 && fabsf(g->snake[k].y - y) < 120)
            hurt_snake(g, &g->snake[k], 100);
    for (k = 0; k < g->nblocks; k++) {
        Block *b = &g->block[k];
        float dx = x - clampf(x, b->x, b->x + b->w), dy = y - clampf(y, b->y, b->y + b->h);
        if (!b->crate && dx * dx + dy * dy < 80 * 80) hurt_block(g, b, 80);
        if (b->crate && b->hp > 0) {                /* crates go flying */
            float cx = b->x + b->w / 2 - x, cy = b->y + b->h / 2 - y;
            float d = sqrtf(cx * cx + cy * cy) + 0.01f;
            if (d < 190)
                knock_crate(g, k, cx / d * 16 * (1.3f - d / 190),
                            cy / d * 16 * (1.3f - d / 190) - 7, d < 90 ? 80 : 30);
        }
    }
}

static float kick_shake(int weapon)
{
    return weapon == W_SHOTGUN ? 11.0f : weapon == W_ROCKET ? 9.0f :
           weapon == W_SMG ? 3.0f : 4.0f;
}

static void fire(Game *g, int who)
{
    Player *pl = &g->pl[who];
    int w = pl->weapon;
    int rocket = w == W_ROCKET;
    int shots = w == W_SHOTGUN ? 6 : 1, i, k;
    float h = (pl->duck && pl->grounded ? 42.0f : 80.0f) * PS;
    float sx = pl->x + pl->ax * 30 * PS, sy = pl->y - h + pl->ay * 30 * PS;
    float mx = pl->x + pl->ax * 62 * PS, my = pl->y - h - 2 + pl->ay * 62 * PS;
    float speed = rocket ? 13.0f : w == W_GRENADE || w == W_HOLE ? 14.0f : w == W_SNAKE ? 12.0f : 26.0f;

    if (w == W_SWORD || w == W_SPEAR) { melee(g, who); return; }

    for (k = 0; k < shots; k++) {
        float spread = shots > 1 ? (k - 2.5f) * 1.7f :
                       (game_rand(g, 11) - 5) * (w == W_SMG ? 0.3f : 0.12f);
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0) continue;
            b->x = sx; b->y = sy;
            b->vx = pl->ax * speed - pl->ay * spread;
            b->vy = pl->ay * speed + pl->ax * spread;
            b->life = shots > 1 ? 16 : 70;
            b->dmg = shots > 1 ? 13 : w == W_SMG ? 9 : w == W_PISTOL ? 27 : 0;
            b->kind = rocket ? B_ROCKET : w == W_GRENADE ? B_GRENADE :
                      w == W_SNAKE ? B_SNAKE : w == W_HOLE ? B_HOLE : B_LEAD;
            if (b->kind >= B_GRENADE) b->vy -= 4.0f;  /* lob */
            b->owner = who;
            break;
        }
    }
    emit(g, FX_SPARK, mx, my, 0x00FFD45Au, 10, 10.0f, 2.5f, 10);
    emit(g, FX_SMOKE, mx, my, 0x008890A8u, rocket ? 8 : 3, 2.0f, 11.0f, 30);
    emit(g, FX_SQUARE, pl->x, pl->y - 80, 0x00D9A441u, 1, 5.0f, 3.0f, 40);  /* casing */
    g->sfx |= shots > 1 || rocket ? SFX_SHOTGUN : SFX_SHOT;
    {   /* recoil you can ride: shoot downward to fly */
        float kick = w == W_SHOTGUN ? 13.0f : rocket ? 9.0f : w == W_SMG ? 1.8f :
                     w == W_PISTOL ? 4.0f : 1.0f;
        pl->vx -= pl->ax * kick;
        pl->vy -= pl->ay * kick + (kick > 5 ? 2.0f : 0.0f);
        pl->old[P_HAND_R].x += pl->ax * kick;
        pl->old[P_HAND_R].y += pl->ay * kick + 6;
        pl->old[P_CHEST].x += pl->ax * kick * 0.7f;
        pl->old[P_HEAD].x += pl->ax * kick * 0.7f;
    }
    pl->cooldown = w == W_SHOTGUN ? 38 : rocket ? 55 : w == W_SMG ? 5 :
                   w == W_PISTOL ? 14 : 34;
    if (g->shake < (kick_shake(pl->weapon))) g->shake = kick_shake(pl->weapon);
    if (--pl->ammo <= 0) {
        pl->weapon = W_NONE;
        emit(g, FX_SQUARE, mx, my, 0x00808A9Au, 6, 4.0f, 4.0f, 40);
    }
}

static int solid_at(const Game *g, float x, float y)
{
    int i;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp > 0 && x > b->x && x < b->x + b->w && y > b->y && y < b->y + b->h)
            return 1;
    }
    return 0;
}

static void knock_crate(Game *g, int i, float vx, float vy, int dmg)
{
    Block *b = &g->block[i];
    int k;
    if (!b->crate || b->hp <= 0) return;
    if (b->hp <= dmg) { hurt_block(g, b, dmg); return; }
    for (k = 0; k < MAX_LOOSE; k++) {
        Loose *c = &g->loose[k];
        if (c->live) continue;
        c->live = 1;
        c->hp = b->hp - dmg;
        c->x = b->x + b->w / 2; c->y = b->y + b->h / 2;
        c->vx = vx; c->vy = vy; c->ang = 0;
        c->av = vx * 0.012f + (game_rand(g, 11) - 5) * 0.008f;
        b->hp = 0;
        return;
    }
    hurt_block(g, b, dmg);
}

/* Something underneath, or a neighbour on both sides holding it up. */
static int crate_held(const Game *g, const Block *b)
{
    int i, left = 0, right = 0;
    for (i = 0; i < g->nblocks; i++) {
        const Block *o = &g->block[i];
        if (o == b || o->hp <= 0) continue;
        if (fabsf(o->y - (b->y + b->h)) < 6 &&
            fminf(o->x + o->w, b->x + b->w) - fmaxf(o->x, b->x) > 10)
            return 1;
        if (fabsf(o->y - b->y) < 6) {
            left |= fabsf(o->x + o->w - b->x) < 6;
            right |= fabsf(o->x - (b->x + b->w)) < 6;
        }
    }
    return left && right;
}

static void update_crates(Game *g)
{
    const float r = CRATE / 2;
    int i, j;

    for (i = 0; i < g->nblocks; i++) {      /* a few each frame is plenty */
        Block *b = &g->block[i];
        if (b->crate && b->hp > 0 && (i + g->frame) % 6 == 0 && !crate_held(g, b))
            knock_crate(g, i, 0, 0.5f, 0);
    }
    for (i = 0; i < MAX_LOOSE; i++) {
        Loose *c = &g->loose[i];
        float prev, floor;
        if (!c->live) continue;
        c->vy = fminf(c->vy + 0.6f, 20.0f);
        if (solid_at(g, c->x + c->vx + (c->vx > 0 ? r : -r), c->y)) c->vx *= -0.4f;
        else c->x += c->vx;
        prev = c->y;
        c->y += c->vy;
        c->ang += c->av;
        if (c->y > KILL_Y) { c->live = 0; continue; }
        if (fabsf(c->vx) + fabsf(c->vy) > 10)       /* a flying crate hurts */
            for (j = 0; j < NPLAYERS; j++)
                if (!g->pl[j].dead && !g->pl[j].ragdoll && body_hit(&g->pl[j], c->x, c->y, r - 8)) {
                    damage(g, j, 12, c->vx, c->vy * 0.4f - 4);
                    c->vx *= -0.3f;
                    c->vy *= 0.5f;
                }
        floor = game_floor_below(g, c->x, prev);
        if (c->vy <= 0 || floor >= KILL_Y || c->y + r < floor) continue;
        c->y = floor - r;
        if (c->vy > 15 && game_rand(g, 3) == 0) {   /* smashed to bits */
            c->live = 0;
            shatter(g, c->x - r, c->y - r, CRATE, CRATE);
        } else if (c->vy > 6) {
            c->vy *= -0.3f;
            c->vx *= 0.6f;
            c->av *= 0.6f;
        } else {                                    /* at rest: solid again */
            c->live = 0;
            put_crate(g, c->x - r, floor - CRATE, c->hp);
        }
    }
}

/* Sword and spear: hits everything along the blade and knocks bullets down. */
static void melee(Game *g, int who)
{
    Player *a = &g->pl[who];
    int spear = a->weapon == W_SPEAR, i, j, k;
    float reach = spear ? 108.0f : 80.0f, y0 = a->y - 80 * PS;
    int hit[NPLAYERS] = { 0 };

    a->punch_t = PUNCH_LEN;
    a->cooldown = spear ? 30 : 22;
    g->sfx |= SFX_JUMP;
    if (spear) a->vx += a->ax * 7.0f;
    for (k = 1; k <= 5; k++) {
        float x = a->x + a->ax * reach * k / 5, y = y0 + a->ay * reach * k / 5;
        for (j = 0; j < NPLAYERS; j++)
            if (j != who && !hit[j] && !g->pl[j].dead && body_hit(&g->pl[j], x, y, 10)) {
                hit[j] = 1;
                impact(g, x, y, g->pl[j].color);
                g->freeze = 4;
                damage(g, j, spear ? 42 : 34, a->ax * 17.0f, a->ay * 14.0f - 7.0f);
            }
        for (i = 0; i < g->nblocks; i++) {
            const Block *b = &g->block[i];
            if (b->hp > 0 && x > b->x && x < b->x + b->w && y > b->y && y < b->y + b->h) {
                if (b->crate) knock_crate(g, i, a->ax * 13.0f, a->ay * 13.0f - 5.0f, 30);
            }
        }
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0 && b->kind == B_LEAD && b->owner != who &&
                fabsf(b->x - x) < 26 && fabsf(b->y - y) < 30) {
                b->life = 0;
                emit(g, FX_SPARK, b->x, b->y, 0x00FFF3A8u, 8, 9.0f, 2.0f, 12);
            }
        }
    }
    if (--a->ammo <= 0) {
        a->weapon = W_NONE;
        emit(g, FX_SQUARE, a->x + a->ax * 40, y0, 0x00303440u, 8, 5.0f, 5.0f, 40);
    }
}

/* Everything nearby spirals in; the middle chews; then it spits them out. */
static void update_hole(Game *g)
{
    float x = g->hole.x, y = g->hole.y;
    int i, last;

    if (g->hole.t <= 0) return;
    last = --g->hole.t == 0;
    if (g->shake < 4) g->shake = 4;
    emit(g, FX_DOT, x + game_rand(g, 300) - 150, y + game_rand(g, 300) - 150,
         0x00B070FFu, 1, 1.0f, 5.0f, 16);
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        float dx = x - p->p[P_HIP].x, dy = y - p->p[P_HIP].y;
        float d = sqrtf(dx * dx + dy * dy) + 1.0f;
        if (p->out || d > 380) continue;
        if (!p->ragdoll) { p->hang = 0; knock_down(p, 0, -5); }
        p->rag_t = 0;
        if (last)
            shove_body(p, -dx / d * 20, -dy / d * 16 - 8);
        else
            shove_body(p, dx / d * 1.5f - dy / d * 0.5f, dy / d * 1.5f + dx / d * 0.5f - 0.5f);
        if (!p->dead && d < 55 && g->hole.t % 8 == 0) {
            p->hp -= 7;
            p->hurt_t = 7;
            if (p->hp <= 0) damage(g, i, 1, 0, -8);
        }
    }
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        float dx = x - b->x - b->w / 2, dy = y - b->y - b->h / 2;
        if (b->crate && b->hp > 0 && dx * dx + dy * dy < 220.0f * 220 && (i + g->frame) % 5 == 0)
            knock_crate(g, i, dx * 0.03f, dy * 0.03f - 3, 0);
    }
    for (i = 0; i < MAX_LOOSE; i++) {
        Loose *c = &g->loose[i];
        float dx = x - c->x, dy = y - c->y, d = sqrtf(dx * dx + dy * dy) + 1.0f;
        if (c->live && d < 380) {
            c->vx += dx / d * 1.3f; c->vy += dy / d * 1.3f - 0.4f;
            c->vx *= 0.96f;
        }
    }
    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        if (d->type != W_NONE && fabsf(d->x - x) < 300 && fabsf(d->y - y) < 300) {
            d->x += (x - d->x) * 0.05f;
            d->y += (y - d->y) * 0.05f;
        }
    }
}

/* Spikes, pistons and the boulder. */
static void update_hazards(Game *g)
{
    int i, j, k;

    for (i = 0; i < g->nspikes; i++) {
        Spike *s = &g->spike[i];
        int deadly = 1;
        if (s->crush) {     /* rattle, slam, rest, haul back up */
            int t = (g->round_t + 340 - s->phase) % 320;
            float low = t < 50 ? 0 : t < 62 ? (t - 50) / 12.0f : t < 120 ? 1 :
                        t < 170 ? 1 - (t - 120) / 50.0f : 0;
            if (g->round_t < 150) low = 0;
            s->h = 640 + low * 360 + (t > 20 && t < 50 ? (t & 2) * 4 : 0);
            deadly = t >= 52 && t < 110;
            if (g->round_t > 150 && t == 61) { g->shake = 12; g->sfx |= SFX_SMASH; }
        }
        for (j = 0; j < NPLAYERS && deadly; j++) {
            Player *p = &g->pl[j];
            if (p->dead) continue;
            for (k = 0; k < NPOINTS; k++) {
                float x = p->p[k].x, y = p->p[k].y;
                if (x > s->x && x < s->x + s->w && y > s->y && y < s->y + s->h) {
                    impact(g, x, y, p->color);
                    damage(g, j, 999, 0, s->dir == 0 ? -12.0f : 4.0f);
                    break;
                }
            }
        }
    }

    if (g->stage != STAGE_BOULDER || g->over_t > 0) return;
    if (g->round_t >= BALL_FIRST && (g->round_t - BALL_FIRST) % 660 == 0) {
        g->ball.warn = 100;                         /* the ground starts to shake */
        g->ball.count++;
        g->sfx |= SFX_RUMBLE;
    }
    if (g->ball.warn > 0) {
        if (g->shake < 5) g->shake = 5;
        if (g->ball.warn == 50) g->sfx |= SFX_RUMBLE;
        if (g->frame % 4 == 0)
            emit(g, FX_SMOKE, (float)(game_rand(g, 1500) - 750), GROUND_Y, 0x00807468u, 1, 1.5f, 10.0f, 24);
        if (--g->ball.warn == 0) {
            float dir = g->ball.count & 1 ? 1.0f : -1.0f;
            g->ball.on = 1;
            g->ball.x = -dir * 1050;
            g->ball.vx = dir * 8.0f;
        }
    }
    if (!g->ball.on) return;
    g->ball.x += g->ball.vx;
    if (g->shake < 8) g->shake = 8;
    if (g->frame % 40 == 0) g->sfx |= SFX_RUMBLE;
    for (j = 0; j < NPLAYERS; j++) {
        Player *p = &g->pl[j];
        if (p->out) continue;
        for (k = 0; k < NPOINTS; k++) {
            float dx = p->p[k].x - g->ball.x, dy = p->p[k].y - (GROUND_Y - BALL_R);
            if (dx * dx + dy * dy < (BALL_R + 4) * (BALL_R + 4)) {
                if (!p->dead) damage(g, j, 999, g->ball.vx * 2, -10);
                break;
            }
        }
    }
    if (fabsf(g->ball.x) > 1060) g->ball.on = 0;
}

/* Grenades bounce until the fuse runs out; snake eggs hatch where they land. */
static void update_lob(Game *g, Bullet *b)
{
    int j;
    b->vy += 0.55f;
    if (solid_at(g, b->x + b->vx, b->y)) b->vx *= -0.6f;
    else b->x += b->vx;
    if (solid_at(g, b->x, b->y + b->vy)) {
        if (b->kind == B_SNAKE && b->vy > 0) {
            add_snake(g, b->x, game_floor_below(g, b->x, b->y - 2), b->owner, 420);
            emit(g, FX_SMOKE, b->x, b->y, 0x009BD24Au, 8, 2.0f, 12.0f, 26);
            b->life = 0;
            return;
        }
        b->vy *= -0.5f;
        b->vx *= 0.8f;
    } else {
        b->y += b->vy;
    }
    if (b->kind == B_HOLE) {                        /* opens where it stops */
        if (b->life < 40 || solid_at(g, b->x, b->y + 6)) {
            g->hole.x = b->x; g->hole.y = b->y - 40;
            g->hole.t = 170; g->hole.owner = b->owner;
            g->sfx |= SFX_RUMBLE;
            b->life = 0;
        }
    }
    if (b->kind == B_GRENADE) {
        int touch = 0;
        for (j = 0; j < NPLAYERS; j++)
            if (j != b->owner && !g->pl[j].dead && body_hit(&g->pl[j], b->x, b->y, 4))
                touch = 1;
        if (touch || b->life == 0) {
            b->life = 0;
            explode(g, b->x, b->y, b->owner);
        }
    }
    if (b->y > KILL_Y) b->life = 0;
}

static void update_bullets(Game *g)
{
    int i, j, s, k;
    for (i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullet[i];
        if (b->life <= 0) continue;
        b->life--;
        if (b->kind >= B_GRENADE) {
            update_lob(g, b);
            continue;
        }
        if (b->kind == B_ROCKET) {
            b->vx *= 1.015f; b->vy *= 1.015f;
            emit(g, FX_SMOKE, b->x, b->y, 0x00908A98u, 1, 0.8f, 9.0f, 24);
            emit(g, FX_DOT, b->x, b->y, 0x00FF9A2Eu, 1, 1.5f, 5.0f, 10);
        }
        for (s = 0; s < 4 && b->life > 0; s++) {      /* no tunnelling */
            int hit = 0;
            b->x += b->vx * 0.25f;
            b->y += b->vy * 0.25f;
            for (j = 0; j < NPLAYERS && !hit; j++) {
                if (j == b->owner || !body_hit(&g->pl[j], b->x, b->y, 0)) continue;
                hit = 1;
                if (b->kind != B_ROCKET) {
                    impact(g, b->x, b->y, g->pl[j].color);
                    if (!g->pl[j].dead) g->freeze = 3;
                    damage(g, j, b->dmg, b->vx * 0.45f, b->vy * 0.3f - 5.0f);
                }
            }
            for (k = 0; k < g->nsnakes && !hit; k++) {
                Snake *sn = &g->snake[k];
                if (sn->hp > 0 && fabsf(b->x - sn->x) < 24 &&
                    b->y > sn->y - 24 && b->y < sn->y + 4) {
                    hit = 1;
                    hurt_snake(g, sn, b->dmg);
                }
            }
            for (k = 0; k < g->nblocks && !hit; k++) {
                Block *bl = &g->block[k];
                if (bl->hp > 0 && b->x > bl->x && b->x < bl->x + bl->w &&
                    b->y > bl->y && b->y < bl->y + bl->h) {
                    hit = 1;
                    if (b->kind != B_ROCKET) hurt_block(g, bl, b->dmg);
                }
            }
            if (hit) {
                if (b->kind == B_ROCKET) explode(g, b->x, b->y, b->owner);
                else emit(g, FX_SPARK, b->x, b->y, 0x00FFF3A8u, 6, 8.0f, 2.0f, 10);
                b->life = 0;
            }
        }
    }
}

static void update_drops(Game *g)
{
    int i, j, k;

    if (--g->drop_timer <= 0) {
        /* any weapon with any other: strong and weak land together */
        int n = 1 + (game_rand(g, 3) == 0) + (game_rand(g, 10) == 0);
        for (i = 0; i < n; i++) {
            int type = W_PISTOL + game_rand(g, NWEAPONS - 1);
            if (type == W_HOLE && game_rand(g, 2)) type = W_SWORD;
            add_drop(g, type, AMMO[type],
                     (float)(game_rand(g, g->stage == STAGE_PIT ? 700 : 1200) -
                             (g->stage == STAGE_PIT ? 350 : 600)), -560.0f - game_rand(g, 220), 0, 3);
        }
        g->drop_timer = 110 + game_rand(g, 240);
    }

    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        float prev;
        if (d->type == W_NONE) continue;
        d->age++;
        d->vy += 0.35f;
        if (d->vy > 7 && !d->hot) d->vy = 7;
        prev = d->y;
        d->x += d->vx;
        d->y += d->vy;
        for (k = 0; k < g->nblocks; k++) {
            const Block *b = &g->block[k];
            if (b->hp > 0 && d->x > b->x && d->x < b->x + b->w && d->vy >= 0 &&
                prev <= b->y && d->y >= b->y) {
                d->y = b->y;
                d->vy = 0;
                d->vx *= 0.8f;
            }
        }
        if (d->y > KILL_Y) { d->type = W_NONE; continue; }
        if (d->hot > 0) {                           /* a thrown gun hurts */
            d->hot--;
            d->spin += 0.6f;
            for (j = 0; j < NPLAYERS; j++) {
                if (j == d->thrower || g->pl[j].dead || !body_hit(&g->pl[j], d->x, d->y, 6))
                    continue;
                impact(g, d->x, d->y, g->pl[j].color);
                g->freeze = 4;
                damage(g, j, d->type == W_SPEAR ? 45 : d->type == W_SWORD ? 30 : 15,
                       d->vx * 0.8f, -7);
                d->vx *= -0.3f;
                d->hot = 0;
                break;
            }
            if (d->vy == 0) d->hot = 0;
        }
        for (j = 0; j < NPLAYERS; j++) {
            Player *pl = &g->pl[j];
            if (pl->dead || pl->ragdoll || pl->weapon != W_NONE || d->age < 20)
                continue;
            if (fabsf(pl->x - d->x) < 34 && d->y > pl->y - BODY_H && d->y < pl->y + 12) {
                pl->weapon = d->type;
                pl->ammo = d->ammo;
                pl->cooldown = 12;
                pl->punch_t = 0;
                burst(g, d->x, d->y - 10, pl->color, 14, 4.0f);
                ring(g, d->x, d->y - 10, 40, pl->color);
                g->sfx |= SFX_PICKUP;
                d->type = W_NONE;
                break;
            }
        }
    }
}

/* Crate stage: a beam from the sky picks someone, warns, then burns. */
static void update_laser(Game *g)
{
    int i;
    int sudden = g->round_t > SUDDEN_DEATH;
    if (!sudden || g->over_t > 0) { g->laser_t = 0; return; }

    if (g->round_t < 150) return;          /* a moment to get moving */

    if (g->laser_t > 0) {
        g->laser_t--;
    } else if (game_rand(g, 40) == 0) {
        i = game_rand(g, NPLAYERS);
        if (!g->pl[i].dead) {
            g->laser_x = g->pl[i].x;
            g->laser_t = LASER_WARN;
        }
    }
    if (g->laser_t == LASER_FIRE) g->sfx |= SFX_ZAP;
    if (g->laser_t == 0 || g->laser_t > LASER_FIRE) return;

    if (g->shake < 6) g->shake = 6;
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        if (!p->dead && fabsf(p->p[P_CHEST].x - g->laser_x) < 30)
            damage(g, i, 100, 0, -10);
    }
    if (g->laser_t == 1)
        for (i = 0; i < g->nblocks; i++) {
            Block *b = &g->block[i];
            if (g->laser_x > b->x && g->laser_x < b->x + b->w)
                hurt_block(g, b, 80);
        }
}

static void hurt_snake(Game *g, Snake *s, int dmg)
{
    if (s->hp <= 0) return;
    s->hp -= dmg;
    emit(g, FX_DOT, s->x, s->y - 8, 0x009BD24Au, 8, 5.0f, 4.0f, 26);
}

static void update_snakes(Game *g)
{
    int i, j;

    if (g->stage == STAGE_RAIN && g->over_t == 0 && g->round_t > 60 &&
        game_rand(g, 75) == 0) {
        Snake *s = add_snake(g, (float)(game_rand(g, 900) - 450), -520, -1, 600);
        if (s) s->vy = 2;
    }

    for (i = 0; i < g->nsnakes; i++) {
        Snake *s = &g->snake[i];
        float best = 1e9f, want = 0, floor;
        int prey = -1;
        if (s->hp <= 0) continue;
        if (s->bite > 0) s->bite--;
        if (s->life > 0 && --s->life == 0) {
            s->hp = 0;
            emit(g, FX_SMOKE, s->x, s->y - 8, 0x009BD24Au, 5, 2.0f, 10.0f, 22);
            continue;
        }
        floor = game_floor_below(g, s->x, s->y - 10);
        if (s->y < floor - 1) {                     /* falling */
            s->vy = fminf(s->vy + 0.4f, 9.0f);
            s->y = fminf(s->y + s->vy, floor);
            if (s->y > KILL_Y - 2) s->hp = 0;
        } else {
            s->y = floor;
            s->vy = 0;
        }
        for (j = 0; j < NPLAYERS; j++) {
            const Player *p = &g->pl[j];
            float px = p->p[P_HIP].x, d = fabsf(px - s->x);
            if (p->dead || j == s->owner || fabsf(p->p[P_HIP].y - s->y) > 90 || d > best)
                continue;
            best = d; prey = j; want = px > s->x ? 1.0f : -1.0f;
        }
        if (prey >= 0) s->vx += (want * 1.7f - s->vx) * 0.08f;
        else if (fabsf(s->vx) < 0.5f) s->vx = s->x < 0 ? 1.0f : -1.0f;
        /* turn back at edges and walls */
        if (s->vy == 0 && game_floor_below(g, s->x + s->vx * 12, s->y - 10) > s->y + 20)
            s->vx = -s->vx;
        else
            s->x += s->vx;
        if (g->stage == STAGE_PIT && s->y > 300) s->x = clampf(s->x, -378, 378);
        if (prey >= 0 && best < 30 && s->bite == 0 &&
            fabsf(g->pl[prey].p[P_FOOT_L].y - s->y) < 40) {
            Player *p = &g->pl[prey];
            s->bite = 34;
            p->hp -= 6;
            emit(g, FX_DOT, p->p[P_HIP].x, p->p[P_HIP].y, p->color, 8, 4.0f, 4.0f, 24);
            g->sfx |= SFX_PUNCH;
            if (p->hp <= 0) damage(g, prey, 1, 0, -6);
        }
    }
}

/* Lava creeps up, so staying low is not an option. */
static void update_lava(Game *g)
{
    int i;
    if (g->stage != STAGE_LAVA) return;
    if (g->round_t > 240 && g->lava > -120 && g->over_t == 0)
        g->lava -= 0.32f;
    if (g->frame % 4 == 0)
        emit(g, FX_DOT, (float)(game_rand(g, 1000) - 500), g->lava, 0x00FF9A2Eu,
             1, 4.0f, 4.0f, 30);
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        if (p->dead || p->p[P_HIP].y + 30 < g->lava) continue;
        emit(g, FX_SMOKE, p->p[P_HIP].x, g->lava, 0x00403038u, 10, 3.0f, 16.0f, 40);
        damage(g, i, 100, 0, -14);
    }
}

static void update_parts(Game *g)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        Part *p = &g->part[i];
        if (p->life <= 0) continue;
        p->life--;
        switch (p->kind) {
        case FX_DOT:    p->vy += 0.3f;  p->vx *= 0.97f; break;
        case FX_SQUARE: p->vy += 0.55f; p->vx *= 0.98f; break;
        case FX_SPARK:  p->vy += 0.25f; p->vx *= 0.88f; p->vy *= 0.90f; break;
        case FX_SMOKE:  p->vy -= 0.05f; p->vx *= 0.92f; p->vy *= 0.92f; p->size *= 1.025f; break;
        default: break;
        }
        p->x += p->vx;
        p->y += p->vy;
    }
    for (i = 0; i < g->nblocks; i++)
        if (g->block[i].flash > 0) g->block[i].flash--;
    g->shake *= 0.86f;
}

/* Scarves trail behind every fighter. */
static void update_scarf(Game *g, Player *pl)
{
    int i, it;
    pl->scarf[0] = pl->p[P_CHEST];
    pl->scarf[0].y -= 10;
    for (i = 1; i < SCARF; i++) {
        Vec cur = pl->scarf[i];
        pl->scarf[i].x += (cur.x - pl->scarf_old[i].x) * 0.86f - pl->dir * 0.5f;
        pl->scarf[i].y += (cur.y - pl->scarf_old[i].y) * 0.86f + 0.35f +
                          sinf(g->frame * 0.21f + i + pl->x * 0.01f) * 0.35f;
        pl->scarf_old[i] = cur;
    }
    for (it = 0; it < 2; it++)
        for (i = 1; i < SCARF; i++) {
            float dx = pl->scarf[i].x - pl->scarf[i - 1].x;
            float dy = pl->scarf[i].y - pl->scarf[i - 1].y;
            float d = sqrtf(dx * dx + dy * dy) + 0.001f;
            if (d > 11) {
                pl->scarf[i].x = pl->scarf[i - 1].x + dx / d * 11;
                pl->scarf[i].y = pl->scarf[i - 1].y + dy / d * 11;
            }
        }
}

static void push_apart(Player *a, Player *b)
{
    float dx = b->x - a->x, overlap = HALF_W * 2 - fabsf(dx), s;
    if (a->ragdoll || b->ragdoll || overlap <= 0 || fabsf(b->y - a->y) >= BODY_H)
        return;
    s = dx >= 0 ? 1.0f : -1.0f;
    a->x -= s * overlap * 0.25f;            /* soft, so bodies can squeeze past */
    b->x += s * overlap * 0.25f;
    a->vx -= s * 0.6f;
    b->vx += s * 0.6f;
}

static void update_camera(Game *g, int sw, int sh)
{
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    float base = sh / 720.0f, zx, zy, tz;
    int i;

    for (i = 0; i < NPLAYERS; i++) {
        const Player *p = &g->pl[i];
        float x, y;
        if (p->dead) continue;
        x = clampf(p->x, -760, 760);
        y = clampf(p->y, -420, 460);
        x0 = fminf(x0, x); x1 = fmaxf(x1, x);
        y0 = fminf(y0, y); y1 = fmaxf(y1, y);
    }
    if (x0 > x1) return;
    zx = sw / (x1 - x0 + 560);
    zy = sh / (y1 - y0 + 480);
    tz = clampf(zx < zy ? zx : zy, 0.55f * base, 1.05f * base);

    g->cam.x += ((x0 + x1) * 0.5f - g->cam.x) * 0.08f;
    g->cam.y += ((y0 + y1) * 0.5f - 60 - g->cam.y) * 0.08f;
    g->cam.zoom += (tz - g->cam.zoom) * 0.06f;
}

const float game_box_x[NBOXES] = { -170.0f, 80.0f, 330.0f };

void game_room_init(Game *g, int color)
{
    int i, k;
    Player *pl = &g->pl[0];

    memset(g, 0, sizeof(*g));
    g->seed = 0x51F15EEDu;
    g->stage = STAGE_ROOM;
    g->fighters = 1;
    g->color[0] = color;
    add_block(g, -520, ROOM_FLOOR, 1040, 200, 0, 99999);
    add_block(g, -520, -600, 40, 900, 0, 99999);
    add_block(g, 480, -600, 40, 900, 0, 99999);
    for (i = 0; i < NBOXES; i++)                    /* two thick walls each */
        for (k = -1; k <= 1; k += 2)
            add_block(g, game_box_x[i] + k * BOX_HALF - 6, ROOM_FLOOR - BOX_HIGH,
                      12, BOX_HIGH, 0, 99999);
    for (i = 1; i < NPLAYERS; i++)
        g->pl[i].out = g->pl[i].dead = 1;
    pl->color = game_colors[color];
    pl->human = 1;
    pl->x = -360; pl->y = ROOM_FLOOR;
    pl->dir = 1; pl->ax = 1;
    pl->hp = 100; pl->grounded = 1;
    pl->on_block = pl->on_crate = -1;
    game_pose(pl, pl->p);
    for (k = 0; k < NPOINTS; k++) pl->old[k] = pl->p[k];
    for (k = 0; k < SCARF; k++) pl->scarf[k] = pl->scarf_old[k] = pl->p[P_CHEST];
}

void game_room_update(Game *g, const Input *in)
{
    Player *pl = &g->pl[0];
    g->frame++;
    g->sfx = 0;
    if (pl->ragdoll) update_ragdoll(g, pl);
    else update_walking(g, pl, in);
    update_scarf(g, pl);
    update_parts(g);
    pl->prev_jump = in->jump;
    pl->prev_attack = in->attack;
    pl->prev_dash = in->dash;
}

void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h)
{
    int i, j, alive = 0, last = -1;
    g->frame++;
    g->sfx = 0;
    if (g->count > 0) {             /* 3, 2, 1: nobody moves yet */
        if (g->count <= 3 * COUNT_STEP && g->count % COUNT_STEP == 0) g->sfx |= SFX_BEEP;
        g->count--;
        for (i = 0; i < NPLAYERS; i++) {
            g->pl[i].human = in[i].human;
            g->pl[i].prev_jump = in[i].jump;
            g->pl[i].prev_attack = in[i].attack;
        }
        update_camera(g, screen_w, screen_h);
        return;
    }
    for (i = 0; i < NPLAYERS; i++)
        if (g->splat[i].t > 0 && g->splat[i].t < 1000) g->splat[i].t++;
    if (g->over_t > WIN_HOLD) {     /* the old stage leaves */
        if (++g->over_t > WIN_HOLD + SLIDE) new_round(g);
        else update_parts(g);
        return;
    }
    g->round_t++;

    /* hit-stop: a few still frames make a blow feel heavy */
    if (g->freeze > 0) { g->freeze--; g->shake *= 0.93f; return; }
    /* slow motion on the blow that ends the round */
    if (g->over_t > 0 && g->over_t < 45 && (g->frame & 1)) return;

    update_world(g);

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        Input cur = in[i];
        pl->human = cur.human;
        if (pl->out) continue;
        if (pl->hurt_t > 0) pl->hurt_t--;
        if (!cur.human && !pl->dead)
            bot_think(g, i, &cur);
        if (pl->dead) memset(&cur, 0, sizeof(cur));
        if (pl->cooldown > 0) pl->cooldown--;

        if (pl->ragdoll) {
            update_ragdoll(g, pl);
        } else {
            update_walking(g, pl, &cur);
            if (cur.attack && pl->weapon != W_NONE && pl->cooldown == 0 && !pl->ragdoll && !pl->hang)
                fire(g, i);
            if (cur.toss && !pl->prev_toss && pl->weapon != W_NONE) {
                add_drop(g, pl->weapon, pl->ammo, pl->x + pl->ax * 30,
                         pl->y - (80 - pl->ay * 30) * PS, pl->ax * 17, pl->ay * 17 - 3);
                for (j = 0; j < MAX_DROPS; j++)
                    if (g->drop[j].type != W_NONE && g->drop[j].age == 0 && !g->drop[j].hot) {
                        g->drop[j].hot = 40;
                        g->drop[j].thrower = i;
                    }
                pl->weapon = W_NONE;
                pl->ammo = 0;
                g->sfx |= SFX_JUMP;
            }
        }
        update_scarf(g, pl);
        pl->prev_jump = cur.jump;
        pl->prev_attack = cur.attack;
        pl->prev_dash = cur.dash;
        pl->prev_toss = cur.toss;
    }

    check_punches(g);
    update_bullets(g);
    update_drops(g);
    update_laser(g);
    update_snakes(g);
    update_lava(g);
    update_crates(g);
    update_hole(g);
    update_hazards(g);
    update_parts(g);
    for (i = 0; i < NPLAYERS; i++)
        for (j = i + 1; j < NPLAYERS; j++)
            if (!g->pl[i].dead && !g->pl[j].dead)
                push_apart(&g->pl[i], &g->pl[j]);

    for (i = 0; i < g->nsaws; i++) {
        const Saw *s = &g->saw[i];
        for (j = 0; j < NPLAYERS; j++) {
            if (g->pl[j].dead || !body_hit(&g->pl[j], s->x, s->y, s->r - 8)) continue;
            impact(g, g->pl[j].p[P_HIP].x, g->pl[j].p[P_HIP].y, g->pl[j].color);
            damage(g, j, 100, g->pl[j].x < s->x ? -12.0f : 12.0f, -16);
        }
    }

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        if (!pl->dead && pl->y > KILL_Y) {
            pl->dead = 1;
            pl->hp = 0;
            pl->ragdoll = 1;
            splat(g, i, pl->x, KILL_Y, -pl->x * 0.02f, -16, 1);
            g->sfx |= SFX_SMASH;
            g->shake = 12;
        }
        if (!pl->dead) { alive++; last = i; }
    }

    if (alive <= 1) {
        if (g->over_t == 0) {
            g->winner = last;
            if (last >= 0) g->pl[last].score++;
            g->praise = game_rand(g, 4);
            g->sfx |= SFX_WIN;
        }
        g->over_t++;
    }
    update_camera(g, screen_w, screen_h);
}
