#include <math.h>
#include <string.h>
#include "game.h"

#define GRAVITY     0.65f
#define RUN_SPEED   7.0f
#define JUMP_SPEED  16.4f
#define MAX_FALL    22.0f
#define HARD_FALL   20.0f   /* landing faster than this knocks you down */
#define HALF_W      (16.0f * PS)
#define STEP_UP     22.0f   /* walk up bumps this high */
#define AIR_RECOVER 18      /* frames of tumbling before you can act again */
#define BODY_H      (100.0f * PS)
#define GETUP_LEN   28

static const struct { int a, b; float len; } BONES[] = {
    { P_HEAD,  P_CHEST,   12 }, { P_CHEST,   P_HIP,     34 },
    { P_CHEST, P_ELBOW_L, 22 }, { P_ELBOW_L, P_HAND_L,  22 },
    { P_CHEST, P_ELBOW_R, 22 }, { P_ELBOW_R, P_HAND_R,  22 },
    { P_HIP,   P_KNEE_L,  27 }, { P_KNEE_L,  P_FOOT_L,  27 },
    { P_HIP,   P_KNEE_R,  27 }, { P_KNEE_R,  P_FOOT_R,  27 },
    { P_HEAD,  P_HIP,     45 },      /* stops the torso folding in half */
};
#define NBONES ((int)(sizeof(BONES) / sizeof(BONES[0])))

/* How hard each joint pulls towards the pose. Loose arms give the wobble. */
static const float MUSCLE[NPOINTS] = {
    0.25f, 0.36f, 0.62f, 0.30f, 0.27f, 0.30f, 0.27f, 0.66f, 0.82f, 0.66f, 0.82f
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

static int push_crate(Game *g, Block *b, float dx, int depth);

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
    add_block(g, -half - 40, -700, 40, 1900, 0, 99999);
    add_block(g, half, -700, 40, 1900, 0, 99999);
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

/* Rolling ground: columns under a line through (x,y) points. */
static void terrain(Game *g, const float (*pt)[2], int n)
{
    const float W = 34.0f;
    int k;
    for (k = 0; k + 1 < n; k++) {
        float x0 = pt[k][0], x1 = pt[k + 1][0], y0 = pt[k][1], y1 = pt[k + 1][1];
        int cols = (int)((x1 - x0) / W + 0.5f), i;
        float w = (x1 - x0) / cols, prev = y0;
        for (i = 0; i < cols; i++) {                /* rounded crests and dips */
            float u = (i + 1.0f) / cols;
            float next = y0 + (y1 - y0) * (0.4f * u + 0.6f * (0.5f - 0.5f * cosf(u * 3.14159f)));
            Block *b = add_block(g, x0 + i * w, (prev + next) * 0.5f, w, 700, 0, 99999);
            b->terrain = 1;
            b->slope = (next - prev) * 0.5f;
            prev = next;
        }
    }
}
#define TERRAIN(a) terrain(g, a, (int)(sizeof(a) / sizeof(a[0])))

static void add_stalactite(Game *g, float x)
{
    add_spikes(g, x - 26, -300, 52, 120, 1);
    g->spike[g->nspikes - 1].fall = 1;
}

static void build_stage(Game *g)
{
    int i, s;
    Block *b;
    g->nblocks = g->nspikes = g->nsaws = g->nsnakes = 0;
    memset(g->loose, 0, sizeof(g->loose));
    memset(&g->ball, 0, sizeof(g->ball));
    memset(&g->hole, 0, sizeof(g->hole));
    memset(&g->beam, 0, sizeof(g->beam));
    memset(g->fuse, 0, sizeof(g->fuse));
    switch (g->stage) {
    case STAGE_ICE:                                 /* a frozen lake: it all breaks */
        for (i = 0; i < 14; i++)
            add_block(g, -910.0f + i * 130, 300, 130, 70, 0, 100);
        for (s = -1; s <= 1; s += 2) {
            add_block(g, s * 360.0f - 75, 150, 150, 36, 1, 70);
            add_block(g, s * 680.0f - 60, 60, 120, 36, 1, 70);
        }
        add_block(g, -90, -20, 180, 36, 1, 90);
        add_walls(g, 910);
        break;
    case STAGE_CRATES: {                            /* a warehouse stuffed full of crates */
        static const signed char H[] = {    /* crates high, column by column */
            3, 4, 3, 0, 0, 1, 2, 3, 4, 3, 2, 1, 0, 0, 2, 3, 3, 2, 0, 0, 1, 2, 3, 4, 3, 2, 1, 0, 3, 4 };
        add_block(g, -900, 360, 1800, 340, 0, 99999);
        add_walls(g, 900);
        for (i = 0; i < 30; i++) {
            int k;
            for (k = 0; k < H[i]; k++) {
                float x = -840.0f + i * CRATE, y = 360 - (k + 1) * CRATE;
                put_crate(g, x, y, 55);
            }
        }
        add_block(g, -420, 40, 190, 24, 1, 110);    /* shelves, loaded too */
        add_block(g,  250, 40, 190, 24, 1, 110);
        stack(g, -390, 40, 2); stack(g, -334, 40, 1);
        stack(g, 290, 40, 1); stack(g, 346, 40, 2);
        break;
    }
    case STAGE_SPIKES:                              /* one slip and you are kebab */
        add_block(g, -900, 150, 480, 600, 0, 99999);
        add_block(g, 420, 150, 480, 600, 0, 99999);
        add_block(g, -170, 150, 340, 60, 0, 99999);
        add_block(g, -350, 0, 120, 24, 1, 120);
        add_block(g, 230, 0, 120, 24, 1, 120);
        add_spikes(g, -170, 210, 340, 26, 1);
        add_spikes(g, -420, 210, 24, 310, 3);
        add_spikes(g, 396, 210, 24, 310, 2);
        add_spikes(g, -420, 500, 840, 140, 0);
        add_walls(g, 900);
        break;
    case STAGE_CHAINS:                              /* a rope bridge over saws */
        add_block(g, -900, 190, 400, 600, 0, 99999);
        add_block(g, 500, 190, 400, 600, 0, 99999);
        for (i = 0; i < 16; i++) {
            float x = -500.0f + i * 62.5f, u = (x + 31.25f) / 500.0f;
            b = add_block(g, x, 196 + 110 * (1 - u * u), 62.5f, 22, 1, 80);
            swing(b, 0, 9 * (1 - u * u), 0.0f);
        }
        b = add_block(g, -110, 40, 220, 24, 1, 110); swing(b, 260, 0, 1.6f);
        add_saw(g, 0, 520, 66, 420, 0.0f);
        add_saw(g, 0, -260, 46, 500, 2.0f);
        break;
    case STAGE_BOULDER:                             /* hide in a hole, keep low */
        add_block(g, -900, GROUND_Y, 572, 400, 0, 99999);
        add_block(g, -272, GROUND_Y, 244, 400, 0, 99999);
        add_block(g, 28, GROUND_Y, 244, 400, 0, 99999);
        add_block(g, 328, GROUND_Y, 572, 400, 0, 99999);
        for (i = -1; i <= 1; i++)                   /* the bottoms of the holes */
            add_block(g, i * 300.0f - 28, GROUND_Y + 62, 56, 338, 0, 99999);
        add_walls(g, 900);
        break;
    case STAGE_FOREST: {                            /* rolling hills, giant trees */
        static const float H[][2] = { { -900, 210 }, { -700, 210 }, { -450, 320 },
            { -250, 250 }, { 0, 340 }, { 250, 250 }, { 450, 320 }, { 700, 210 }, { 900, 210 } };
        TERRAIN(H);
        add_walls(g, 900);
        add_block(g, -110, 80, 220, 24, 1, 130);
        break;
    }
    case STAGE_TOWERS: {                            /* rooftops in the rain */
        static const float R[5][3] = { { -900, 300, 180 }, { -500, 240, 330 },
            { -160, 330, 220 }, { 270, 220, 350 }, { 590, 310, 130 } };
        for (i = 0; i < 5; i++)
            add_block(g, R[i][0], R[i][2], R[i][1], 700, 0, 99999);
        stack(g, -860, 180, 2);
        stack(g, -30, 220, 1);
        put_crate(g, 440, 350 - CRATE, 60);
        stack(g, 800, 130, 2);
        break;
    }
    case STAGE_PIT:                                 /* guns below, snakes too */
        add_block(g, -900, 130, 500, 500, 0, 99999);
        add_block(g, 400, 130, 500, 500, 0, 99999);
        add_block(g, -400, PIT_FLOOR, 800, 300, 0, 99999);
        for (i = 0; i < 8; i++)                     /* an old bridge */
            add_block(g, -400.0f + i * 100, 110, 100, 18, 1, 45);
        for (i = 0; i < 8; i++)
            add_snake(g, -350.0f + i * 100, PIT_FLOOR, -1, 0);
        add_walls(g, 900);
        break;
    case STAGE_ARENA: {                             /* a bowl with a saw in it */
        static const float H[][2] = { { -900, 90 }, { -700, 180 }, { -450, 280 },
            { -250, 330 }, { 250, 330 }, { 450, 280 }, { 700, 180 }, { 900, 90 } };
        TERRAIN(H);
        add_walls(g, 900);
        add_saw(g, 0, 332, 58, 240, 1.57f);
        break;
    }
    case STAGE_CRUSHERS:                            /* mind your head */
        add_block(g, -900, 300, 1800, 400, 0, 99999);
        add_walls(g, 900);
        for (i = 0; i < 5; i++) {
            add_spikes(g, -765.0f + i * 340, -700, 170, 0, 1);
            g->spike[i].crush = 1;
            g->spike[i].phase = (i & 1) * 160 + i * 20;
        }
        break;
    case STAGE_RAIN: {                              /* snakes over an old temple */
        static const float H[][2] = { { -900, 340 }, { -500, 340 }, { -150, 190 },
            { 150, 190 }, { 500, 340 }, { 900, 340 } };
        TERRAIN(H);
        add_walls(g, 900);
        break;
    }
    case STAGE_LAVA: {                              /* climb: the floor is rising */
        static const float P[7][3] = { { -900, 220, 250 }, { -560, 130, 130 },
            { -310, 140, 300 }, { -70, 140, 20 }, { 170, 140, 300 },
            { 430, 130, 130 }, { 680, 220, 250 } };
        for (i = 0; i < 7; i++)
            add_block(g, P[i][0], P[i][2], P[i][1], 700, 0, 99999);
        add_block(g, -320, -150, 170, 26, 1, 120);
        add_block(g, 150, -150, 170, 26, 1, 120);
        break;
    }
    case STAGE_DESERT: {                            /* dunes: blasts dig craters */
        static const float H[][2] = { { -950, 310 }, { -700, 220 }, { -450, 320 },
            { -200, 230 }, { 100, 340 }, { 420, 220 }, { 700, 320 }, { 950, 250 } };
        TERRAIN(H);
        add_walls(g, 950);
        break;
    }
    case STAGE_CAVE: {                              /* the ceiling is hungry */
        static const float H[][2] = { { -900, 290 }, { -600, 340 }, { -350, 270 },
            { -100, 340 }, { 150, 340 }, { 400, 260 }, { 650, 340 }, { 900, 290 } };
        TERRAIN(H);
        add_walls(g, 900);
        add_block(g, -900, -700, 1800, 400, 0, 99999);
        for (i = 0; i < 9; i++)
            add_stalactite(g, -720.0f + i * 180);
        break;
    }
    case STAGE_SHIP:                                /* a whole ship: mind the weight */
        for (i = 0; i < 28; i++) {
            float x = -700.0f + i * 50;
            b = add_block(g, x, i < 3 || i > 24 ? 220.0f : 280.0f, 50, 130, 0, 99999);
            b->terrain = 1;
        }
        add_block(g, -110, 40, 220, 22, 1, 99999);
        add_block(g, -470, -70, 140, 22, 1, 99999);
        add_block(g, 330, -70, 140, 22, 1, 99999);
        break;
    case STAGE_SHROOM: {                            /* springy mushrooms */
        static const float M[4][2] = { { -420, 350 }, { 420, 350 }, { -640, 40 }, { 640, 40 } };
        add_block(g, -900, 300, 330, 400, 0, 99999);
        add_block(g, -230, 300, 460, 400, 0, 99999);
        add_block(g, 570, 300, 330, 400, 0, 99999);
        for (i = 0; i < 4; i++) {
            b = add_block(g, M[i][0] - 80, M[i][1], 160, 28, 1, 99999);
            b->bounce = 1;
        }
        add_block(g, -100, -60, 200, 24, 1, 130);
        add_walls(g, 900);
        break;
    }
    case STAGE_BLOCKS: {                            /* hills made of cubes */
        static const signed char H[30] = {          /* cubes high above y = 420 */
            4, 4, 3, 3, 2, 2, 2, 1, 1, 2, 2, 3, 4, 5, 5, 4, 3, 2, 2, 1, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5 };
        for (i = 0; i < 30; i++)
            add_block(g, -900.0f + i * CUBE, 420.0f - H[i] * CUBE, CUBE, 700, 0, 99999);
        add_walls(g, 900);
        for (i = 0; i < 4; i++) {                   /* floating ledges that break */
            add_block(g, -600.0f + i * CUBE, 0, CUBE, CUBE, 0, 60);
            add_block(g,  360.0f + i * CUBE, 0, CUBE, CUBE, 0, 60);
        }
        for (i = 0; i < 3; i++)
            add_block(g, -90.0f + i * CUBE, -130, CUBE, CUBE, 0, 60);
        break;
    }
    default:                                        /* factory: belts and lifts */
        b = add_block(g, -900, 300, 870, 44, 0, 900); b->belt = -1.8f;
        b = add_block(g,   30, 300, 870, 44, 0, 900); b->belt = 1.8f;
        b = add_block(g, -600, 130, 180, 40, 1, 130); swing(b, 0, 70, 0.0f);
        b = add_block(g,  420, 130, 180, 40, 1, 130); swing(b, 0, 70, 3.1f);
        b = add_block(g,  -90, -40, 180, 40, 1, 130); swing(b, 280, 0, 0.0f);
        add_saw(g, 0, 318, 34, 0, 0.0f);
        stack(g, -760, 300, 2);
        put_crate(g, 720, 300 - CRATE, 60);
        add_walls(g, 900);
        break;
    }
}

static const int AMMO[NWEAPONS] = { 0, 7, 4, 3, 30, 3, 3, 14, 10, 1, 60, 3, 3, 8, 8, 1,
                                    6, 28, 5, 12, 3, 70, 2, 8, 6, 10 };

/* Where the four start: x, and a height to look for ground from. */
static const float SPAWN[NSTAGES][NPLAYERS][2] = {
    { { -600, 100 }, { 600, 100 }, { -150, 250 }, { 150, 250 } },       /* ice */
    { { -520, 100 }, { 500, 100 }, { -140, 100 }, { 130, 100 } },       /* crates */
    { { -600, 100 }, { 600, 100 }, { -110, 100 }, { 110, 100 } },       /* spikes */
    { { -700, 100 }, { 700, 100 }, { -560, 100 }, { 560, 100 } },       /* chains */
    { { -600, 200 }, { 600, 200 }, { -150, 200 }, { 150, 200 } },       /* boulder */
    { { -600, -300 }, { 600, -300 }, { -200, 100 }, { 200, 100 } },     /* forest */
    { { -720, -300 }, { 720, -300 }, { -90, -300 }, { 90, -300 } },     /* rooftops */
    { { -600, 50 }, { 600, 50 }, { -480, 50 }, { 480, 50 } },           /* pit */
    { { -560, -100 }, { 560, -100 }, { -380, -100 }, { 380, -100 } },   /* arena */
    { { -840, 200 }, { 840, 200 }, { -510, 200 }, { 510, 200 } },       /* crushers */
    { { -500, 200 }, { 500, 200 }, { -250, 200 }, { 250, 200 } },       /* factory */
    { { -700, 100 }, { 700, 100 }, { -100, 100 }, { 100, 100 } },       /* temple */
    { { -790, 100 }, { 790, 100 }, { -240, 100 }, { 240, 100 } },       /* lava */
    { { -700, -100 }, { 700, -100 }, { -200, -100 }, { 420, -100 } },   /* desert */
    { { -750, 0 }, { 750, 0 }, { -270, 0 }, { 270, 0 } },               /* cave */
    { { -450, 100 }, { 450, 100 }, { -150, 100 }, { 150, 100 } },       /* ship */
    { { -750, 100 }, { 750, 100 }, { -150, 100 }, { 150, 100 } },       /* mushrooms */
    { { -690, -300 }, { 690, -300 }, { -210, -300 }, { 210, -300 } },   /* cubes */
};

static void update_world(Game *g);

const uint32_t game_colors[NCOLORS] = {
    0x00FF5C57u, 0x004FB8FFu, 0x007EE06Au, 0x00FFC93Cu,
    0x00E070FFu, 0x00FF8A2Eu, 0x0040E8D0u, 0x00F0F2F8u
};

/* Stages that do not carry you about by themselves: green light, red light
   takes the first CALM_RED of them, survival takes them all. */
static const int CALM[] = { STAGE_BLOCKS, STAGE_FOREST, STAGE_DESERT, STAGE_CRATES,
                            STAGE_TOWERS, STAGE_CAVE, STAGE_ICE, STAGE_RAIN, STAGE_SHROOM };
#define CALM_RED 6
#define CALM_ALL ((int)(sizeof(CALM) / sizeof(CALM[0])))

/* RANDOM: mostly plain fights. Each special turns up once before any of them
   comes again, with one or two plain rounds in between. */
static void deal_rule(Game *g)
{
    static const int SPECIAL[4] = { MODE_SURVIVE, MODE_LIGHTS, RULE_BLAST, RULE_DRAGON };
    int i, k;
    if (g->plain > 0 || g->round == 0) {
        if (g->plain > 0) g->plain--;
        g->rule = MODE_FIGHT;
        return;
    }
    if (g->mix_at % 4 == 0) {
        int last = g->mix[3];
        for (i = 0; i < 4; i++) g->mix[i] = SPECIAL[i];
        for (i = 3; i > 0; i--) {
            int t = g->mix[i];
            k = game_rand(g, i + 1);
            g->mix[i] = g->mix[k]; g->mix[k] = t;
        }
        if (g->mix[0] == last) { g->mix[0] = g->mix[1]; g->mix[1] = last; }
    }
    g->rule = g->mix[g->mix_at++ % 4];
    g->plain = 1 + game_rand(g, 2);
}

static void new_round(Game *g)
{
    int i, k;

    g->rule = g->mode;
    if (g->mode == MODE_RANDOM) deal_rule(g);
    g->stage = g->round % NSTAGES;
    if (g->shuffle && g->rule != MODE_SURVIVE && g->rule != MODE_LIGHTS && g->rule != RULE_DRAGON) {                       /* every stage once, in any order */
        if (g->bag_at == 0 || g->bag_at >= NROTATION) {
            int last = g->bag[NROTATION - 1], n = 0;
            for (i = 0; i < NSTAGES; i++)
                if (i != STAGE_CHAINS && i != STAGE_CRUSHERS) g->bag[n++] = i;
            for (i = n - 1; i > 0; i--) {
                int t = g->bag[i];
                k = game_rand(g, i + 1);
                g->bag[i] = g->bag[k]; g->bag[k] = t;
            }
            if (g->bag[0] == last) { g->bag[0] = g->bag[1]; g->bag[1] = last; }
            g->bag_at = 0;
        }
        g->stage = g->bag[g->bag_at++];
    }
    if (g->rule == MODE_SURVIVE || g->rule == MODE_LIGHTS)  /* still ground; no ice for red light */
        g->stage = CALM[g->round % (g->rule == MODE_SURVIVE ? CALM_ALL : CALM_RED)];
    else if (g->rule == RULE_DRAGON)
        g->stage = CALM[g->round % CALM_RED];
    memset(g->bomb, 0, sizeof(g->bomb));
    memset(&g->lights, 0, sizeof(g->lights));
    g->lights.len = 150;
    memset(g->mind, 0, sizeof(g->mind));
    g->tilt = g->tilt_v = 0;
    memset(&g->shark, 0, sizeof(g->shark));
    build_stage(g);
    update_world(g);
    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        int score = pl->score, human = pl->human, hat = pl->hat, face = pl->face;
        memset(pl, 0, sizeof(*pl));
        pl->score = score;
        pl->human = human;
        pl->hat = hat;
        pl->face = face;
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
    g->ev_at = 0;
    memset(&g->box, 0, sizeof(g->box));
    g->drg_hp = g->drg_hurt = 0;
    if (g->shuffle && game_rand(g, 3) != 0) {
        g->ev_at = 420 + game_rand(g, 480);
        g->ev = game_rand(g, NEVENTS);
        g->ev_dir = game_rand(g, 2) ? 1 : -1;
    }
    if (g->rule == MODE_SURVIVE || g->rule == MODE_LIGHTS) {
        g->ev_at = g->rule == MODE_SURVIVE ? 900 : 0;
        g->ev = EV_DRAGON;
        g->ev_dir = game_rand(g, 2) ? 1 : -1;
    } else if (g->rule == RULE_DRAGON) {
        g->ev_at = 150;
        g->ev = EV_DRAGON;
        g->ev_dir = game_rand(g, 2) ? 1 : -1;
    }
    g->count = 3 * COUNT_STEP + SLIDE;
    memset(g->splat, 0, sizeof(g->splat));
    g->winner = -1;
    g->round++;
    if (g->shuffle && g->rule == MODE_FIGHT && g->round % BOX_EVERY == 0) {
        static const float AT[5] = { 0, -200, 200, -450, 450 };
        int k5;
        for (k5 = 0; k5 < 5 && game_floor_below(g, AT[k5], -450) >= KILL_Y; k5++) ;
        g->box.x = AT[k5 < 5 ? k5 : 0];
        g->box.y = -520;
        g->box.state = 1;
    }
}

void game_next_round(Game *g) { new_round(g); }

void game_start(Game *g, int fighters, const int color[NPLAYERS])
{
    uint32_t seed = g->seed ? g->seed : 0x2F6E2B1u;
    int i, at = g->bag_at, bag[NSTAGES];
    int mode = g->mode;
    memcpy(bag, g->bag, sizeof(bag));
    memset(g, 0, sizeof(*g));
    g->mode = mode;
    memcpy(g->bag, bag, sizeof(bag));       /* a new match carries on the list */
    g->bag_at = at;
    g->seed = seed;
    g->fighters = fighters;
    for (i = 0; i < NPLAYERS; i++) g->color[i] = color[i];
    g->shuffle = 1;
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
    Part *p;
    for (i = 0; i < 24; i++) {                  /* a free one nearby, else the oldest */
        p = &g->part[g->part_at];
        g->part_at = (g->part_at + 1) % MAX_PARTS;
        if (p->life <= 0) break;
    }
    p = &g->part[(g->part_at + MAX_PARTS - 1) % MAX_PARTS];
    memset(p, 0, sizeof(*p));
    p->kind = kind; p->x = x; p->y = y; p->color = color;
    return p;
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
        p->vy = sinf(a) * v - (kind == FX_SQUARE || kind == FX_STAR ? speed * 0.5f : 0);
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

/* Dust thrown along the ground, more to one side if asked. */
static void puffs(Game *g, float x, float y, int n, float spread, float lean, float size)
{
    int i;
    for (i = 0; i < n; i++) {
        Part *p = new_part(g, FX_PUFF, x + game_rand(g, 21) - 10, y - game_rand(g, 6),
                           i & 1 ? 0x00E8EEF8u : 0x00B8C4DCu);
        p->vx = ((i & 1) ? 1.0f : -1.0f) * spread * (30 + game_rand(g, 71)) / 100.0f + lean;
        p->vy = -game_rand(g, 100) / 70.0f;
        p->size = size * (60 + game_rand(g, 71)) / 100.0f;
        p->life = p->max = 16 + game_rand(g, 14);
    }
}

static void streaks(Game *g, float x, float y, uint32_t color, int n, float vx, float vy)
{
    int i;
    for (i = 0; i < n; i++) {
        Part *p = new_part(g, FX_STREAK, x + game_rand(g, 29) - 14, y + game_rand(g, 45) - 22, color);
        p->vx = vx * (60 + game_rand(g, 81)) / 100.0f;
        p->vy = vy * (60 + game_rand(g, 81)) / 100.0f;
        p->size = 1.6f + game_rand(g, 20) / 10.0f;
        p->life = p->max = 8 + game_rand(g, 8);
    }
}

static void impact(Game *g, float x, float y, uint32_t color)
{
    emit(g, FX_SPARK, x, y, 0x00FFB830u, 16, 14.0f, 3.2f, 16);
    emit(g, FX_DOT, x, y, color, 12, 7.0f, 4.0f, 34);
    emit(g, FX_STAR, x, y, 0x00FFF08Au, 3, 6.0f, 11.0f, 22);
    ring(g, x, y, 54, 0x00FFFFFFu);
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
    puffs(g, x + w / 2, y + h, 8, 5.0f, 0, 13.0f);
    ring(g, x + w / 2, y + h / 2, 70, 0x00B0B8C8u);
    if (g->shake < 10) g->shake = 10;
    g->sfx |= SFX_SMASH;
}

static void add_fuse(Game *g, float x, float y, int frames)
{
    int i;
    for (i = 0; i < MAX_FUSES; i++)
        if (g->fuse[i].t <= 0) {
            g->fuse[i].x = x; g->fuse[i].y = y; g->fuse[i].t = frames;
            return;
        }
}

/* Break a lump off and let it fall: heads beware. */
static void ice_chunks(Game *g, const Block *b)
{
    int k, made = 0, want = b->w > 140 ? 3 : 2;
    for (k = 0; k < MAX_LOOSE && made < want; k++) {
        Loose *c = &g->loose[k];
        if (c->live) continue;
        memset(c, 0, sizeof(*c));
        c->live = c->ice = 1;
        c->hp = 1;
        c->x = b->x + b->w * (made + 0.5f) / want;
        c->y = b->y + CRATE / 2;
        c->vx = (game_rand(g, 21) - 10) * 0.12f;
        c->vy = 1.0f;
        c->av = (game_rand(g, 21) - 10) * 0.008f;
        made++;
    }
}

static void hurt_block(Game *g, Block *b, int dmg)
{
    if (b->hp <= 0 || b->terrain || b->hp > 9000) return;   /* bedrock never flashes */
    b->hp -= dmg;
    b->flash = 5;
    if (b->hp <= 0) {
        shatter(g, b->x, b->y, b->w, b->h);
        if (g->stage == STAGE_ICE && b->y < 250) ice_chunks(g, b);
        if (b->crate == 2) add_fuse(g, b->x + b->w / 2, b->y + b->h / 2, 5);
    }
}

/* Walking into a crate shoves it along, if there is room. */
static int push_crate(Game *g, Block *b, float dx, int depth)
{
    int i;
    for (i = 0; i < g->nblocks; i++) {
        const Block *o = &g->block[i];
        if (o == b || o->hp <= 0 || o->oneway) continue;
        if (b->x + dx + b->w > o->x + 0.5f && b->x + dx < o->x + o->w - 0.5f &&
            b->y + b->h > o->y + 0.5f && b->y < o->y + o->h - 0.5f &&
            !(o->crate && depth < 3 && push_crate(g, &g->block[i], dx, depth + 1)))
            return 0;
    }
    b->x += dx;
    b->hx = b->x;
    return 1;
}

/* ------------------------------------------------------------- platforms */

static void update_world(Game *g)
{
    float t = g->frame * 0.018f;
    int i;

    if (g->stage == STAGE_SHIP) {   /* everyone to one side and over she goes */
        float sum = 0, want, bob = sinf(t * 1.4f) * 7;
        int n = 0;
        for (i = 0; i < NPLAYERS; i++)
            if (!g->pl[i].dead && !g->pl[i].out) { sum += g->pl[i].x; n++; }
        want = (n ? clampf(sum / n / 420.0f, -1, 1) * 0.17f : 0) + sinf(t) * 0.025f;
        g->tilt_v = (g->tilt_v + (want - g->tilt) * 0.0025f) * 0.95f;
        g->tilt += g->tilt_v;
        for (i = 0; i < g->nblocks; i++) {
            Block *b = &g->block[i];
            float ny = b->hy + bob + g->tilt * (b->x + b->w * 0.5f);
            b->dx = 0; b->dy = ny - b->y; b->y = ny;
            if (b->terrain) b->slope = g->tilt * b->w * 0.5f;
        }
        return;
    }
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

/* Where the knee or elbow goes for a limb of two equal bones. */
static void bend(const Vec *from, Vec *to, Vec *mid, float bone, float side)
{
    float dx = to->x - from->x, dy = to->y - from->y;
    float d = sqrtf(dx * dx + dy * dy) + 0.001f, h;
    if (d > bone * 2) {
        to->x = from->x + dx * bone * 2 / d;
        to->y = from->y + dy * bone * 2 / d;
        dx = to->x - from->x; dy = to->y - from->y;
        d = bone * 2;
    }
    h = sqrtf(fmaxf(0, bone * bone - d * d * 0.25f)) * side;
    set(mid, from->x + dx * 0.5f + dy / d * h, from->y + dy * 0.5f - dx / d * h);
}

static float mixf(float a, float b, float t) { return a + (b - a) * t; }

/* A two-bone limb from angles: 0 hangs straight down, positive swings the way
   f points; fold is how far the lower bone turns from the upper one. */
static void limb(const Vec *root, Vec *mid, Vec *end, float bone,
                 float a, float fold, float f)
{
    set(mid, root->x + sinf(a) * f * bone, root->y + cosf(a) * bone);
    set(end, mid->x + sinf(a + fold) * f * bone, mid->y + cosf(a + fold) * bone);
}

/* Thigh swing: short upright steps when slow, long leaping ones when fast. */
static float stride_of(float speed)
{
    return 0.42f + 0.40f * clampf((speed - 2.5f) / (RUN_SPEED - 2.5f), 0, 1);
}

static void pose_full(const Player *pl, Vec o[NPOINTS])
{
    float x = pl->x, y = pl->y, d = (float)pl->dir;
    float run = clampf(fabsf(pl->vx) / RUN_SPEED, 0, 1);
    float go = pl->vx < 0 ? -1.0f : 1.0f;
    float breath = sinf(pl->anim) * (1.0f - run);
    int k;

    if (!pl->grounded) {
        /* leg and arm angles: rising, then falling; {thigh, knee} x2, arm x2 */
        static const float JUMP[3][2][6] = {
            { {  1.25f, -1.60f, -0.30f, -0.90f,  2.30f, -0.80f },      /* stride */
              {  0.45f, -0.40f, -0.40f, -0.35f,  2.20f, -2.20f } },
            { {  1.35f, -2.10f,  0.95f, -2.00f,  0.90f,  0.50f },      /* tuck */
              {  0.20f, -0.90f, -0.10f, -1.20f,  2.80f, -2.80f } },
            { {  0.85f, -0.20f, -0.85f, -0.20f,  2.60f, -2.60f },      /* star */
              {  0.55f, -0.30f, -0.55f, -0.30f,  1.70f, -1.70f } },
        };
        const float (*j)[6] = JUMP[pl->jumps % 3];
        float t = clampf(0.5f + pl->vy / 14.0f, 0, 1);  /* rising -> falling */
        float kick = sinf(pl->anim * 3.0f) * t * 0.25f;
        float lean = clampf(pl->vx * 1.2f, -9, 9);
        set(&o[P_HIP],   x, y - 52);
        set(&o[P_CHEST], x + lean * 0.6f, y - 86);
        set(&o[P_HEAD],  x + lean + d * 2, y - 97);
        limb(&o[P_HIP], &o[P_KNEE_L], &o[P_FOOT_L], 27,
             mixf(j[0][0], j[1][0], t) + kick, mixf(j[0][1], j[1][1], t), d);
        limb(&o[P_HIP], &o[P_KNEE_R], &o[P_FOOT_R], 27,
             mixf(j[0][2], j[1][2], t) - kick, mixf(j[0][3], j[1][3], t), d);
        limb(&o[P_CHEST], &o[P_ELBOW_L], &o[P_HAND_L], 22,
             mixf(j[0][4], j[1][4], t) + kick, 0.35f, d);
        limb(&o[P_CHEST], &o[P_ELBOW_R], &o[P_HAND_R], 22,
             mixf(j[0][5], j[1][5], t) + kick, -0.35f, d);
    } else {
        /* walk is the stride phase; legs scissor, the swinging knee folds */
        float ph = pl->walk, sq = clampf(pl->land_t / 8.0f, 0, 1);
        float speed = fabsf(pl->vx);
        float moving = clampf(speed / 1.2f, 0, 1);
        float fast = clampf((speed - 2.5f) / (RUN_SPEED - 2.5f), 0, 1);
        float lean = go * (0.04f * moving + 0.20f * fast);
        float sw = sinf(ph) * stride_of(speed), cw = cosf(ph);
        float lift = 0.60f + 0.70f * fast;
        float al = mixf(0.11f, sw, moving) + sq * 0.45f;
        float ar = mixf(-0.11f, -sw, moving) - sq * 0.45f;
        float fl = mixf(0.08f, 0.08f + lift * clampf(cw, 0, 1), moving) + sq * 0.9f;
        float fr = mixf(0.08f, 0.08f + lift * clampf(-cw, 0, 1), moving) + sq * 0.9f;
        float reach = mixf(0.45f, 1.05f, fast), elbow = mixf(0.18f, 0.80f, fast);
        float low, sway = breath * 0.06f;
        set(&o[P_HIP], x, 0);
        limb(&o[P_HIP], &o[P_KNEE_L], &o[P_FOOT_L], 27, al, -fl, go);
        limb(&o[P_HIP], &o[P_KNEE_R], &o[P_FOOT_R], 27, ar, -fr, go);
        low = fmaxf(o[P_FOOT_L].y, o[P_FOOT_R].y);      /* the lower foot stands */
        o[P_HIP].y = y - low;
        o[P_KNEE_L].y += y - low;  o[P_FOOT_L].y += y - low;
        o[P_KNEE_R].y += y - low;  o[P_FOOT_R].y += y - low;
        set(&o[P_CHEST], x + sinf(lean) * 34, o[P_HIP].y - cosf(lean) * 34 + sq * 3);
        set(&o[P_HEAD],  o[P_CHEST].x + sinf(lean) * 12 + d,
            o[P_CHEST].y - cosf(lean) * 12 + breath * 0.8f);
        /* loose arms, hanging a little clear of the body, swinging wide */
        limb(&o[P_CHEST], &o[P_ELBOW_L], &o[P_HAND_L], 22,
             mixf(0.16f + sway, -sinf(ph) * reach, moving) + sq * 0.6f,
             mixf(0.12f, elbow, moving), go);
        limb(&o[P_CHEST], &o[P_ELBOW_R], &o[P_HAND_R], 22,
             mixf(-0.16f - sway, sinf(ph) * reach, moving) - sq * 0.6f,
             mixf(-0.12f, elbow, moving), go);
    }

    if (pl->grounded && pl->cheer) {                /* the victory wiggle */
        float a = pl->anim * 2.6f, hop = fabsf(sinf(a)) * 12;
        set(&o[P_HIP],   x + cosf(a) * 9, y - 42 - hop);
        set(&o[P_CHEST], x - cosf(a) * 5, y - 74 - hop);
        set(&o[P_HEAD],  x - cosf(a) * 11, y - 92 - hop);
        set(&o[P_HAND_L], o[P_CHEST].x - 26, o[P_CHEST].y - 18 - sinf(a) * 20);
        set(&o[P_HAND_R], o[P_CHEST].x + 26, o[P_CHEST].y - 18 + sinf(a) * 20);
    } else if (pl->grounded && (pl->skid_t || pl->teeter)) {
        float a = pl->anim * 5.0f;
        float side = pl->teeter ? (float)pl->teeter : (pl->vx < 0 ? -1.0f : 1.0f);
        float back = pl->teeter ? sinf(pl->anim * 2.2f) * 13 : -18;
        set(&o[P_HIP],   x - side * back * 0.3f, y - 43);
        set(&o[P_CHEST], x + side * back, y - 72);
        set(&o[P_HEAD],  x + side * back * 1.7f, y - 89);
        set(&o[P_HAND_L], o[P_CHEST].x + cosf(a) * 33, o[P_CHEST].y + sinf(a) * 30);
        set(&o[P_HAND_R], o[P_CHEST].x + cosf(a + 3.14f) * 33, o[P_CHEST].y + sinf(a + 3.14f) * 30);
        set(&o[P_FOOT_L], x + side * 16, y);
        set(&o[P_FOOT_R], x - side * 10, y - (pl->teeter ? 10 + sinf(a * 0.5f) * 10 : 0));
    } else if (pl->grounded && pl->dizzy_t) {       /* seasick on dry land */
        float a = pl->anim * 2.0f, amp = clampf(pl->dizzy_t / 40.0f, 0, 1);
        o[P_HEAD].x += cosf(a) * 15 * amp;  o[P_HEAD].y += (sinf(a) * 5 + 4) * amp;
        o[P_CHEST].x += cosf(a - 0.9f) * 9 * amp;
        o[P_HIP].x += cosf(a - 1.8f) * 6 * amp;
        o[P_HAND_L].x -= 9 * amp;  o[P_HAND_R].x += 9 * amp;
    }

    if (pl->duck && pl->grounded) {                 /* squat under the bullets */
        set(&o[P_HIP],   x - d * 8, y - 22);
        set(&o[P_CHEST], x + d * 6, y - 37);
        set(&o[P_HEAD],  x + d * 22, y - 45);
        set(&o[P_FOOT_L], x + d * 14, y);
        set(&o[P_FOOT_R], x - d * 24, y);
        set(&o[P_HAND_L], o[P_CHEST].x + d * 34, o[P_CHEST].y + 22);
        set(&o[P_HAND_R], o[P_CHEST].x - d * 30, o[P_CHEST].y + 24);
    } else if (pl->duck) {                          /* knees up over the danger */
        set(&o[P_HIP],   x - d * 4, y - 64);
        set(&o[P_CHEST], x + d * 2, y - 90);
        set(&o[P_HEAD],  x + d * 8, y - 106);
        set(&o[P_FOOT_L], x + d * 6,  y - 60);
        set(&o[P_FOOT_R], x - d * 8,  y - 54);
        set(&o[P_HAND_L], x + d * 24, y - 70);
        set(&o[P_HAND_R], x + d * 12, y - 66);
    }

    if (pl->duck || (pl->grounded && (pl->cheer || pl->skid_t || pl->teeter))) {
        bend(&o[P_HIP], &o[P_FOOT_L], &o[P_KNEE_L], 27, d);
        bend(&o[P_HIP], &o[P_FOOT_R], &o[P_KNEE_R], 27, d);
        bend(&o[P_CHEST], &o[P_HAND_L], &o[P_ELBOW_L], 22, -d);
        bend(&o[P_CHEST], &o[P_HAND_R], &o[P_ELBOW_R], 22, -d);
    }

    if (pl->flip_t > 0 && !pl->grounded) {          /* somersault off a wall */
        float a = (1.0f - (float)pl->flip_t / FLIP_LEN) * 6.2832f * d;
        float ca = cosf(a), sa = sinf(a), cx = x, cy = y - 55;
        for (k = 0; k < NPOINTS; k++) {
            float px = (o[k].x - cx) * 0.85f, py = (o[k].y - cy) * 0.85f;
            set(&o[k], cx + px * ca - py * sa, cy + px * sa + py * ca);
        }
    }

    if (!pl->duck && pl->flip_t == 0) {             /* off balance */
        static const int up[] = { P_HEAD, P_CHEST, P_ELBOW_L, P_HAND_L, P_ELBOW_R, P_HAND_R };
        float ca = cosf(pl->sway), sa = sinf(pl->sway);
        for (k = 0; k < 6; k++) {
            float px = o[up[k]].x - o[P_HIP].x, py = o[up[k]].y - o[P_HIP].y;
            set(&o[up[k]], o[P_HIP].x + px * ca - py * sa, o[P_HIP].y + px * sa + py * ca);
        }
        /* and the arms fly up to catch it */
        for (k = 2; k < 6; k++)
            o[up[k]].y -= fminf(fabsf(pl->sway_v) * (k & 1 ? 190.0f : 90.0f), k & 1 ? 26.0f : 12.0f);
    }

    if (pl->weapon != W_NONE) {
        set(&o[P_ELBOW_R], o[P_CHEST].x + pl->ax * 21, o[P_CHEST].y + pl->ay * 21 + 3);
        set(&o[P_HAND_R],  o[P_CHEST].x + pl->ax * 42, o[P_CHEST].y + pl->ay * 42);
    } else if (pl->punch_t > 0) {                   /* a straight arm, thrown */
        int t = PUNCH_LEN - pl->punch_t;
        float ext = t < 7 ? -0.55f * t / 7.0f :
                    t < 12 ? -0.55f + 1.55f * (t - 6) / 6.0f :
                    t < 17 ? 1.0f : (PUNCH_LEN - t) / (float)(PUNCH_LEN - 16);
        int elbow = pl->arm ? P_ELBOW_L : P_ELBOW_R;
        int hand  = pl->arm ? P_HAND_L  : P_HAND_R;
        for (k = P_HEAD; k <= P_CHEST; k++) o[k].x += pl->ax * 4 * ext;
        set(&o[elbow], o[P_CHEST].x + pl->ax * 22 * ext, o[P_CHEST].y + pl->ay * 22 * ext + 3);
        set(&o[hand],  o[P_CHEST].x + pl->ax * (14 + 30 * ext), o[P_CHEST].y + pl->ay * (14 + 30 * ext));
    }
    if (pl->dash_t > 0) {                           /* flying kick */
        set(&o[P_KNEE_R], o[P_HIP].x + pl->ax * 24, o[P_HIP].y + pl->ay * 24);
        set(&o[P_FOOT_R], o[P_HIP].x + pl->ax * 48, o[P_HIP].y + pl->ay * 48);
        set(&o[P_HEAD], o[P_HEAD].x - pl->ax * 14, o[P_HEAD].y + 8);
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

static void hold_back(Player *pl, float limit)
{
    static const int up[] = { P_HEAD, P_CHEST, P_ELBOW_L, P_HAND_L, P_ELBOW_R, P_HAND_R };
    float dx = pl->p[P_CHEST].x - pl->p[P_HIP].x, dy = pl->p[P_CHEST].y - pl->p[P_HIP].y;
    float a = atan2f(dx, -dy), turn, c, sn;
    int k, n;
    if (a > limit) turn = limit - a;
    else if (a < -limit) turn = -limit - a;
    else return;
    c = cosf(turn); sn = sinf(turn);
    for (k = 0; k < 6; k++)
        for (n = 0; n < 2; n++) {
            Vec *v = n ? &pl->old[up[k]] : &pl->p[up[k]];
            float px = v->x - pl->p[P_HIP].x, py = v->y - pl->p[P_HIP].y;
            set(v, pl->p[P_HIP].x + px * c - py * sn, pl->p[P_HIP].y + px * sn + py * c);
        }
}

/* Standing bodies are still physical: joints chase the pose and overshoot. */
static void animate_body(Player *pl, float root_dx, float root_dy)
{
    Vec pose[NPOINTS];
    float strength = 1.0f;
    int i;

    {   /* starting, stopping and turning all throw the balance */
        float push = clampf(pl->vx - pl->last_vx, -6, 6);
        pl->last_vx = pl->vx;
        pl->sway_v += -push * 0.030f - pl->sway * 0.030f;
        pl->sway_v *= 0.93f;
        pl->sway = clampf(pl->sway + pl->sway_v, -0.45f, 0.45f);
    }
    game_pose(pl, pose);
    if (pl->getup_t > 0)
        strength = 0.35f + 0.65f * (1.0f - pl->getup_t / (float)GETUP_LEN);

    for (i = 0; i < NPOINTS; i++) {
        float vx, vy, k = MUSCLE[i] * strength;
        int punching = pl->punch_t > 0 &&
            (pl->arm ? (i == P_HAND_L || i == P_ELBOW_L) : (i == P_HAND_R || i == P_ELBOW_R));
        int aiming = pl->weapon != W_NONE && (i == P_HAND_R || i == P_ELBOW_R);
        if (punching || aiming) k = 0.70f;

        /* legs go with the fighter; head and arms trail and whip after */
        float carry = i >= P_KNEE_L || i == P_HIP ? 0.97f :
                      i == P_CHEST ? 0.93f : i == P_HEAD ? 0.90f : 0.90f;
        if (pl->flip_t > 0) { carry = 1.0f; k = 0.85f; }
        pl->p[i].x += root_dx * carry;   pl->p[i].y += root_dy * carry;
        pl->old[i].x += root_dx * carry; pl->old[i].y += root_dy * carry;

        float damp = i >= P_KNEE_L ? 0.48f : i <= P_HIP ? 0.78f : 0.82f;
        vx = (pl->p[i].x - pl->old[i].x) * damp;
        vy = (pl->p[i].y - pl->old[i].y) * damp;
        pl->old[i] = pl->p[i];
        pl->p[i].x += vx + (pose[i].x - pl->p[i].x) * k;
        pl->p[i].y += vy + (pose[i].y - pl->p[i].y) * k;
    }
    keep_bones(pl, 0.7f);
    keep_bones(pl, 0.7f);
    {
        float up = pl->getup_t / (float)GETUP_LEN;
        if (!pl->duck && pl->flip_t == 0)        /* a squat or somersault may */
            hold_back(pl, 0.45f + 0.90f * up * up);
    }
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
    pl->ice_t = 0;
    pl->rag_t = 0;
    pl->flip_t = 0;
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

static void damage(Game *g, int victim, int dmg, float ix, float iy);
static int solid_at(const Game *g, float x, float y);

static void freeze_player(Game *g, int victim, int dmg, float vx)
{
    Player *p = &g->pl[victim];
    int i;
    if (p->dead) return;
    if (p->hp <= dmg) { damage(g, victim, dmg, vx * 0.4f, -5); return; }
    p->hp -= dmg;
    if (p->ragdoll) {
        p->x = p->p[P_HIP].x;
        p->y = fminf(p->p[P_HIP].y + 45, game_floor_below(g, p->x, p->p[P_HIP].y - 20));
    }
    lose_weapon(g, p, vx * 0.1f);
    p->ragdoll = p->punch_t = p->dash_t = p->flip_t = p->getup_t = 0;
    p->ice_t = ICE_TIME;
    p->vx = vx * 0.25f;
    p->vy = -3;
    p->grounded = 0;
    game_pose(p, p->p);
    for (i = 0; i < NPOINTS; i++) p->old[i] = p->p[i];
    for (i = 0; i < SCARF; i++) p->scarf[i] = p->scarf_old[i] = p->p[P_CHEST];
    emit(g, FX_SQUARE, p->x, p->y - 60, 0x00C8F0FFu, 16, 8.0f, 6.0f, 34);
    ring(g, p->x, p->y - 60, 80, 0x0090E0FFu);
    g->sfx |= SFX_ZAP;
}

/* A block of ice: falls, slides, bounces off walls, and cannot do a thing. */
static void update_frozen(Game *g, Player *p)
{
    float ox = p->x, oy = p->y, side = p->vx < 0 ? -30.0f : 30.0f, floor;
    int i;

    p->vy = fminf(p->vy + 0.55f, 18.0f);
    if (solid_at(g, p->x + p->vx + side, p->y - 40)) p->vx *= -0.7f;
    else p->x += p->vx;
    floor = game_floor_below(g, p->x, p->y - STEP_UP - 2);
    p->y += p->vy;
    p->grounded = p->vy >= 0 && floor < KILL_Y && p->y >= floor;
    if (p->grounded) { p->y = floor; p->vy = 0; p->vx *= 0.985f; }
    for (i = 0; i < NPOINTS; i++) {
        p->p[i].x += p->x - ox; p->p[i].y += p->y - oy;
        p->old[i] = p->p[i];
    }
    for (i = 0; i < SCARF; i++) {
        p->scarf[i].x += p->x - ox; p->scarf[i].y += p->y - oy;
        p->scarf_old[i] = p->scarf[i];
    }
    if (--p->ice_t <= 0) {
        emit(g, FX_SQUARE, p->x, p->y - 60, 0x00C8F0FFu, 24, 9.0f, 8.0f, 50);
        g->sfx |= SFX_SMASH;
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
    pl->getup_t = GETUP_LEN;                /* muscles come back gradually */
    pl->sway = pl->vx < 0 ? 0.3f : -0.3f;   /* up on wobbly legs */
    pl->sway_v = 0;
    pl->dizzy_t = 80;                       /* and the head is still spinning */
}

/* ------------------------------------------------------------ wall jumps */

/* Is there a side of something right beside the fighter? -1 left, 1 right. */
int game_wall_beside(const Game *g, const Player *pl)
{
    const float reach = HALF_W + 8;
    int i;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp <= 0 || pl->y <= b->y + (b->terrain ? STEP_UP + 2 : 2) ||
            pl->y - BODY_H >= b->y + b->h)
            continue;
        if (fabsf(pl->x - b->x) <= reach) return 1;
        if (fabsf(pl->x - (b->x + b->w)) <= reach) return -1;
    }
    for (i = 0; i < MAX_LOOSE; i++) {               /* tumbling crates too */
        const Loose *k = &g->loose[i];
        float dx = k->x - pl->x;
        if (!k->live || pl->y <= k->y - CRATE / 2 + 2 || pl->y - BODY_H >= k->y + CRATE / 2)
            continue;
        if (fabsf(dx) <= CRATE / 2 + reach) return dx > 0 ? 1 : -1;
    }
    return 0;
}

/* --------------------------------------------------------------- control */

static void update_walking(Game *g, Player *pl, const Input *in)
{
    float prev_y, fall, ox = pl->x, oy = pl->y;
    float len = sqrtf(in->ax * in->ax + in->ay * in->ay);
    int i;

    int was_grounded = pl->grounded;

    pl->duck = in->down;
    pl->anim += 0.09f;
    if (pl->land_t > 0) pl->land_t--;
    if (pl->getup_t > 0) pl->getup_t--;
    if (pl->dash_cd > 0) pl->dash_cd--;
    if (pl->wall_cd > 0) pl->wall_cd--;
    if (pl->flip_t > 0) pl->flip_t = pl->grounded ? 0 : pl->flip_t - 1;
    if (pl->skid_t > 0) pl->skid_t--;
    if (pl->dizzy_t > 0) pl->dizzy_t--;
    if (pl->grounded && in->move * pl->vx < -1 && fabsf(pl->vx) > 4.5f && !pl->skid_t) {
        pl->skid_t = 20;                        /* whoa, wrong way! */
        puffs(g, pl->x + pl->vx * 2, pl->y, 5, 2.0f, pl->vx * 0.4f, 9.0f);
    }

    /* ride whatever we are standing on */
    if (pl->grounded && pl->on_block >= 0) {
        const Block *b = &g->block[pl->on_block];
        if (b->hp > 0) { pl->x += b->dx + b->belt; pl->y += b->dy; }
    }

    /* momentum: quick on the ground, floaty in the air */
    if (pl->grounded)
        pl->vx += (in->move * (pl->duck ? RUN_SPEED * 0.3f :
                               pl->dizzy_t ? RUN_SPEED * 0.55f : RUN_SPEED) - pl->vx) *
                  (pl->duck && fabsf(pl->vx) > 4 ? 0.04f :
                   g->stage == STAGE_ICE ? 0.06f : 0.17f) * (1.0f - 0.85f * pl->recoil);    /* heavy, slides */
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

    pl->recoil *= 0.93f;
    pl->climb *= 0.90f;
    if (pl->climb > 0.002f) {               /* lean on the stick to hold it down */
        float a = pl->ax < 0 ? pl->climb : -pl->climb, ca = cosf(a), sa = sinf(a);
        float ax = pl->ax * ca - pl->ay * sa;
        pl->ay = pl->ax * sa + pl->ay * ca;
        pl->ax = ax;
    }

    if (pl->grounded) { pl->coyote = 6; pl->air_punched = 0; }
    else if (pl->coyote > 0) pl->coyote--;

    if (in->jump && !pl->prev_jump && pl->coyote > 0) {
        pl->vy = -JUMP_SPEED;
        pl->coyote = 0;
        pl->grounded = 0;
        pl->jumps++;
        puffs(g, pl->x, pl->y, 6, 3.5f, -pl->vx * 0.2f, 9.0f);
        streaks(g, pl->x, pl->y - 10, 0x00C8D4F0u, 3, 0, 7.0f);
        g->sfx |= SFX_JUMP;
    } else if (in->jump && !pl->prev_jump && !pl->grounded && pl->wall_cd == 0) {
        int side = game_wall_beside(g, pl);         /* kick off it, again and again */
        if (side) {
            pl->vy = -JUMP_SPEED;
            pl->wall_cd = 8;
            pl->flip_t = FLIP_LEN;
            pl->jumps++;
            puffs(g, pl->x + side * HALF_W, pl->y - 20, 6, 1.5f, -side * 2.5f, 10.0f);
            streaks(g, pl->x, pl->y - 40, pl->color, 6, -side * 9.0f, 5.0f);
            emit(g, FX_STAR, pl->x + side * HALF_W, pl->y - 30, 0x00FFFFFFu, 2, 4.0f, 8.0f, 18);
            ring(g, pl->x + side * HALF_W, pl->y - 30, 30, 0x00A8C0FFu);
            g->sfx |= SFX_JUMP;
        }
    }
    if (!in->jump && pl->prev_jump && pl->vy < -6)
        pl->vy *= 0.6f;                     /* short tap, short hop */

    if (in->attack && !pl->prev_attack && pl->punch_t <= 3 && pl->weapon == W_NONE) {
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
        streaks(g, pl->x, pl->y - 40, pl->color, 12, -pl->ax * 9.0f, -pl->ay * 9.0f);
        ring(g, pl->x, pl->y - 40, 36, pl->color);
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
        Block *b = &g->block[i];
        if (b->hp <= 0 || b->oneway) continue;
        if (pl->x + HALF_W > b->x && pl->x - HALF_W < b->x + b->w &&
            pl->y > b->y && pl->y - BODY_H < b->y + b->h) {
            if (pl->y - b->y <= STEP_UP && !b->crate && pl->vy >= 0) {
                pl->y = b->y;                       /* up the slope */
                continue;
            }
            if (b->crate && fabsf(pl->vx) > 1.0f &&
                push_crate(g, b, clampf(pl->vx, -3.5f, 3.5f), 0)) {
                pl->x = pl->vx > 0 ? b->x - HALF_W : b->x + b->w + HALF_W;
                continue;
            }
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
            if (pl->vy >= 0 && prev_y <= b->y + fabsf(b->dy) + 0.5f && pl->y >= b->y &&
                (ob < 0 || b->y <= g->block[ob].y)) {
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
        /* stay glued to the ground going downhill */
        if (ob < 0 && was_grounded && pl->vy >= 0) {
            for (i = 0; i < g->nblocks; i++) {
                const Block *b = &g->block[i];
                if (b->hp > 0 && b->terrain && pl->x + HALF_W > b->x &&
                    pl->x - HALF_W < b->x + b->w && b->y >= pl->y - 1 &&
                    b->y - pl->y <= STEP_UP && (ob < 0 || b->y < g->block[ob].y))
                    ob = i;
            }
            if (ob >= 0) {
                pl->y = g->block[ob].y;
                pl->vy = 0;
                pl->grounded = 1;
            }
        }
        pl->on_block = ob;
        pl->on_crate = -1;
    }
    if (pl->grounded && g->stage == STAGE_SHIP)
        pl->vx += g->tilt * 2.4f;           /* sliding down the wet deck */
    if (pl->grounded && pl->on_block >= 0 && g->block[pl->on_block].bounce) {
        pl->vy = -22.0f;                    /* boing */
        pl->grounded = 0;
        pl->coyote = 0;
        g->block[pl->on_block].flash = 8;
        g->sfx |= SFX_JUMP;
    }
    if (pl->grounded && !was_grounded && fall > 5) {
        pl->land_t = fall > 14 ? 9 : 6;
        pl->sway_v += (pl->vx < -0.5f ? -1.0f : pl->vx > 0.5f ? 1.0f : (float)pl->dir) *
                      fminf(fall, 20.0f) * 0.0065f;   /* pitch forward on touchdown */
    }

    if (pl->grounded && (fabsf(pl->vx) > 5.0f || pl->skid_t > 8) && g->frame % 7 == 0)
        puffs(g, pl->x - pl->dir * 10, pl->y, 1, 0.8f, -pl->vx * 0.15f, 7.0f);
    {   /* toes over the edge: windmill! */
        int was = pl->teeter;
        pl->teeter = 0;
        if (pl->grounded && fabsf(pl->vx) < 1.2f && !pl->duck && pl->weapon == W_NONE) {
            if (game_floor_below(g, pl->x + 24, pl->y - 20) > pl->y + 90) pl->teeter = 1;
            else if (game_floor_below(g, pl->x - 24, pl->y - 20) > pl->y + 90) pl->teeter = -1;
        }
        if (pl->teeter && !was) g->sfx |= SFX_JUMP;
    }
    if (pl->grounded && fabsf(pl->vx) > 0.3f)      /* feet keep pace with the floor */
        pl->walk += fminf(0.34f, fabsf(pl->vx) * 3.14159f / (108.0f * PS * sinf(stride_of(fabsf(pl->vx)))));
    else if (pl->grounded) pl->walk = 0;

    animate_body(pl, pl->x - ox, pl->y - oy);

    if (pl->grounded && fall > 6) {
        puffs(g, pl->x, pl->y, 4 + (int)(fall * 0.5f), fall * 0.4f, 0, 7.0f + fall * 0.4f);
        if (fall > 13) {
            ring(g, pl->x, pl->y, 20 + fall * 3, 0x00C9D6E8u);
            emit(g, FX_SQUARE, pl->x, pl->y - 4,
                 g->stage == STAGE_ICE ? 0x00B8E8F8u : 0x00807468u, 7, 7.0f, 6.0f, 34);
            if (g->shake < 5) g->shake = 5;
        }
        for (i = P_HEAD; i <= P_HAND_R; i++)
            pl->old[i].y -= fall * 0.3f;    /* the upper body squashes down */
    }
    if (pl->grounded && fall > HARD_FALL)
        knock_down(pl, 0, -3);
    else if (pl->grounded && fall > 15 && fabsf(pl->vx) > 4.5f)
        knock_down(pl, pl->vx * 0.7f, -4);      /* came in too hot: a tumble */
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

static void freeze_player(Game *g, int victim, int dmg, float vx);

static void damage(Game *g, int victim, int dmg, float ix, float iy)
{
    Player *b = &g->pl[victim];
    if (b->dead) {                      /* bodies still get thrown around */
        shove_body(b, ix * 0.5f, iy * 0.5f);
        return;
    }
    if (b->ice_t > 0) {                 /* a hit sends the ice block sliding */
        if (b->hp > dmg) {
            b->hp -= dmg;
            b->hurt_t = 7;
            b->vx = clampf(b->vx + ix * 0.8f, -18, 18);
            b->vy += iy * 0.25f;
            g->sfx |= SFX_PUNCH;
            return;
        }
        b->ice_t = 0;
    }
    b->hp -= dmg;
    b->hurt_t = 7;
    b->dash_t = 0;
    g->sfx |= SFX_PUNCH;
    lose_weapon(g, b, ix * 0.4f);
    if (!b->ragdoll)
        knock_down(b, ix, iy);
    else
        shove_body(b, ix * 0.7f, iy * 0.7f);
    if (b->hp <= 0) {
        b->hp = 0;
        b->dead = 1;
        g->ko_x = b->p[P_CHEST].x; g->ko_y = b->p[P_CHEST].y;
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
static void shove_loose(Game *g, float x, float y, float r, float vx, float vy);
static int push_crate(Game *g, Block *b, float dx, int depth);
static void knock_crate(Game *g, int i, float vx, float vy, int dmg);
static void melee(Game *g, int who);
static void hurt_snake(Game *g, Snake *s, int dmg);
static void hurt_dragon(Game *g, int dmg);
static int body_hit(const Player *pl, float x, float y, float r);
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
        int punching = a->punch_t > 0 && t >= 8 && t <= 16;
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
    emit(g, FX_GLOW, x, y, 0x00FF8A20u, 26, 9.0f, 4.5f, 60);
    emit(g, FX_STREAK, x, y, 0x00FFE0A0u, 18, 24.0f, 3.0f, 12);
    ring(g, x, y, 190, 0x00FF9A40u);
    ring(g, x, y, 110, 0x00FFE8C0u);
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
        if (b->terrain && dx * dx + dy * dy < 100 * 100) {      /* crater */
            float deep = 46.0f * (1.0f - sqrtf(dx * dx + dy * dy) / 100.0f);
            b->y = fminf(b->y + deep, b->hy + 90);
            b->slope *= 0.4f;
            emit(g, FX_SQUARE, b->x + b->w / 2, b->y, 0x00B08850u, 2, 9.0f, 7.0f, 50);
        }
        if (b->crate && b->hp > 0) {                /* crates go flying */
            float cx = b->x + b->w / 2 - x, cy = b->y + b->h / 2 - y;
            float d = sqrtf(cx * cx + cy * cy) + 0.01f, f = 1.25f - d / 320.0f;
            if (d < 75)
                hurt_block(g, b, 999);
            else if (d < 320)
                knock_crate(g, k, cx / d * 19 * f + (game_rand(g, 9) - 4),
                            cy / d * 12 * f - 16 * f - game_rand(g, 5), d < 130 ? 30 : 8);
        }
    }
    for (k = 0; k < MAX_LOOSE; k++) {               /* and those already loose */
        Loose *c = &g->loose[k];
        float cx = c->x - x, cy = c->y - y, d = sqrtf(cx * cx + cy * cy) + 0.01f;
        if (!c->live || d > 260 || c->ice) continue;
        c->vx += cx / d * 12 * (1.0f - d / 260);
        c->vy += cy / d * 8 * (1.0f - d / 260) - 8 * (1.0f - d / 260);
        c->av += (game_rand(g, 21) - 10) * 0.025f;
        if (c->tnt && d < 150) { c->live = 0; add_fuse(g, c->x, c->y, 6); }
        else if (d < 70) { c->live = 0; shatter(g, c->x - CRATE / 2, c->y - CRATE / 2, CRATE, CRATE); }
    }
}

static void shove_loose(Game *g, float x, float y, float r, float vx, float vy)
{
    int i;
    for (i = 0; i < MAX_LOOSE; i++) {
        Loose *c = &g->loose[i];
        if (!c->live || fabsf(c->x - x) > r || fabsf(c->y - y) > r) continue;
        c->vx += vx; c->vy += vy;
        c->av += vx * 0.01f;
        if (c->tnt) { c->live = 0; add_fuse(g, c->x, c->y, 2); }
    }
}

/* The laser rifle: everything on the line, all at once. */
static void laser_shot(Game *g, int who, float x, float y)
{
    Player *a = &g->pl[who];
    float ox = x, oy = y;
    int hit[NPLAYERS] = { 0 }, step, i, k;

    for (step = 0; step < 200; step++) {
        x += a->ax * 9; y += a->ay * 9;
        for (i = 0; i < NPLAYERS; i++)
            if (i != who && !hit[i] && !g->pl[i].out && body_hit(&g->pl[i], x, y, 6)) {
                hit[i] = 1;
                impact(g, x, y, g->pl[i].color);
                damage(g, i, 65, a->ax * 20, a->ay * 16 - 6);
            }
        for (k = 0; k < g->nsnakes; k++)
            if (g->snake[k].hp > 0 && fabsf(g->snake[k].x - x) < 24 &&
                fabsf(g->snake[k].y - 12 - y) < 24)
                hurt_snake(g, &g->snake[k], 12);
        for (k = 0; k < g->nblocks; k++) {
            Block *b = &g->block[k];
            if (b->hp > 0 && x > b->x && x < b->x + b->w && y > b->y && y < b->y + b->h) {
                hurt_block(g, b, 80);
                break;
            }
        }
        if (k < g->nblocks) break;
    }
    g->beam.x0 = ox; g->beam.y0 = oy; g->beam.x1 = x; g->beam.y1 = y;
    g->beam.t = 12;
    emit(g, FX_SPARK, x, y, 0x0060F0FFu, 16, 10.0f, 3.0f, 18);
}

static float kick_shake(int weapon)
{
    return weapon == W_CANNON || weapon == W_DRAGON ? 16.0f : weapon == W_SWARM || weapon == W_CLUSTER ? 11.0f :
           weapon == W_SHOTGUN || weapon == W_SNIPER ? 11.0f :
           weapon == W_ROCKET || weapon == W_LASER ? 9.0f :
           weapon == W_SMG || weapon == W_MINIGUN ? 3.0f : 5.0f;
}

static void fire(Game *g, int who)
{
    Player *pl = &g->pl[who];
    int w = pl->weapon;
    int rocket = w == W_ROCKET || w == W_CLUSTER || w == W_CANNON || w == W_DRAGON;
    int shots = w == W_SHOTGUN ? 6 : w == W_SWARM ? 11 : w == W_CLUSTER ? 3 : w == W_FLAMER ? 4 : 1;
    int i, k;
    float h = (pl->duck && pl->grounded ? 42.0f : 80.0f) * PS;
    float sx = pl->x + pl->ax * 30 * PS, sy = pl->y - h + pl->ay * 30 * PS;
    float mx = pl->x + pl->ax * 62 * PS, my = pl->y - h - 2 + pl->ay * 62 * PS;
    float speed = w == W_CANNON ? 17.0f : rocket ? 13.0f : w == W_FLAMER ? 12.0f :
                  w == W_RIFLE ? 38.0f : w == W_PLASMA ? 20.0f : w == W_GRENADE || w == W_HOLE ? 14.0f :
                  w == W_SNAKE || w == W_BIGSNAKE ? 12.0f : w == W_SNIPER ? 46.0f :
                  w == W_BOUNCE ? 17.0f : 26.0f;

    if (w == W_SWORD || w == W_SPEAR || w == W_HAMMER || w == W_STICK) { melee(g, who); return; }

    if (w == W_LASER) laser_shot(g, who, sx, sy);
    for (k = 0; k < shots && w != W_LASER; k++) {
        float spread = w == W_SHOTGUN ? (k - 2.5f) * 1.7f :
                       w == W_SWARM ? (k - 5) * 1.5f :
                       w == W_CLUSTER ? k * (pl->ax < 0 ? 2.4f : -2.4f) :  /* fan upwards */
                       w == W_FLAMER ? (game_rand(g, 21) - 10) * 0.28f :
                       w == W_M4 ? (game_rand(g, 11) - 5) * 0.16f :
                       w == W_SNIPER || w == W_RIFLE ? 0 :
                       (game_rand(g, 11) - 5) * (w == W_SMG ? 0.3f : w == W_MINIGUN ? 0.42f : 0.12f);
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0) continue;
            b->x = sx; b->y = sy;
            if (w == W_FLAMER) {    /* one unbroken tongue of fire */
                b->x += pl->ax * (30.0f + k * 9);
                b->y += pl->ay * (30.0f + k * 9);
            }
            b->vx = pl->ax * speed - pl->ay * spread;
            b->vy = pl->ay * speed + pl->ax * spread;
            b->life = w == W_SHOTGUN ? 16 : w == W_SWARM ? 24 : w == W_FLAMER ? 18 :
                      w == W_BOUNCE ? 150 : 70;
            b->dmg = w == W_SHOTGUN ? 13 : w == W_SWARM ? 9 : w == W_FLAMER ? 1 :
                     w == W_REVOLVER ? 42 : w == W_M4 ? 9 : w == W_RIFLE ? 58 : w == W_PLASMA ? 8 : w == W_SMG ? 9 : w == W_PISTOL ? 27 :
                     w == W_MINIGUN ? 7 : w == W_SNIPER ? 85 : w == W_BOUNCE ? 24 : 0;
            b->kind = w == W_PLASMA ? B_ICE : rocket ? B_ROCKET : w == W_GRENADE ? B_GRENADE :
                      w == W_SNAKE ? B_SNAKE : w == W_HOLE ? B_HOLE :
                      w == W_BOUNCE ? B_BOUNCE : w == W_BIGSNAKE ? B_BIGSNAKE :
                      w == W_FLAMER ? B_FLAME : B_LEAD;
            if (IS_LOB(b->kind)) b->vy -= 4.0f;
            b->owner = who;
            break;
        }
    }
    if (w == W_PISTOL || w == W_SMG || w == W_MINIGUN || w == W_SHOTGUN || w == W_SNIPER ||
        w == W_REVOLVER || w == W_M4 || w == W_RIFLE || w == W_CANNON || w == W_SWARM)
        pl->flash_t = w == W_SNIPER ? 7 : 4;
    if (w != W_FLAMER)
        emit(g, FX_SPARK, mx, my, w == W_PLASMA ? 0x0080F0FFu : 0x00FFB830u,
             w == W_MINIGUN || w == W_SMG || w == W_M4 ? 2 : 5, 12.0f, 2.5f, 10);
    if (rocket || w == W_GRENADE || w == W_SNIPER || w == W_SHOTGUN)
        emit(g, FX_SMOKE, mx, my, 0x008890A8u, rocket ? 6 : 3, 2.0f, 11.0f, 30);
    emit(g, FX_SQUARE, pl->x, pl->y - 80, 0x00D9A441u, 1, 5.0f, 3.0f, 40);  /* casing */
    g->sfx |= w == W_REVOLVER || w == W_RIFLE ? SFX_SNIPER : w == W_M4 || w == W_SMG || w == W_MINIGUN ? SFX_RIFLE :
              w == W_SWARM ? SFX_SHOTGUN : w == W_PLASMA ? SFX_LASER : w == W_FLAMER ? SFX_HISS :
              w == W_SHOTGUN || rocket ? SFX_SHOTGUN :
              w == W_PISTOL ? SFX_SMG : w == W_SNIPER ? SFX_SNIPER :
              w == W_LASER || w == W_BOUNCE ? SFX_LASER :
              w == W_SNAKE || w == W_BIGSNAKE ? SFX_HISS : SFX_SHOT;
    {   /* recoil you can ride: shoot downward to fly */
        float kick = w == W_CANNON ? 24.0f : w == W_SWARM ? 17.0f : w == W_CLUSTER ? 15.0f :
                     w == W_REVOLVER ? 8.0f : w == W_RIFLE ? 9.0f : w == W_M4 ? 2.3f :
                     w == W_FLAMER ? 0.8f : w == W_PLASMA ? 2.6f : w == W_SHOTGUN ? 13.0f : rocket ? 9.0f : w == W_SMG ? 1.8f :
                     w == W_PISTOL ? 4.0f : w == W_SNIPER ? 12.0f : w == W_MINIGUN ? 1.4f :
                     w == W_LASER ? 7.0f : 1.0f;
        pl->vx -= pl->ax * kick;
        pl->vy -= pl->ay * kick + (kick > 5 ? 2.0f : 0.0f);
        {   /* the heavy ones fight back: feet leave the floor, the barrel climbs */
            float heat = w == W_MINIGUN ? 0.16f : w == W_SMG || w == W_M4 ? 0.10f :
                         w == W_FLAMER || w == W_PLASMA ? 0.06f : kick * 0.05f;
            pl->recoil = fminf(1.0f, pl->recoil + heat);
            pl->climb = fminf(0.55f, pl->climb + (w == W_MINIGUN ? 0.045f :
                              w == W_SMG || w == W_M4 ? 0.030f : kick * 0.012f));
            if (w == W_MINIGUN && pl->recoil > 0.6f) {          /* and up you go */
                pl->vy -= 3.2f * pl->recoil;
                pl->grounded = 0;
            }
            if (pl->vy < -2.5f) pl->grounded = 0;
            pl->sway_v -= pl->ax * kick * 0.008f;
        }
        pl->old[P_HAND_R].x += pl->ax * kick;
        pl->old[P_HAND_R].y += pl->ay * kick + 6;
        pl->old[P_CHEST].x += pl->ax * kick * 0.7f;
        pl->old[P_HEAD].x += pl->ax * kick * 0.7f;
    }
    pl->cooldown = w == W_DRAGON ? 16 : w == W_CANNON ? 65 : w == W_CLUSTER ? 60 : w == W_SWARM ? 45 :
                   w == W_REVOLVER ? 24 : w == W_M4 ? 6 : w == W_RIFLE ? 40 : w == W_FLAMER ? 3 :
                   w == W_PLASMA ? 32 : w == W_SHOTGUN ? 38 : rocket ? 55 : w == W_SMG ? 5 :
                   w == W_PISTOL ? 14 : w == W_MINIGUN ? 3 : w == W_SNIPER ? 48 :
                   w == W_LASER ? 40 : w == W_BOUNCE ? 16 : 34;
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
        c->ice = 0;
        c->hp = b->hp - dmg;
        c->tnt = b->crate == 2;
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
        c->vy = fminf(c->vy + 0.55f, 20.0f);
        for (j = i + 1; j < MAX_LOOSE; j++) {       /* crate against crate */
            Loose *o = &g->loose[j];
            float dx = o->x - c->x, dy = o->y - c->y, push, t;
            if (!o->live || fabsf(dx) >= CRATE * 0.92f || fabsf(dy) >= CRATE * 0.92f) continue;
            push = (CRATE * 0.92f - fabsf(dx)) * 0.12f * (dx < 0 ? -1.0f : 1.0f);
            c->vx -= push; o->vx += push;
            t = c->vx; c->vx = c->vx * 0.7f + o->vx * 0.3f; o->vx = o->vx * 0.7f + t * 0.3f;
            c->av -= push * 0.004f; o->av += push * 0.004f;
        }
        if (solid_at(g, c->x + c->vx + (c->vx > 0 ? r : -r), c->y)) { c->vx *= -0.55f; c->av = -c->av; }
        else c->x += c->vx;
        prev = c->y;
        c->y += c->vy;
        c->ang += c->av;
        if (c->y > KILL_Y) { c->live = 0; continue; }
        if (c->vy > 6)          /* dropping on a head: crushed */
            for (j = 0; j < NPLAYERS; j++) {
                Player *p = &g->pl[j];
                if (p->dead || c->y > p->p[P_CHEST].y || !body_hit(p, c->x, c->y + r * 0.6f, r - 14))
                    continue;
                impact(g, p->p[P_HEAD].x, p->p[P_HEAD].y, p->color);
                damage(g, j, (int)(c->vy * (c->ice ? 10 : 7)), c->vx, 6);
                c->vy = -3;
            }
        else if (fabsf(c->vx) + fabsf(c->vy) > 10)  /* a flying crate hurts */
            for (j = 0; j < NPLAYERS; j++)
                if (!g->pl[j].dead && !g->pl[j].ragdoll && body_hit(&g->pl[j], c->x, c->y, r - 8)) {
                    damage(g, j, 12, c->vx, c->vy * 0.4f - 4);
                    c->vx *= -0.3f;
                    c->vy *= 0.5f;
                }
        floor = game_floor_below(g, c->x, prev);
        if (c->vy <= 0 || floor >= KILL_Y || c->y + r < floor) continue;
        c->y = floor - r;
        if (c->ice) {
            c->live = 0;
            shatter(g, c->x - r, c->y - r, CRATE, CRATE);
        } else if (c->tnt && c->vy > 11) {
            c->live = 0;
            add_fuse(g, c->x, c->y, 1);
        } else if (c->vy > 13 && game_rand(g, 2) == 0) {   /* smashed to bits */
            c->live = 0;
            shatter(g, c->x - r, c->y - r, CRATE, CRATE);
        } else if (c->vy > 3.5f) {                  /* bounce and roll on */
            if (c->vy > 8) g->sfx |= SFX_SMASH;
            c->vy *= -0.42f;
            c->vx *= 0.78f;
            c->av = c->vx * 0.03f;
        } else {                                    /* at rest: solid again */
            c->live = 0;
            {
                int k;
                put_crate(g, c->x - r, floor - CRATE, c->hp);
                for (k = 0; c->tnt && k < g->nblocks; k++)
                    if (g->block[k].crate && g->block[k].hp > 0 &&
                        g->block[k].x == c->x - r && g->block[k].y == floor - CRATE)
                        g->block[k].crate = 2;
            }
        }
    }
}

/* Sword and spear: hits everything along the blade and knocks bullets down. */
static void melee(Game *g, int who)
{
    Player *a = &g->pl[who];
    int spear = a->weapon == W_SPEAR, maul = a->weapon == W_HAMMER, i, j, k;
    int stick = a->weapon == W_STICK;
    float reach = spear ? 108.0f : stick ? 96.0f : 80.0f, y0 = a->y - 80 * PS;
    int hit[NPLAYERS] = { 0 };

    a->punch_t = PUNCH_LEN;
    a->cooldown = spear ? 30 : maul ? 40 : stick ? 18 : 22;
    g->sfx |= SFX_JUMP;
    if (spear) a->vx += a->ax * 7.0f;
    for (k = 1; k <= 5; k++) {
        float x = a->x + a->ax * reach * k / 5, y = y0 + a->ay * reach * k / 5;
        for (j = 0; j < NPLAYERS; j++)
            if (j != who && !hit[j] && !g->pl[j].dead && body_hit(&g->pl[j], x, y, 10)) {
                hit[j] = 1;
                impact(g, x, y, g->pl[j].color);
                g->freeze = 4;
                if (maul) g->shake = 16;
                damage(g, j, spear ? 42 : maul ? 55 : stick ? 20 : 34,
                       a->ax * (maul ? 30.0f : stick ? 24.0f : 17.0f),
                       a->ay * 14.0f - (maul ? 15.0f : 7.0f));
            }
        for (i = 0; i < g->nblocks; i++) {
            Block *b = &g->block[i];
            if (b->hp > 0 && x > b->x && x < b->x + b->w && y > b->y && y < b->y + b->h) {
                if (b->crate) knock_crate(g, i, a->ax * 13.0f, a->ay * 13.0f - 5.0f, maul ? 80 : 30);
                else if (maul && k == 5) hurt_block(g, b, 90);
            }
        }
        shove_loose(g, x, y, 34, a->ax * 4, a->ay * 4 - 2);
        for (i = 0; i < g->nsnakes && k == 3; i++)
            if (g->snake[i].hp > 0 && fabsf(g->snake[i].x - x) < 40 &&
                fabsf(g->snake[i].y - 14 - y) < 50)
                hurt_snake(g, &g->snake[i], 34);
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
        if (!p->ragdoll) { knock_down(p, 0, -5); }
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
        if (s->fall) {      /* hang, rattle, drop, grow back */
            if (s->t > 0) {
                if (--s->t == 0) s->vy = 0.1f;
            } else if (s->vy > 0) {
                s->vy += 0.6f;
                s->y += s->vy;
                if (s->y + s->h >= game_floor_below(g, s->x + s->w / 2, -180) + 20) {
                    emit(g, FX_SQUARE, s->x + s->w / 2, s->y + s->h - 24, 0x00705C50u, 14, 9.0f, 9.0f, 50);
                    g->shake = 9;
                    g->sfx |= SFX_SMASH;
                    s->y = -430;
                    s->vy = 0;
                }
            } else if (s->y < -300) {
                s->y += 1.4f;
            } else if (g->round_t > 200 && game_rand(g, 620) == 0) {
                s->t = 40;
            }
            deadly = s->vy > 2;
        }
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

    if (g->stage == STAGE_SHIP && g->over_t == 0) {     /* something circles... */
        if (g->shark.on) {
            g->shark.x += g->shark.vx;
            g->shark.vy += 0.42f;
            g->shark.y += g->shark.vy;
            if (g->frame % 3 == 0)
                emit(g, FX_DOT, g->shark.x, g->shark.y, 0x00A8E0F0u, 2, 3.0f, 5.0f, 24);
            for (j = 0; j < NPLAYERS; j++) {
                Player *p = &g->pl[j];
                if (p->dead || !body_hit(p, g->shark.x, g->shark.y, 46)) continue;
                impact(g, p->p[P_HIP].x, p->p[P_HIP].y, p->color);
                damage(g, j, 100, g->shark.vx * 1.5f, -12);
            }
            if (g->shark.y > 520 && g->shark.vy > 0) {
                g->shark.on = 0;
                emit(g, FX_DOT, g->shark.x, 440, 0x00C8F0FFu, 30, 11.0f, 6.0f, 36);
            }
        } else if (g->shark.t > 0) {
            if (--g->shark.t == 0) {
                g->shark.on = 1;
                g->shark.x = g->shark.side * 800.0f;
                g->shark.y = 500;
                g->shark.vx = -g->shark.side * 7.5f;
                g->shark.vy = -16.5f;
                emit(g, FX_DOT, g->shark.x, 440, 0x00C8F0FFu, 30, 11.0f, 6.0f, 36);
                g->sfx |= SFX_SMASH;
            }
        } else if (g->round_t > 200 && g->round_t % 360 == 0) {
            g->shark.t = 90;                        /* the fin is the warning */
            g->shark.side = game_rand(g, 2) ? 1 : -1;
            g->sfx |= SFX_RUMBLE;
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
            g->ball.x = -dir * 1200;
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
    if (fabsf(g->ball.x) > 1210) g->ball.on = 0;
}

/* Grenades bounce until the fuse runs out; snake eggs hatch where they land. */
static void update_lob(Game *g, Bullet *b)
{
    int j;
    b->vy += 0.55f;
    if (solid_at(g, b->x + b->vx, b->y)) b->vx *= -0.6f;
    else b->x += b->vx;
    if (solid_at(g, b->x, b->y + b->vy)) {
        if ((b->kind == B_SNAKE || b->kind == B_BIGSNAKE) && b->vy > 0) {
            Snake *sn = add_snake(g, b->x, game_floor_below(g, b->x, b->y - 2), b->owner,
                                  b->kind == B_BIGSNAKE ? 900 : 420);
            if (sn && b->kind == B_BIGSNAKE) {
                sn->big = 1;
                sn->hp = 110;
                sn->bite = 30;
                g->sfx |= SFX_HISS;
            }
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
        if (IS_LOB(b->kind)) {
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
                if ((j == b->owner && !(b->kind == B_BOUNCE && b->life < 135)) ||
                    !body_hit(&g->pl[j], b->x, b->y, 0))
                    continue;
                hit = 1;
                if (b->kind == B_FLAME) {       /* burns without bowling you over */
                    Player *v = &g->pl[j];
                    if (!v->dead && v->hp > b->dmg) { v->hp -= b->dmg; v->hurt_t = 2; }
                    else if (!v->dead) damage(g, j, b->dmg, b->vx * 0.3f, -5.0f);
                } else if (b->kind == B_ICE) {
                    freeze_player(g, j, b->dmg, b->vx);
                } else if (b->kind != B_ROCKET) {
                    impact(g, b->x, b->y, g->pl[j].color);
                    if (!g->pl[j].dead) g->freeze = 3;
                    damage(g, j, b->dmg, b->vx * 0.45f, b->vy * 0.3f - 5.0f);
                }
            }
            if (!hit && b->owner >= 0 && game_dragon_here(g)) {
                Vec d = game_dragon(g);
                if (fabsf(b->x - d.x) < 90 && fabsf(b->y - d.y) < 52) {
                    hit = 1;
                    if (b->kind != B_ROCKET) hurt_dragon(g, b->dmg);
                    else hurt_dragon(g, 70);
                }
            }
            for (k = 0; k < g->nsnakes && !hit; k++) {
                Snake *sn = &g->snake[k];
                float wide = sn->big ? 60.0f : 24.0f, tall = sn->big ? 62.0f : 24.0f;
                if (sn->hp > 0 && fabsf(b->x - sn->x) < wide &&
                    b->y > sn->y - tall && b->y < sn->y + 4) {
                    hit = 1;
                    hurt_snake(g, sn, b->dmg);
                }
            }
            for (k = 0; k < g->nblocks && !hit; k++) {
                Block *bl = &g->block[k];
                if (bl->hp > 0 && b->x > bl->x && b->x < bl->x + bl->w &&
                    b->y > bl->y && b->y < bl->y + bl->h) {
                    if (b->kind == B_BOUNCE) {          /* ricochet */
                        float bx = b->x - b->vx * 0.25f;
                        if (bx <= bl->x || bx >= bl->x + bl->w) b->vx = -b->vx;
                        else b->vy = -b->vy;
                        b->x += b->vx * 0.25f;
                        b->y += b->vy * 0.25f;
                        if (!bl->crate) hurt_block(g, bl, 8);
                        else knock_crate(g, k, -b->vx * 0.2f, -3, b->dmg);
                        continue;
                    }
                    hit = 1;
                    if (bl->crate && b->kind != B_ROCKET)
                        knock_crate(g, k, b->vx * 0.22f, b->vy * 0.15f - 3.0f, b->dmg);
                    else if (b->kind != B_ROCKET)
                        hurt_block(g, bl, b->dmg);
                }
            }
            for (k = 0; k < MAX_LOOSE && !hit; k++)
                if (g->loose[k].live && fabsf(g->loose[k].x - b->x) < CRATE / 2 &&
                    fabsf(g->loose[k].y - b->y) < CRATE / 2) {
                    hit = 1;
                    shove_loose(g, b->x, b->y, CRATE / 2, b->vx * 0.2f, b->vy * 0.1f - 3);
                }
            if (hit) {
                if (b->kind == B_ROCKET) explode(g, b->x, b->y, b->owner);

                else emit(g, FX_SPARK, b->x, b->y, 0x00FFF3A8u, 6, 8.0f, 2.0f, 10);
                b->life = 0;
            }
        }
    }
}

int game_dragon_here(const Game *g)
{
    int t = g->round_t - g->ev_at;
    return g->ev_at && g->ev == EV_DRAGON && g->drg_hp > 0 && t >= 0 && t < DRAGON_TIME;
}

float game_dragon_face(const Game *g)
{
    return g->round_t - g->ev_at < DRAGON_TIME / 2 ? (float)g->ev_dir : (float)-g->ev_dir;
}

Vec game_dragon(const Game *g)
{
    int t = g->round_t - g->ev_at, half = DRAGON_TIME / 2;
    float along = t < half ? (float)t / half : 2.0f - (float)t / half;
    Vec d;
    d.x = g->ev_dir * (-880.0f + 1760.0f * along);
    d.y = -190.0f + sinf(t * 0.06f) * 34;
    return d;
}

/* It breathes in for most of a second before each blast: time to run. */
static int dragon_phase(const Game *g) { return (g->round_t - g->ev_at) % 120; }
int game_dragon_inhale(const Game *g)
{
    int p = dragon_phase(g);
    return p >= 30 && p < 75;
}

static void hurt_dragon(Game *g, int dmg)
{
    Vec d = game_dragon(g);
    g->drg_hp -= dmg;
    g->drg_hurt = 6;
    emit(g, FX_DOT, d.x, d.y, 0x0047B85Cu, 8, 7.0f, 5.0f, 24);
    g->sfx |= SFX_PUNCH;
    if (g->drg_hp > 0) return;
    emit(g, FX_DOT, d.x, d.y, 0x0047B85Cu, 60, 13.0f, 10.0f, 50);
    emit(g, FX_SMOKE, d.x, d.y, 0x00707870u, 18, 3.0f, 26.0f, 44);
    ring(g, d.x, d.y, 160, 0x00FFD83Du);
    g->shake = 18;
    g->freeze = 8;
    g->sfx |= SFX_BOOM;
    if (g->rule == MODE_SURVIVE || g->rule == MODE_LIGHTS) return;  /* no weapons here */
    for (dmg = 0; dmg < MAX_DROPS - 1; dmg++)       /* make room for the prize */
        if (g->drop[dmg].type == W_NONE) break;
    g->drop[dmg].type = W_NONE;
    add_drop(g, W_DRAGON, AMMO[W_DRAGON], clampf(d.x, -550, 550), d.y, 0, -6);
}

/* Something silly in the middle of a round. */
static void update_event(Game *g)
{
    int t, p;
    if (g->drg_hurt) g->drg_hurt--;
    if (!g->ev_at || g->over_t || g->round_t < g->ev_at) return;
    t = g->round_t - g->ev_at;
    if (t == 0) { g->sfx |= SFX_RUMBLE; g->shake = 10; g->drg_hp = DRAGON_HP; }
    if (g->ev == EV_SNAKES && t < 150 && t % 16 == 0) {
        Snake *s = add_snake(g, (float)(game_rand(g, 1200) - 600), -480, -1, 480);
        if (s) s->vy = 2;
    }
    if (!game_dragon_here(g)) return;
    p = dragon_phase(g);
    if (p == 30) g->sfx |= SFX_HISS;
    if (p >= 75 && p < 115 && t % 3 == 0) {
        Vec d = game_dragon(g);
        float f = game_dragon_face(g);
        int i;
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0) continue;
            b->x = d.x + f * 80; b->y = d.y + 6;
            b->vx = f * 6.0f + (game_rand(g, 7) - 3) * 0.6f;
            b->vy = 12.0f;
            b->life = 34; b->dmg = 3; b->owner = -1; b->kind = B_FLAME;
            break;
        }
        if (t % 12 == 0) g->sfx |= SFX_HISS;
    }
}

/* The mystery box: hit it, it shuffles, and out comes anything from a
   pistol to a cannon. */
static void update_box(Game *g)
{
    int i;
    float floor;
    if (!g->box.state) return;
    floor = game_floor_below(g, g->box.x, g->box.y - 30);
    g->box.vy = fminf(g->box.vy + 0.35f, 8.0f);
    g->box.y += g->box.vy;
    if (g->box.y >= floor && floor < KILL_Y) {
        if (g->box.vy > 4) { g->sfx |= SFX_SMASH; g->shake = 6; }
        g->box.y = floor;
        g->box.vy = 0;
    }
    if (g->box.y > KILL_Y) { g->box.state = 0; return; }
    if (g->box.state == 1) {
        if (g->over_t) return;
        for (i = 0; i < NPLAYERS; i++) {
            const Player *p = &g->pl[i];
            if (p->dead || p->out || p->ragdoll || (p->punch_t <= 0 && p->dash_t <= 0 && p->flash_t <= 0))
                continue;
            if (fabsf(p->x - g->box.x) > 75 || fabsf(p->y - g->box.y) > 70) continue;
            g->box.state = 2;
            g->box.t = 0;
            i = game_rand(g, 100);      /* what is inside is settled now */
            {   /* mostly something mighty, sometimes a humble pistol */
                static const int BIG[5] = { W_CANNON, W_MINIGUN, W_ROCKET, W_SWARM, W_DRAGON };
                g->box.roll = i < 45 ? BIG[game_rand(g, 5)] : i < 65 ? W_PISTOL :
                              W_PISTOL + game_rand(g, W_DRAGON - W_PISTOL);
            }
            g->sfx |= SFX_SMASH;
            break;
        }
    } else {
        if (++g->box.t % 8 == 0 && g->box.t < ROLL_TIME - 20) g->sfx |= SFX_BEEP;
        if (g->box.t >= ROLL_TIME) {
            for (i = 0; i < MAX_DROPS - 1; i++)
                if (g->drop[i].type == W_NONE) break;
            g->drop[i].type = W_NONE;
            add_drop(g, g->box.roll, AMMO[g->box.roll], g->box.x, g->box.y - 70, 0, -6);
            emit(g, FX_SMOKE, g->box.x, g->box.y - 30, 0x00604080u, 14, 3.0f, 18.0f, 34);
            ring(g, g->box.x, g->box.y - 40, 90, 0x00C060FFu);
            g->sfx |= SFX_PICKUP | SFX_ZAP;
            g->box.state = 0;
        }
    }
}

static void update_drops(Game *g)
{
    int i, j, k;

    if (--g->drop_timer <= 0 && g->rule != MODE_SURVIVE && g->rule != MODE_LIGHTS) {
        /* any weapon with any other: strong and weak land together */
        int n = 1 + (game_rand(g, 3) == 0) + (game_rand(g, 10) == 0);
        for (i = 0; i < n; i++) {
            int type = W_PISTOL + game_rand(g, NWEAPONS - 1);
            if (type == W_DRAGON) type = W_ROCKET;    /* prizes are never just lying about */
            if (type == W_HOLE && game_rand(g, 2)) type = W_SWORD;
            if (type == W_BIGSNAKE && game_rand(g, 2)) type = W_PISTOL;
            add_drop(g, type, AMMO[type],
                     (float)(game_rand(g, g->stage == STAGE_PIT ? 700 : 1500) -
                             (g->stage == STAGE_PIT ? 350 : 750)),
                     g->stage == STAGE_CAVE ? -240.0f : -560.0f - game_rand(g, 220), 0, 3);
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
                damage(g, j, d->type == W_SPEAR ? 45 : d->type == W_HAMMER ? 50 :
                       d->type == W_SWORD ? 30 : 15,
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
    if (g->rule == MODE_SURVIVE) return;     /* the hazards are sudden death enough */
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
    emit(g, FX_DOT, s->x, s->y - (s->big ? 34 : 8), 0x009BD24Au, 8, 5.0f, 4.0f, 26);
    if (s->hp <= 0 && s->big) {                 /* a big one goes with a bang */
        emit(g, FX_DOT, s->x, s->y - 30, 0x009BD24Au, 40, 11.0f, 9.0f, 40);
        emit(g, FX_SMOKE, s->x, s->y - 30, 0x00506838u, 14, 3.0f, 24.0f, 40);
        g->shake = 14;
        g->sfx |= SFX_SMASH;
    }
}

static void update_snakes(Game *g)
{
    int i, j;

    if (g->stage == STAGE_RAIN && g->over_t == 0 && g->round_t > 60 &&
        game_rand(g, 75) == 0) {
        Snake *s = add_snake(g, (float)(game_rand(g, 1400) - 700), -520, -1, 600);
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
        floor = game_floor_below(g, s->x, s->y - STEP_UP - 2);
        if (s->y < floor - 1 || s->vy < 0) {        /* falling or pouncing */
            s->vy = fminf(s->vy + 0.4f, 9.0f);
            s->y = s->vy < 0 ? s->y + s->vy : fminf(s->y + s->vy, floor);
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
        if (s->big && prey < 0)                     /* it hunts from anywhere */
            for (j = 0; j < NPLAYERS; j++) {
                const Player *p = &g->pl[j];
                float d = fabsf(p->p[P_HIP].x - s->x);
                if (p->dead || j == s->owner || d > best) continue;
                best = d; prey = j; want = p->p[P_HIP].x > s->x ? 1.0f : -1.0f;
            }
        if (s->big && prey >= 0 && s->vy == 0 && s->bite == 0 &&
            g->pl[prey].y < s->y - 70 && best < 260)
            s->vy = -14.0f;                         /* pounce upwards */
        if (prey >= 0) s->vx += (want * (s->big ? 4.6f : 1.7f) - s->vx) * 0.08f;
        else if (fabsf(s->vx) < 0.5f) s->vx = s->x < 0 ? 1.0f : -1.0f;
        /* turn back at edges and walls */
        if (s->vy == 0 && game_floor_below(g, s->x + s->vx * 12, s->y - STEP_UP - 2) > s->y + 24) {
            if (s->big && prey >= 0 &&
                game_floor_below(g, s->x + want * 170, s->y - 90) < KILL_Y)
                s->vy = -12.0f;                     /* leaps the gap */
            else
                s->vx = -s->vx;
        }
        else
            s->x += s->vx;
        if (g->stage == STAGE_PIT && s->y > 300) s->x = clampf(s->x, -378, 378);
        if (prey >= 0 && best < (s->big ? 52 : 30) && s->bite == 0 &&
            fabsf(g->pl[prey].p[P_FOOT_L].y - s->y) < (s->big ? 90 : 40)) {
            Player *p = &g->pl[prey];
            s->bite = s->big ? 50 : 34;
            if (s->big) {
                g->shake = 10;
                g->sfx |= SFX_HISS;
                damage(g, prey, 30, want * 14, -10);
                continue;
            }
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

static int solid_at(const Game *g, float x, float y);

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
        case FX_PUFF:   p->vx *= 0.86f; p->vy = p->vy * 0.9f - 0.02f; break;
        case FX_STREAK: p->vx *= 0.84f; p->vy *= 0.84f; break;
        case FX_STAR:   p->vy += 0.22f; p->vx *= 0.95f; break;
        case FX_GLOW:   p->vx = p->vx * 0.93f + sinf((g->frame + i) * 0.2f) * 0.12f;
                        p->vy = p->vy * 0.93f - 0.11f; break;
        default: break;
        }
        p->x += p->vx;
        p->y += p->vy;
        if (p->kind == FX_SQUARE && p->vy > 0 && (i + g->frame) % 2 == 0 &&
            solid_at(g, p->x, p->y)) {      /* chips bounce and settle */
            p->y -= p->vy;
            p->vy *= -0.45f;
            p->vx *= 0.7f;
        }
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
        x = clampf(p->x, -900, 900);
        y = clampf(p->y, -420, 460);
        x0 = fminf(x0, x); x1 = fmaxf(x1, x);
        y0 = fminf(y0, y); y1 = fmaxf(y1, y);
    }
    if (g->over_t > 0 && g->over_t < KO_SLOW) {     /* close in on the last blow */
        g->cam.x += (clampf(g->ko_x, -800, 800) - g->cam.x) * 0.16f;
        g->cam.y += (clampf(g->ko_y, -380, 300) - g->cam.y) * 0.16f;
        g->cam.zoom += (1.35f * base - g->cam.zoom) * 0.12f;
        return;
    }
    if (x0 > x1) return;
    if (game_dragon_here(g)) {              /* keep him in the picture */
        Vec d = game_dragon(g);
        float dx = clampf(d.x, -650, 650);
        x0 = fminf(x0, dx); x1 = fmaxf(x1, dx);
        y0 = fminf(y0, d.y - 40);
    }
    if (g->stage == STAGE_SPIKES) y0 = fminf(y0, -370);     /* the whole tree */
    if (g->stage == STAGE_CAVE) y0 = fminf(y0, -170);       /* the stalactites */
    zx = sw / (x1 - x0 + 560);
    zy = sh / (y1 - y0 + 480);
    tz = clampf(zx < zy ? zx : zy, 0.52f * base, 1.05f * base);

    g->cam.x += ((x0 + x1) * 0.5f - g->cam.x) * 0.08f;
    g->cam.y += ((y0 + y1) * 0.5f - 60 - g->cam.y) * 0.08f;
    g->cam.zoom += (tz - g->cam.zoom) * 0.06f;
}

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

/* Survival: snakes and dynamite without end, and a dragon now and then. */
static void update_survive(Game *g)
{
    int i, j, t = g->round_t, every;
    if (g->over_t) return;
    every = 70 - t / 45;
    if (g->rule == MODE_SURVIVE && t % (every < 16 ? 16 : every) == 0) {
        Snake *s = add_snake(g, (float)(game_rand(g, 1300) - 650), -460, -1, 900);
        if (s) s->vy = 2;
    }
    every = 130 - t / 25;
    if (t > 90 && t % (every < 40 ? 40 : every) == 0)
        for (i = 0; i < MAX_BOMBS; i++) {
            const Player *p = &g->pl[game_rand(g, g->fighters)];
            if (g->bomb[i].live) continue;
            g->bomb[i].live = 1;
            g->bomb[i].t = 0;
            g->bomb[i].x = clampf(p->x + game_rand(g, 440) - 220, -820, 820);
            g->bomb[i].y = -520;
            g->bomb[i].vx = g->bomb[i].vy = 0;
            break;
        }
    if (g->rule == MODE_SURVIVE && t > g->ev_at + DRAGON_TIME + 600) {   /* it comes back */
        g->ev_at = t + 1;
        g->ev_dir = -g->ev_dir;
    }
    for (i = 0; i < MAX_BOMBS; i++) {
        float x, y, floor;
        if (!g->bomb[i].live) continue;
        for (j = 0; j < NPLAYERS; j++) {            /* punt it away */
            const Player *p = &g->pl[j];
            if (p->dead || p->ragdoll || (p->punch_t != PUNCH_LEN - 10 && !p->dash_t)) continue;
            if (fabsf(p->x + p->ax * 40 - g->bomb[i].x) > 45 ||
                fabsf(p->y - 40 - g->bomb[i].y + 20) > 60) continue;
            g->bomb[i].vx = p->ax * 10;
            g->bomb[i].vy = -9;
            g->sfx |= SFX_PUNCH;
        }
        g->bomb[i].vy = fminf(g->bomb[i].vy + 0.45f, 11.0f);
        x = g->bomb[i].x + g->bomb[i].vx;
        if (solid_at(g, x + (g->bomb[i].vx < 0 ? -20 : 20), g->bomb[i].y - 20))
            g->bomb[i].vx *= -0.5f;
        else
            g->bomb[i].x = x;
        floor = game_floor_below(g, g->bomb[i].x, g->bomb[i].y - 24);
        g->bomb[i].y += g->bomb[i].vy;
        if (g->bomb[i].vy > 0 && floor < KILL_Y && g->bomb[i].y >= floor) {
            g->bomb[i].y = floor;
            if (g->bomb[i].vy > 6) g->sfx |= SFX_SMASH;
            g->bomb[i].vy = 0;
            g->bomb[i].vx *= 0.85f;
            if (!g->bomb[i].t) g->bomb[i].t = 1;    /* landed: the count begins */
        }
        if (g->bomb[i].y > KILL_Y) { g->bomb[i].live = 0; continue; }
        if (!g->bomb[i].t) continue;
        if (g->bomb[i].t % BOMB_COUNT == 1) g->sfx |= SFX_BEEP;
        if (++g->bomb[i].t > 3 * BOMB_COUNT) {
            x = g->bomb[i].x; y = g->bomb[i].y - 20;
            g->bomb[i].live = 0;
            explode(g, x, y, -1);
            for (j = 0; j < MAX_BOMBS; j++)         /* sets off its neighbours */
                if (g->bomb[j].live && fabsf(g->bomb[j].x - x) < 150 &&
                    fabsf(g->bomb[j].y - y) < 150 && g->bomb[j].t < 3 * BOMB_COUNT - 12)
                    g->bomb[j].t = 3 * BOMB_COUNT - 12;
        }
    }
}

/* Is this fighter doing anything she could see? */
static int moving(const Player *p, const Input *in)
{
    float dx = p->p[P_HIP].x - p->old[P_HIP].x, dy = p->p[P_HIP].y - p->old[P_HIP].y;
    if (p->ragdoll) return dx * dx + dy * dy > 6.0f;
    return in->move != 0 || in->jump || in->attack || in->dash || !p->grounded ||
           fabsf(p->vx) > 1.6f || p->punch_t > 0;
}

/* Green light, red light. She turns her back: fight. She looks: freeze. */
static void update_lights(Game *g, const Input cur[NPLAYERS])
{
    int i;
    for (i = 0; i < NPLAYERS; i++)
        if (g->lights.zap[i].t > 0) g->lights.zap[i].t--;
    if (g->over_t) { g->lights.phase = L_GREEN; return; }
    if (++g->lights.t >= g->lights.len) {
        g->lights.t = 0;
        g->lights.phase = (g->lights.phase + 1) % 3;
        if (g->lights.phase == L_TURN) {            /* a short, uneven warning */
            g->lights.len = 16 + game_rand(g, 20);
            g->sfx |= SFX_HISS;
            for (i = 0; i < NPLAYERS; i++)          /* computers are slow too */
                g->lights.react[i] = 3 + game_rand(g, 22) + (game_rand(g, 8) == 0 ? 40 : 0);
        } else if (g->lights.phase == L_RED) {
            g->lights.len = 90 + game_rand(g, 80);
            g->sfx |= SFX_BEEP;
        } else {
            g->lights.len = 120 + game_rand(g, 200);
            g->sfx |= SFX_PICKUP;
        }
    }
    if (g->lights.phase != L_RED || g->lights.t < 6) return;
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        if (p->dead || p->out || !moving(p, &cur[i])) continue;
        g->lights.zap[i].x = p->p[P_CHEST].x;
        g->lights.zap[i].y = p->p[P_CHEST].y;
        g->lights.zap[i].t = 24;
        emit(g, FX_SPARK, p->x, p->y - 60, 0x00FF3040u, 24, 14.0f, 3.5f, 22);
        g->sfx |= SFX_ZAP;
        damage(g, i, 999, 0, -8);
    }
}

/* Nothing may stay buried: shoved, thrown or getting up, whatever ended the
   frame inside solid ground is put back out of it. Up if the top is near,
   else out of the nearer side (never out through an end wall). */
static int dig_out(const Game *g, float *x, float *y)
{
    int i, pass, moved = 0;
    for (pass = 0; pass < 3; pass++) {
        for (i = 0; i < g->nblocks; i++) {
            const Block *b = &g->block[i];
            float mid = b->x + b->w * 0.5f;
            if (b->hp <= 0 || b->oneway || b->crate || *x <= b->x || *x >= b->x + b->w ||
                *y <= b->y + 2.0f || *y >= b->y + b->h)
                continue;
            if (*y - b->y <= 130.0f)                    *y = b->y;
            else if (mid > 800.0f)                      *x = b->x - 1;
            else if (mid < -800.0f)                     *x = b->x + b->w + 1;
            else                                        *x = *x < mid ? b->x - 1 : b->x + b->w + 1;
            moved = 1;
            break;
        }
        if (i == g->nblocks) break;
    }
    return moved;
}

static void unbury(Game *g)
{
    int i, k;
    for (i = 0; i < NPLAYERS; i++) {
        Player *p = &g->pl[i];
        float x, y, dx, dy;
        if (p->out) continue;
        x = p->ragdoll ? p->p[P_HIP].x : p->x;
        y = p->ragdoll ? p->p[P_HIP].y : p->y;
        dx = x; dy = y;
        if (y >= KILL_Y || !dig_out(g, &x, &y)) continue;
        dx = x - dx; dy = y - dy;
        p->x += dx; p->y += dy;
        for (k = 0; k < NPOINTS; k++) {
            p->p[k].x += dx; p->p[k].y += dy;
            p->old[k] = p->p[k];
        }
        if (dy < 0) {
            p->vy = 0;
            if (!p->ragdoll) p->grounded = 1;
        }
    }
    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        if (d->type != W_NONE && dig_out(g, &d->x, &d->y))
            d->vx = d->vy = 0;
    }
}

void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h)
{
    Input seen[NPLAYERS];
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
    if (g->over_t > 0 && g->over_t < KO_SLOW && g->frame % 3) return;

    update_world(g);

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        Input cur = in[i];
        pl->human = cur.human;
        memset(&seen[i], 0, sizeof(seen[i]));
        if (pl->out) continue;
        if (pl->hurt_t > 0) pl->hurt_t--;
        if (pl->flash_t > 0) pl->flash_t--;
        if (!cur.human && !pl->dead)
            bot_think(g, i, &cur);
        pl->cheer = !pl->dead && g->over_t > 20 && g->winner == i && cur.move == 0;
        if (pl->dead) memset(&cur, 0, sizeof(cur));
        if (pl->cooldown > 0) pl->cooldown--;
        seen[i] = cur;

        if (pl->ice_t > 0) {
            update_frozen(g, pl);
        } else if (pl->ragdoll) {
            update_ragdoll(g, pl);
        } else {
            update_walking(g, pl, &cur);
            if (cur.attack && pl->weapon != W_NONE && pl->cooldown == 0 && !pl->ragdoll)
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
    update_event(g);
    if (g->rule == MODE_SURVIVE || g->rule == RULE_BLAST) update_survive(g);
    if (g->rule == MODE_LIGHTS) update_lights(g, seen);
    update_box(g);
    update_laser(g);
    update_snakes(g);
    update_lava(g);
    update_crates(g);
    update_hole(g);
    update_hazards(g);
    for (i = 0; i < MAX_FUSES; i++)
        if (g->fuse[i].t > 0 && --g->fuse[i].t == 0)
            explode(g, g->fuse[i].x, g->fuse[i].y, -1);
    if (g->beam.t > 0) g->beam.t--;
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

    unbury(g);

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        if (!pl->dead && pl->y > KILL_Y) {
            pl->dead = 1;
            pl->hp = 0;
            pl->ragdoll = 1;
            g->ko_x = pl->x; g->ko_y = KILL_Y - 160;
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
