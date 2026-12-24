#include <math.h>
#include <string.h>
#include "game.h"

#define GRAVITY     0.7f
#define RUN_SPEED   7.0f
#define JUMP_SPEED  16.8f
#define MAX_FALL    24.0f
#define HARD_FALL   19.0f   /* landing faster than this knocks you down */
#define HALF_W      16.0f
#define BODY_H      100.0f
#define PUNCH_LEN   18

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

int game_rand(Game *g, int n)
{
    g->seed ^= g->seed << 13;
    g->seed ^= g->seed >> 17;
    g->seed ^= g->seed << 5;
    return (int)(g->seed % (uint32_t)n);
}

static const Vec SPAWN[NPLAYERS] = {
    { -360, 130 }, { 360, 130 }, { -140, 300 }, { 140, 300 }
};

static void new_round(Game *g)
{
    static const uint32_t colors[NPLAYERS] = {
        0x00FF5C57u, 0x004FB8FFu, 0x007EE06Au, 0x00FFC93Cu
    };
    int i;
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
        pl->grounded = 1;
        pl->hp = 100;
    }
    memset(g->drop, 0, sizeof(g->drop));
    memset(g->bullet, 0, sizeof(g->bullet));
    g->drop_timer = 75;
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

    if (pl->weapon != W_NONE) {
        set(&o[P_ELBOW_R], x + d * 20, y - 76);
        set(&o[P_HAND_R],  x + d * 38, y - 76);
    }

    if (pl->punch_t > 0) {
        int t = PUNCH_LEN - pl->punch_t;
        float ext = t < 6 ? t / 6.0f : (PUNCH_LEN - t) / 12.0f;
        set(&o[P_ELBOW_R], x + d * (4 + 24 * ext), y - 76);
        set(&o[P_HAND_R],  x + d * (16 + 40 * ext), y - 78);
    }
}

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
        n--;
    }
}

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

/* The weapon flies out of the hand and anyone may grab it. */
static void lose_weapon(Game *g, Player *pl, float vx)
{
    if (pl->weapon != W_NONE && pl->ammo > 0)
        add_drop(g, pl->weapon, pl->ammo, pl->x, pl->y - 80, vx, -9);
    pl->weapon = W_NONE;
    pl->ammo = 0;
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
float game_floor_below(float x, float y)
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
    if (pl->dead)
        return;
    under = game_floor_below(pl->x, pl->y - 2);
    if (pl->rag_t > 36 && under - pl->y < 30 && (speed < 2.5f || pl->rag_t > 110)) {
        pl->y = under;
        pl->grounded = 1;
    } else if (pl->rag_t > 150) {
        /* snagged on an edge: recover in the air and let normal physics drop it */
        float feet = pl->y + 46, top = game_floor_below(pl->x, pl->y - 30);
        pl->y = top < feet ? top : feet;
        pl->grounded = 0;
    } else {
        return;
    }
    pl->ragdoll = 0;
    pl->vx = pl->vy = 0;
    pl->getup_t = GETUP_LEN;
}

static void update_walking(Game *g, Player *pl, const Input *in)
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
    if (in->attack && !pl->prev_attack && pl->punch_t == 0 && pl->weapon == W_NONE) {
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

    if (pl->grounded && fall > 4)
        burst(g, pl->x, pl->y, 0x00C9D6E8u, 5, 2.0f);
    if (pl->grounded && fall > HARD_FALL)
        knock_down(pl, 0, -3);
}

static void damage(Game *g, int victim, int dmg, float ix, float iy)
{
    Player *b = &g->pl[victim];
    int i;
    if (b->dead) {                      /* bodies still get thrown around */
        for (i = 0; i < NPOINTS; i++) {
            b->old[i].x -= ix * 0.3f;
            b->old[i].y -= iy * 0.3f;
        }
        return;
    }
    b->hp -= dmg;
    lose_weapon(g, b, ix * 0.4f);
    if (!b->ragdoll) {
        knock_down(b, ix, iy);
    } else {
        for (i = 0; i < NPOINTS; i++) {
            b->old[i].x -= ix * 0.5f;
            b->old[i].y -= iy * 0.5f;
        }
    }
    if (b->hp <= 0) {
        b->dead = 1;
        burst(g, b->x, b->y - 60, b->color, 34, 9.0f);
        g->shake = 16;
    }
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
            if (i == j || b->ragdoll || b->dead) continue;
            if (fwd > 0 && fwd < 80 && fabsf(b->y - a->y) < 70) {
                a->has_hit = 1;
                burst(g, b->x, b->y - 75, 0x00FFFFFFu, 10, 5.0f);
                if (g->shake < 7) g->shake = 7;
                damage(g, j, 18, a->dir * 11.0f, -8.0f);
                break;
            }
        }
    }
}

static void fire(Game *g, int who)
{
    Player *pl = &g->pl[who];
    int shots = pl->weapon == W_SHOTGUN ? 6 : 1, i, k;
    float mx = pl->x + pl->dir * 52, my = pl->y - 78;

    for (k = 0; k < shots; k++) {
        for (i = 0; i < MAX_BULLETS; i++) {
            Bullet *b = &g->bullet[i];
            if (b->life > 0) continue;
            b->x = pl->x + pl->dir * 20; b->y = my;
            b->vx = pl->dir * 26.0f;
            b->vy = shots > 1 ? (k - 2.5f) * 1.7f : (game_rand(g, 11) - 5) * 0.12f;
            b->life = shots > 1 ? 16 : 70;
            b->dmg = shots > 1 ? 17 : 34;
            b->owner = who;
            break;
        }
    }
    burst(g, mx, my, 0x00FFD45Au, 7, 4.0f);
    if (pl->weapon == W_SHOTGUN) {      /* recoil you can ride */
        pl->vx -= pl->dir * 12.0f;
        pl->vy -= 4.0f;
        pl->cooldown = 40;
        if (g->shake < 10) g->shake = 10;
    } else {
        pl->vx -= pl->dir * 3.0f;
        pl->cooldown = 16;
        if (g->shake < 4) g->shake = 4;
    }
    if (--pl->ammo <= 0) {
        pl->weapon = W_NONE;
        burst(g, mx, my, 0x00808A9Au, 8, 3.0f);
    }
}

static int body_hit(const Player *pl, float x, float y)
{
    if (pl->ragdoll) {
        static const int pts[] = { P_HEAD, P_CHEST, P_HIP };
        int i;
        for (i = 0; i < 3; i++) {
            float dx = x - pl->p[pts[i]].x, dy = y - pl->p[pts[i]].y;
            if (dx * dx + dy * dy < 18 * 18) return 1;
        }
        return 0;
    }
    return fabsf(x - pl->x) < HALF_W + 3 && y < pl->y && y > pl->y - BODY_H - 12;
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
            for (k = 0; k < g_nblocks; k++) {
                const Block *bl = &g_blocks[k];
                if (!bl->oneway && b->x > bl->x && b->x < bl->x + bl->w &&
                    b->y > bl->y && b->y < bl->y + bl->h)
                    b->life = 0;
            }
            for (j = 0; j < NPLAYERS && b->life > 0; j++) {
                if (j == b->owner || !body_hit(&g->pl[j], b->x, b->y)) continue;
                burst(g, b->x, b->y, g->pl[j].color, 12, 5.0f);
                damage(g, j, b->dmg, b->vx * 0.4f, -5.0f);
                b->life = 0;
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
        for (k = 0; k < g_nblocks; k++) {
            const Block *b = &g_blocks[k];
            if (d->x > b->x && d->x < b->x + b->w && d->vy >= 0 &&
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
                burst(g, d->x, d->y - 10, pl->color, 14, 4.0f);
                d->type = W_NONE;
                break;
            }
        }
    }
}

static void update_parts(Game *g)
{
    int i;
    for (i = 0; i < MAX_PARTS; i++) {
        Part *p = &g->part[i];
        if (p->life <= 0) continue;
        p->life--;
        p->vy += 0.3f;
        p->vx *= 0.96f;
        p->x += p->vx;
        p->y += p->vy;
    }
    g->shake *= 0.86f;
}

static void push_apart(Player *a, Player *b)
{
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

    for (i = 0; i < NPLAYERS; i++) {
        Player *pl = &g->pl[i];
        Input cur = in[i];
        pl->human = cur.human;
        if (!cur.human && !pl->dead)
            bot_think(g, i, &cur);
        if (pl->dead) memset(&cur, 0, sizeof(cur));
        if (pl->cooldown > 0) pl->cooldown--;

        if (pl->ragdoll) {
            update_ragdoll(pl);
        } else {
            update_walking(g, pl, &cur);
            if (cur.attack && pl->weapon != W_NONE && pl->cooldown == 0 &&
                pl->getup_t == 0)
                fire(g, i);
        }
        pl->prev_jump = cur.jump;
        pl->prev_attack = cur.attack;
    }

    check_punches(g);
    update_bullets(g);
    update_drops(g);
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
            for (j = 0; j < NPOINTS; j++) {
                pl->p[j].x = pl->old[j].x = pl->x;
                pl->p[j].y = pl->old[j].y = KILL_Y + 200;
            }
            g->shake = 12;
        }
        if (!pl->dead) { alive++; last = i; }
    }

    if (alive <= 1) {
        if (g->over_t == 0) {
            g->winner = last;
            if (last >= 0) g->pl[last].score++;
        }
        if (++g->over_t > 150)
            new_round(g);
    }
    update_camera(g, screen_w, screen_h);
}
