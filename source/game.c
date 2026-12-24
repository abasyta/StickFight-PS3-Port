#include <math.h>
#include <string.h>
#include "game.h"

#define GRAVITY     0.65f
#define RUN_SPEED   7.0f
#define JUMP_SPEED  16.4f
#define MAX_FALL    22.0f
#define HARD_FALL   20.0f   /* landing faster than this knocks you down */
#define HALF_W      16.0f
#define BODY_H      100.0f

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
    0.30f, 0.38f, 0.55f, 0.20f, 0.14f, 0.20f, 0.14f, 0.34f, 0.40f, 0.34f, 0.40f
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

static void add_block(Game *g, float x, float y, float w, float h, int oneway, int hp)
{
    Block *b = &g->block[g->nblocks++];
    b->x = x; b->y = y; b->w = w; b->h = h;
    b->oneway = oneway; b->hp = hp; b->flash = 0;
}

static void build_stage(Game *g)
{
    int i;
    g->nblocks = 0;
    if (g->stage == STAGE_ICE) {
        for (i = 0; i < 8; i++)                     /* breakable floor */
            add_block(g, -520.0f + i * 130, 300, 130, 70, 0, 100);
        for (i = 0; i < 2; i++) {
            add_block(g, -470.0f + i * 110, 130, 110, 24, 1, 70);
            add_block(g,  250.0f + i * 110, 130, 110, 24, 1, 70);
            add_block(g, -130.0f + i * 130, -40, 130, 24, 1, 70);
        }
    } else {
        for (i = 0; i < 7; i++)                     /* crates over the void */
            add_block(g, -500.0f + i * 150, 300, 100, 100, 0, 150);
        add_block(g, -430, 130, 100, 30, 1, 70);
        add_block(g, -330, 130, 100, 30, 1, 70);
        add_block(g,  230, 130, 100, 30, 1, 70);
        add_block(g,  330, 130, 100, 30, 1, 70);
        add_block(g, -100, -40, 200, 30, 1, 100);
    }
}

static const Vec SPAWN[NPLAYERS] = {
    { -360, 130 }, { 360, 130 }, { -150, 300 }, { 150, 300 }
};

static void new_round(Game *g)
{
    static const uint32_t colors[NPLAYERS] = {
        0x00FF5C57u, 0x004FB8FFu, 0x007EE06Au, 0x00FFC93Cu
    };
    int i, k;

    g->stage = g->round % NSTAGES;
    build_stage(g);
    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        int score = pl->score, human = pl->human;
        memset(pl, 0, sizeof(*pl));
        pl->score = score;
        pl->human = human;
        pl->color = colors[i];
        pl->x = SPAWN[i].x;
        pl->y = SPAWN[i].y;
        pl->dir = pl->x < 0 ? 1 : -1;
        pl->ax = (float)pl->dir;
        pl->grounded = 1;
        pl->hp = 100;
        game_pose(pl, pl->p);
        for (k = 0; k < NPOINTS; k++)
            pl->old[k] = pl->p[k];
    }
    memset(g->drop, 0, sizeof(g->drop));
    memset(g->bullet, 0, sizeof(g->bullet));
    memset(g->part, 0, sizeof(g->part));
    g->drop_timer = 75;
    g->laser_t = 0;
    g->over_t = 0;
    g->winner = -1;
    g->round++;
}

void game_init(Game *g)
{
    memset(g, 0, sizeof(*g));
    g->seed = 0x2F6E2B1u;
    new_round(g);
    g->cam.y = 130.0f;
    g->cam.zoom = 0.9f;
}

/* --------------------------------------------------------------- effects */

static void burst(Game *g, float x, float y, uint32_t color, int n, float speed)
{
    int i;
    for (i = 0; i < MAX_PARTS && n > 0; i++) {
        Part *p = &g->part[i];
        if (p->life > 0) continue;
        p->x = x; p->y = y;
        p->vx = (game_rand(g, 201) - 100) / 100.0f * speed;
        p->vy = (game_rand(g, 201) - 130) / 100.0f * speed;
        p->size = 2.0f + game_rand(g, 4);
        p->life = 18 + game_rand(g, 22);
        p->color = color;
        p->square = 0;
        n--;
    }
}

static void debris(Game *g, const Block *b, uint32_t color)
{
    int i, n = 14;
    for (i = 0; i < MAX_PARTS && n > 0; i++) {
        Part *p = &g->part[i];
        if (p->life > 0) continue;
        p->x = b->x + game_rand(g, (int)b->w);
        p->y = b->y + game_rand(g, (int)b->h);
        p->vx = (game_rand(g, 201) - 100) / 22.0f;
        p->vy = -game_rand(g, 100) / 16.0f;
        p->size = 5.0f + game_rand(g, 11);
        p->life = 50 + game_rand(g, 30);
        p->color = color;
        p->square = 1;
        n--;
    }
}

static void hurt_block(Game *g, Block *b, int dmg)
{
    if (b->hp <= 0) return;
    b->hp -= dmg;
    b->flash = 5;
    if (b->hp <= 0) {
        debris(g, b, g->stage == STAGE_ICE ? 0x003F8A9Cu : 0x00B0813Fu);
        if (g->shake < 9) g->shake = 9;
    }
}

/* ------------------------------------------------------------------ body */

/* Where the muscles try to put the joints. */
void game_pose(const Player *pl, Vec o[NPOINTS])
{
    float x = pl->x, y = pl->y, d = (float)pl->dir;
    float s = sinf(pl->walk), c = cosf(pl->walk);
    float run = clampf(fabsf(pl->vx) / RUN_SPEED, 0, 1);
    float lean = clampf(pl->vx * 1.4f, -12, 12);

    set(&o[P_HIP],   x, y - 46);
    set(&o[P_CHEST], x + lean * 0.6f, y - 80);
    set(&o[P_HEAD],  x + lean, y - 100);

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

    if (pl->weapon != W_NONE) {
        set(&o[P_ELBOW_R], o[P_CHEST].x + pl->ax * 21, o[P_CHEST].y + pl->ay * 21 + 3);
        set(&o[P_HAND_R],  o[P_CHEST].x + pl->ax * 42, o[P_CHEST].y + pl->ay * 42);
    } else if (pl->punch_t > 0) {
        int t = PUNCH_LEN - pl->punch_t;
        float ext = t < 4 ? t / 4.0f : (PUNCH_LEN - t) / 12.0f;
        int elbow = pl->arm ? P_ELBOW_L : P_ELBOW_R;
        int hand  = pl->arm ? P_HAND_L  : P_HAND_R;
        set(&o[elbow], o[P_CHEST].x + pl->ax * (6 + 18 * ext), o[P_CHEST].y + pl->ay * (6 + 18 * ext) + 4);
        set(&o[hand],  o[P_CHEST].x + pl->ax * (12 + 34 * ext), o[P_CHEST].y + pl->ay * (12 + 34 * ext));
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
        k = (d - BONES[i].len) / d * 0.5f * stiffness;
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
        if (punching || aiming) k = 0.65f;

        /* carry the body with the fighter, but let part of the motion lag */
        pl->p[i].x += root_dx * 0.82f;   pl->p[i].y += root_dy * 0.82f;
        pl->old[i].x += root_dx * 0.82f; pl->old[i].y += root_dy * 0.82f;

        vx = (pl->p[i].x - pl->old[i].x) * 0.72f;
        vy = (pl->p[i].y - pl->old[i].y) * 0.72f;
        pl->old[i] = pl->p[i];
        pl->p[i].x += vx + (pose[i].x - pl->p[i].x) * k;
        pl->p[i].y += vy + (pose[i].y - pl->p[i].y) * k;
    }
    keep_bones(pl, 0.5f);
}

/* The weapon flies out of the hand and anyone may grab it. */
static void add_drop(Game *g, int type, int ammo, float x, float y, float vx, float vy)
{
    int i;
    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        if (d->type != W_NONE) continue;
        d->type = type; d->ammo = ammo; d->age = 0;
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
    if (pl->rag_t > 34 && under - pl->y < 30 && (speed < 2.5f || pl->rag_t > 100)) {
        pl->y = under;
        pl->grounded = 1;
    } else if (pl->rag_t > 120) {
        /* snagged or still flying: recover and let normal physics take over */
        float feet = pl->y + 46, top = game_floor_below(g, pl->x, pl->y - 30);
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

/* --------------------------------------------------------------- control */

static void update_walking(Game *g, Player *pl, const Input *in)
{
    float prev_y, fall, ox = pl->x, oy = pl->y;
    float len = sqrtf(in->ax * in->ax + in->ay * in->ay);
    int i;

    if (pl->getup_t > 0) pl->getup_t--;

    /* momentum: quick on the ground, floaty in the air */
    if (pl->grounded)
        pl->vx += (in->move * RUN_SPEED - pl->vx) * 0.25f;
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

    if (pl->grounded) { pl->coyote = 6; pl->air_punched = 0; }
    else if (pl->coyote > 0) pl->coyote--;

    if (in->jump && !pl->prev_jump && pl->coyote > 0) {
        pl->vy = -JUMP_SPEED;
        pl->coyote = 0;
        pl->grounded = 0;
        burst(g, pl->x, pl->y, 0x00C9D6E8u, 4, 2.0f);
    }
    if (!in->jump && pl->prev_jump && pl->vy < -6)
        pl->vy *= 0.6f;                     /* short tap, short hop */

    if (in->attack && !pl->prev_attack && pl->punch_t <= 4 && pl->weapon == W_NONE) {
        pl->punch_t = PUNCH_LEN;
        pl->arm ^= 1;
        pl->has_hit = 0;
        /* throwing a punch throws you too */
        pl->vx += pl->ax * 5.0f;
        if (!pl->grounded && !pl->air_punched) {
            pl->vy += pl->ay * 7.0f - 2.0f;
            pl->air_punched = 1;
        }
    } else if (pl->punch_t > 0) {
        pl->punch_t--;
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
    pl->y += pl->vy;
    pl->grounded = 0;
    for (i = 0; i < g->nblocks; i++) {
        const Block *b = &g->block[i];
        if (b->hp <= 0 || pl->x + HALF_W <= b->x || pl->x - HALF_W >= b->x + b->w)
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

static void damage(Game *g, int victim, int dmg, float ix, float iy)
{
    Player *b = &g->pl[victim];
    if (b->dead) {                      /* bodies still get thrown around */
        shove_body(b, ix * 0.5f, iy * 0.5f);
        return;
    }
    b->hp -= dmg;
    lose_weapon(g, b, ix * 0.4f);
    if (!b->ragdoll)
        knock_down(b, ix, iy);
    else
        shove_body(b, ix * 0.7f, iy * 0.7f);
    if (b->hp <= 0) {
        b->hp = 0;
        b->dead = 1;
        shove_body(b, ix * 0.6f, iy * 0.6f - 3);
        burst(g, b->x, b->y - 60, b->color, 40, 10.0f);
        g->shake = 18;
        g->freeze = 7;
    }
}

static int body_hit(const Player *pl, float x, float y, float r)
{
    static const int pts[] = { P_HEAD, P_CHEST, P_HIP, P_KNEE_L, P_KNEE_R };
    int i;
    for (i = 0; i < 5; i++) {
        float dx = x - pl->p[pts[i]].x, dy = y - pl->p[pts[i]].y;
        float rr = r + (i == 0 ? 14 : i < 3 ? 17 : 9);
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
        float fx, fy;
        if (a->ragdoll || a->dead || a->punch_t == 0 || a->has_hit || t < 2 || t > 8)
            continue;
        fx = a->x + a->ax * 46;
        fy = a->y - 80 + a->ay * 46;
        for (j = 0; j < NPLAYERS && !a->has_hit; j++) {
            Player *b = &g->pl[j];
            if (i == j) continue;
            if (!body_hit(b, fx, fy, 12) && !body_hit(b, (fx + a->x) / 2, (fy + a->y - 80) / 2, 6))
                continue;
            a->has_hit = 1;
            burst(g, fx, fy, 0x00FFFFFFu, 12, 6.0f);
            if (!b->dead) {
                g->freeze = 4;
                if (g->shake < 8) g->shake = 8;
            }
            damage(g, j, 16, a->ax * 14.0f + a->vx * 0.5f, a->ay * 12.0f - 6.0f);
        }
        for (k = 0; k < g->nblocks && !a->has_hit; k++) {   /* smash the floor */
            Block *b = &g->block[k];
            if (b->hp > 0 && fx > b->x && fx < b->x + b->w && fy > b->y - 6 && fy < b->y + b->h) {
                a->has_hit = 1;
                hurt_block(g, b, 25);
                burst(g, fx, fy, 0x00A8E6D9u, 8, 4.0f);
            }
        }
    }
}

static void fire(Game *g, int who)
{
    Player *pl = &g->pl[who];
    int shots = pl->weapon == W_SHOTGUN ? 6 : 1, i, k;
    float sx = pl->x + pl->ax * 30, sy = pl->y - 80 + pl->ay * 30;
    float mx = pl->x + pl->ax * 62, my = pl->y - 82 + pl->ay * 62;

    for (k = 0; k < shots; k++) {
        float spread = shots > 1 ? (k - 2.5f) * 1.7f : (game_rand(g, 11) - 5) * 0.12f;
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0) continue;
            b->x = sx; b->y = sy;
            b->vx = pl->ax * 26.0f - pl->ay * spread;
            b->vy = pl->ay * 26.0f + pl->ax * spread;
            b->life = shots > 1 ? 16 : 70;
            b->dmg = shots > 1 ? 17 : 34;
            b->owner = who;
            break;
        }
    }
    burst(g, mx, my, 0x00FFD45Au, 8, 4.0f);
    {   /* recoil you can ride: shoot downward to fly */
        float kick = pl->weapon == W_SHOTGUN ? 13.0f : 4.0f;
        pl->vx -= pl->ax * kick;
        pl->vy -= pl->ay * kick + (pl->weapon == W_SHOTGUN ? 2.0f : 0.0f);
        pl->old[P_HAND_R].x += pl->ax * kick;
        pl->old[P_HAND_R].y += pl->ay * kick + 6;
        pl->old[P_CHEST].x += pl->ax * kick * 0.5f;
    }
    pl->cooldown = pl->weapon == W_SHOTGUN ? 38 : 14;
    if (g->shake < (shots > 1 ? 11 : 4)) g->shake = shots > 1 ? 11 : 4;
    if (--pl->ammo <= 0) {
        pl->weapon = W_NONE;
        burst(g, mx, my, 0x00808A9Au, 8, 3.0f);
    }
}

static void update_bullets(Game *g)
{
    int i, j, s, k;
    for (i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullet[i];
        if (b->life <= 0) continue;
        b->life--;
        for (s = 0; s < 4 && b->life > 0; s++) {      /* no tunnelling */
            b->x += b->vx * 0.25f;
            b->y += b->vy * 0.25f;
            for (j = 0; j < NPLAYERS && b->life > 0; j++) {
                if (j == b->owner || !body_hit(&g->pl[j], b->x, b->y, 0)) continue;
                burst(g, b->x, b->y, g->pl[j].color, 12, 5.0f);
                if (!g->pl[j].dead) g->freeze = 3;
                damage(g, j, b->dmg, b->vx * 0.45f, b->vy * 0.3f - 5.0f);
                b->life = 0;
            }
            for (k = 0; k < g->nblocks && b->life > 0; k++) {
                Block *bl = &g->block[k];
                if (bl->hp > 0 && b->x > bl->x && b->x < bl->x + bl->w &&
                    b->y > bl->y && b->y < bl->y + bl->h) {
                    hurt_block(g, bl, b->dmg);
                    burst(g, b->x, b->y, 0x00FFF3A8u, 5, 3.0f);
                    b->life = 0;
                }
            }
        }
    }
}

static void update_drops(Game *g)
{
    int i, j, k;

    if (--g->drop_timer <= 0) {
        int type = game_rand(g, 3) == 0 ? W_SHOTGUN : W_PISTOL;
        int n = game_rand(g, 6) == 0 ? 3 : 1;          /* sometimes it rains */
        for (i = 0; i < n; i++)
            add_drop(g, type, type == W_SHOTGUN ? 4 : 7,
                     (float)(game_rand(g, 900) - 450), -560.0f - i * 90, 0, 3);
        g->drop_timer = 190 + game_rand(g, 120);
    }

    for (i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drop[i];
        float prev;
        if (d->type == W_NONE) continue;
        d->age++;
        d->vy += 0.35f;
        if (d->vy > 7) d->vy = 7;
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
    if (g->stage != STAGE_CRATES || g->over_t > 0) { g->laser_t = 0; return; }

    if (g->laser_t > 0) {
        g->laser_t--;
    } else if (game_rand(g, 260) == 0) {
        i = game_rand(g, NPLAYERS);
        if (!g->pl[i].dead) {
            g->laser_x = g->pl[i].x;
            g->laser_t = LASER_WARN;
        }
    }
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

static void update_parts(Game *g)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        Part *p = &g->part[i];
        if (p->life <= 0) continue;
        p->life--;
        p->vy += p->square ? 0.55f : 0.3f;
        p->vx *= 0.97f;
        p->x += p->vx;
        p->y += p->vy;
    }
    for (i = 0; i < g->nblocks; i++)
        if (g->block[i].flash > 0) g->block[i].flash--;
    g->shake *= 0.86f;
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
    zx = sw / (x1 - x0 + 520);
    zy = sh / (y1 - y0 + 420);
    tz = clampf(zx < zy ? zx : zy, 0.6f * base, 1.35f * base);

    g->cam.x += ((x0 + x1) * 0.5f - g->cam.x) * 0.08f;
    g->cam.y += ((y0 + y1) * 0.5f - 60 - g->cam.y) * 0.08f;
    g->cam.zoom += (tz - g->cam.zoom) * 0.06f;
}

void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h)
{
    int i, j, alive = 0, last = -1;
    g->frame++;

    /* hit-stop: a few still frames make a blow feel heavy */
    if (g->freeze > 0) { g->freeze--; g->shake *= 0.93f; return; }
    /* slow motion on the blow that ends the round */
    if (g->over_t > 0 && g->over_t < 45 && (g->frame & 1)) return;

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        Input cur = in[i];
        pl->human = cur.human;
        if (!cur.human && !pl->dead)
            bot_think(g, i, &cur);
        if (pl->dead) memset(&cur, 0, sizeof(cur));
        if (pl->cooldown > 0) pl->cooldown--;

        if (pl->ragdoll) {
            update_ragdoll(g, pl);
        } else {
            update_walking(g, pl, &cur);
            if (cur.attack && pl->weapon != W_NONE && pl->cooldown == 0 && !pl->ragdoll)
                fire(g, i);
        }
        pl->prev_jump = cur.jump;
        pl->prev_attack = cur.attack;
    }

    check_punches(g);
    update_bullets(g);
    update_drops(g);
    update_laser(g);
    update_parts(g);
    for (i = 0; i < NPLAYERS; i++)
        for (j = i + 1; j < NPLAYERS; j++)
            if (!g->pl[i].dead && !g->pl[j].dead)
                push_apart(&g->pl[i], &g->pl[j]);

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        if (!pl->dead && pl->y > KILL_Y) {
            pl->dead = 1;
            pl->hp = 0;
            pl->ragdoll = 1;
            g->shake = 12;
        }
        if (!pl->dead) { alive++; last = i; }
    }

    if (alive <= 1) {
        if (g->over_t == 0) {
            g->winner = last;
            if (last >= 0) g->pl[last].score++;
        }
        if (++g->over_t > 120)
            new_round(g);
    }
    update_camera(g, screen_w, screen_h);
}
