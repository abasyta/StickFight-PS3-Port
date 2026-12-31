/* Computer fighters: grab a gun if there is one, otherwise go and hit someone. */
#include <math.h>
#include <string.h>
#include "game.h"

static float clampa(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* How far this fighter is from a weapon on the ground. */
static float reach(const Player *p, const Drop *d)
{
    return fabsf(d->x - p->x) + fabsf(d->y - p->y) * 1.4f;
}

/* Every half second or so: who do I go for, or what do I pick up? */
static void decide(Game *g, int me)
{
    Player *p = &g->pl[me];
    float best = 1e9f;
    int i, j, want = -1, spoil = -1;

    g->mind[me].think_t = 25 + game_rand(g, 30);
    g->mind[me].miss = (game_rand(g, 201) - 100) / 100.0f * 0.2f;   /* radians off */
    g->mind[me].fetch = -1;

    if (p->weapon == W_NONE)
        for (i = 0; i < MAX_DROPS; i++) {
            const Drop *d = &g->drop[i];
            float mine, theirs = 1e9f;
            int rival = -1;
            if (d->type == W_NONE || d->y < -250 || (g->mind[me].skip_t && g->mind[me].skip == i))
                continue;
            mine = reach(p, d);
            for (j = 0; j < NPLAYERS; j++) {
                const Player *o = &g->pl[j];
                if (j == me || o->dead || o->weapon != W_NONE) continue;
                if (reach(o, d) < theirs) { theirs = reach(o, d); rival = j; }
            }
            if (mine < theirs + 40) {           /* I can get there first */
                if (mine < best) { best = mine; want = i; }
            } else if (rival >= 0 && game_rand(g, 2) == 0) {
                spoil = rival;                  /* he mustn't have it */
            }
        }
    if (want >= 0) { g->mind[me].fetch = want; return; }
    if (spoil >= 0) { g->mind[me].target = spoil; return; }

    best = 1e9f;                                /* pick a victim, spread out */
    for (i = 0; i < NPLAYERS; i++) {
        const Player *o = &g->pl[i];
        float cost;
        if (i == me || o->dead) continue;
        cost = fabsf(o->x - p->x) + fabsf(o->y - p->y) + game_rand(g, 420);
        for (j = 0; j < NPLAYERS; j++)
            if (j != me && !g->pl[j].dead && !g->pl[j].human && g->mind[j].fetch < 0 &&
                g->mind[j].target == i)
                cost += 260;                    /* no ganging up */
        if (cost < best) { best = cost; g->mind[me].target = i; }
    }
}

void bot_think(Game *g, int me, Input *out)
{
    Player *p = &g->pl[me];
    float tx, ty, dx, dy;
    int enemy = -1, i, t;

    memset(out, 0, sizeof(*out));
    if (g->mind[me].skip_t > 0) g->mind[me].skip_t--;
    if (p->ragdoll) { g->mind[me].see_t = 0; return; }

    if (g->rule == MODE_LIGHTS && g->lights.phase != L_GREEN &&
        (g->lights.phase == L_RED ? g->lights.t + 16 : g->lights.t) >= g->lights.react[me])
        return;                             /* she is looking */
    if (g->rule == MODE_SURVIVE || g->rule == RULE_BLAST) {          /* dynamite first, then snakes */
        for (i = 0; i < MAX_BOMBS; i++) {
            float d = p->x - g->bomb[i].x;
            if (!g->bomb[i].live || g->bomb[i].t < 40 || fabsf(d) > 170 ||
                fabsf(p->y - g->bomb[i].y) > 130) continue;
            out->move = d >= 0 ? 1.0f : -1.0f;
            if (fabsf(p->x) > 800) out->move = p->x > 0 ? -1.0f : 1.0f;
            out->jump = p->grounded && g->frame % 24 < 6;
            return;
        }
        for (i = 0; i < g->nsnakes; i++) {
            float d = g->snake[i].x - p->x;
            if (g->snake[i].hp <= 0 || fabsf(d) > 75 || fabsf(g->snake[i].y - p->y) > 40) continue;
            out->ax = d >= 0 ? 1.0f : -1.0f;
            out->attack = g->frame % 22 < 4;
            return;
        }
    }

    t = g->mind[me].target;
    if (--g->mind[me].think_t <= 0 || t == me || g->pl[t].dead ||
        (g->mind[me].fetch >= 0 &&
         (p->weapon != W_NONE || g->drop[g->mind[me].fetch].type == W_NONE)))
        decide(g, me);

    if (g->mind[me].fetch >= 0) {
        const Drop *d = &g->drop[g->mind[me].fetch];
        tx = d->x; ty = d->y;
        if (++g->mind[me].chase_t > 320) {      /* can't get it: forget it */
            g->mind[me].skip = g->mind[me].fetch;
            g->mind[me].skip_t = 400;
            g->mind[me].chase_t = 0;
            g->mind[me].think_t = 0;
        }
    } else {
        g->mind[me].chase_t = 0;
        enemy = g->mind[me].target;
        if (enemy == me || g->pl[enemy].dead) return;
        tx = g->pl[enemy].x; ty = g->pl[enemy].y;
    }

    dx = tx - p->x;
    dy = ty - p->y;
    if (dx > 45) out->move = 1;
    else if (dx < -45) out->move = -1;
    if (enemy >= 0 && p->weapon != W_NONE && p->weapon != W_SWORD && p->weapon != W_HAMMER &&
        p->weapon != W_SPEAR && p->weapon != W_STICK && p->weapon != W_FLAMER &&
        fabsf(dy) < 140) {      /* shooters hang back */
        if (fabsf(dx) < 150) out->move = dx > 0 ? -1.0f : 1.0f;
        else if (fabsf(dx) < 380) out->move = 0;
    }
    if (g->frame % 45 == (uint32_t)me) {        /* pacing on the spot? */
        if (out->move != 0 && fabsf(p->x - g->mind[me].last_x) < 30) {
            g->mind[me].unstick_t = 25 + game_rand(g, 30);
            g->mind[me].way = game_rand(g, 3) ? (out->move > 0 ? -1 : 1) : (out->move > 0 ? 1 : -1);
        }
        g->mind[me].last_x = p->x;
    }
    if (g->mind[me].unstick_t > 0) {
        g->mind[me].unstick_t--;
        out->move = (float)g->mind[me].way;
        if (p->grounded && g->mind[me].unstick_t % 12 == 0) out->jump = !p->prev_jump;
    }

    if (p->grounded && dy < -60) {      /* find a step on the way up */
        float best_cost = 1e9f, gx = 0;
        int found = 0;
        for (i = 0; i < g->nblocks; i++) {
            const Block *bl = &g->block[i];
            float x, cost;
            if (bl->hp <= 0 || bl->y > p->y - 30 || bl->y < p->y - 190) continue;
            x = tx < bl->x + 14 ? bl->x + 14 : tx > bl->x + bl->w - 14 ? bl->x + bl->w - 14 : tx;
            if (bl->x + bl->w - bl->x < 28) x = bl->x + bl->w / 2;
            cost = fabsf(x - p->x) + fabsf(x - tx) * 0.5f;
            if (cost < best_cost) { best_cost = cost; gx = x; found = 1; }
        }
        if (found) {
            if (fabsf(gx - p->x) > 30) out->move = gx > p->x ? 1.0f : -1.0f;
            if (fabsf(gx - p->x) < 150 && game_rand(g, 5) == 0) out->jump = !p->prev_jump;
        }
    } else if (p->grounded && dy > 60 && fabsf(dx) < 60) {
        out->move = (game_rand(g, 2) || p->x > 0) ? -1.0f : 1.0f;
    }
    if (p->grounded && out->move != 0 && fabsf(p->vx) < 0.5f && game_rand(g, 6) == 0)
        out->jump = !p->prev_jump;      /* something in the way */

    /* stick to a decision: no twitching left and right, no endless hopping */
    if (g->mind[me].hold_t > 0) g->mind[me].hold_t--;
    if (g->mind[me].hop_t > 0) g->mind[me].hop_t--;
    if (out->move != 0) {
        int d = out->move > 0 ? 1 : -1;
        if (d != g->mind[me].dir) {
            if (g->mind[me].hold_t == 0) { g->mind[me].dir = d; g->mind[me].hold_t = 28; }
            else out->move = 0;             /* wait, do not turn yet */
        }
    }
    if (p->grounded && out->jump) {
        if (g->mind[me].hop_t > 0) out->jump = 0;
        else g->mind[me].hop_t = 40;
    }

    /* gaps: jump them if there is ground beyond, otherwise stay put */
    if (p->grounded && out->move != 0) {
        float s = out->move > 0 ? 1.0f : -1.0f;
        if (game_floor_below(g, p->x + s * 40, p->y - 60) >= KILL_Y) {
            if (game_floor_below(g, p->x + s * 110, p->y - 60) < KILL_Y ||
                game_floor_below(g, p->x + s * 170, p->y - 60) < KILL_Y)
                out->jump = !p->prev_jump;
            else
                out->move = 0;
        }
    }
    if (!p->grounded && p->vy < 0) out->jump = 1;       /* full-height jumps */
    if (!p->grounded && p->vy > -2 && game_wall_beside(g, p) &&
        (dy < -30 || game_floor_below(g, p->x, p->y) >= KILL_Y))
        out->jump = !p->prev_jump;      /* climb the wall */

    /* step out from under the laser */
    if (g->laser_t > 0 && g->round_t < SUDDEN_DEATH + 600 && fabsf(p->x - g->laser_x) < 60 && game_rand(g, 3) != 0)
        out->move = p->x >= g->laser_x ? 1.0f : -1.0f;

    /* falling with nothing below: steer back to the middle */
    if (!p->grounded && game_floor_below(g, p->x, p->y - 60) >= KILL_Y)
        out->move = p->x > 0 ? -1.0f : 1.0f;

    /* keep clear of saw blades; hop over them when they come close */
    for (i = 0; i < g->nsaws; i++) {
        const Saw *s = &g->saw[i];
        if (fabsf(s->x - p->x) < s->r + 70 && fabsf(s->y - (p->y - 30)) < s->r + 50) {
            out->jump = !p->prev_jump;
            out->move = p->x >= s->x ? 1.0f : -1.0f;
        }
    }
    if (enemy >= 0 && fabsf(dx) > 90 && fabsf(dx) < 220 && fabsf(dy) < 50 &&
        game_floor_below(g, tx, p->y - 60) < KILL_Y && game_rand(g, 120) == 0) {
        out->dash = !p->prev_dash;
        out->ax = dx > 0 ? 1.0f : -1.0f;
    }

    /* sometimes duck when someone across the way is holding a gun */
    for (i = 0; i < NPLAYERS; i++) {
        const Player *o = &g->pl[i];
        if (i != me && !o->dead && o->weapon && p->grounded && fabsf(o->y - p->y) < 30 &&
            (p->x - o->x) * o->ax > 0 && ((g->frame / 40 + me) % 6) == 0)
            out->down = 1;
    }

    /* boulder coming: get into a hole and keep your head down */
    if (g->stage == STAGE_BOULDER && (g->ball.warn > 0 || g->ball.on)) {
        float hx = (me % 3 - 1) * 300.0f, off = hx - p->x;
        out->move = off > 14 ? 1.0f : off < -14 ? -1.0f : off / 40.0f;
        out->jump = p->grounded && p->y > GROUND_Y - 4 && p->y < GROUND_Y + 4 &&
                    fabsf(off) > 60 && game_rand(g, 40) == 0;
        out->down = fabsf(off) < 20;
        out->dash = out->attack = 0;
    }

    /* people take a moment to react, swing their aim round, and miss */
    if (enemy >= 0) {
        float ex = dx, ey = g->pl[enemy].p[P_CHEST].y - (p->y - 80 * PS);
        float dist = sqrtf(ex * ex + ey * ey) + 0.01f;
        float want = atan2f(ey, ex), turn;
        int melee = p->weapon == W_SWORD || p->weapon == W_HAMMER || p->weapon == W_SPEAR ||
                    p->weapon == W_STICK;
        int autom = p->weapon == W_SMG || p->weapon == W_MINIGUN || p->weapon == W_M4 ||
                    p->weapon == W_FLAMER || p->weapon == W_PLASMA;

        turn = want + g->mind[me].miss - g->mind[me].aim;
        while (turn > 3.14159f) turn -= 6.28318f;
        while (turn < -3.14159f) turn += 6.28318f;
        g->mind[me].aim += clampa(turn, -0.075f, 0.075f);
        out->ax = cosf(g->mind[me].aim);
        out->ay = sinf(g->mind[me].aim);

        if (dist < (melee ? 110 : p->weapon ? 640 : 90)) g->mind[me].see_t++;
        else g->mind[me].see_t = 0;
        if (g->mind[me].rest_t > 0) g->mind[me].rest_t--;

        if (g->mind[me].burst_t > 0) {          /* holding the trigger */
            g->mind[me].burst_t--;
            out->attack = 1;
        } else if (g->mind[me].see_t > 18 && g->mind[me].rest_t == 0 && fabsf(turn) < 0.35f &&
                   game_rand(g, melee ? 6 : 14) == 0) {
            out->attack = !p->prev_attack;
            if (autom) g->mind[me].burst_t = 10 + game_rand(g, 20);
            g->mind[me].rest_t = (p->weapon ? 30 : 16) + game_rand(g, 40);
        }
    } else {
        g->mind[me].see_t = g->mind[me].burst_t = 0;
    }
}
