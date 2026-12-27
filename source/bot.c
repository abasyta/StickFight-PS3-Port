/* Computer fighters: grab a gun if there is one, otherwise go and hit someone. */
#include <math.h>
#include <string.h>
#include "game.h"

void bot_think(Game *g, int me, Input *out)
{
    Player *p = &g->pl[me];
    float tx = 0, ty = p->y, best = 1e9f, dx, dy;
    int i, enemy = -1, fetching = 0;

    memset(out, 0, sizeof(*out));
    if (p->ragdoll) return;
    if (p->weapon == W_NONE) {
        for (i = 0; i < MAX_DROPS; i++) {
            const Drop *d = &g->drop[i];
            float dist;
            if (d->type == W_NONE || d->y < -250) continue;
            dist = fabsf(d->x - p->x) + fabsf(d->y - p->y);
            if (dist < best) { best = dist; tx = d->x; ty = d->y; fetching = 1; }
        }
    }
    if (!fetching) {
        for (i = 0; i < NPLAYERS; i++) {
            const Player *o = &g->pl[i];
            float dist;
            if (i == me || o->dead) continue;
            dist = fabsf(o->x - p->x) + fabsf(o->y - p->y);
            if (dist < best) { best = dist; tx = o->x; ty = o->y; enemy = i; }
        }
        if (enemy < 0) return;
    }

    dx = tx - p->x;
    dy = ty - p->y;
    if (dx > 45) out->move = 1;
    else if (dx < -45) out->move = -1;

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

    /* a human can dodge: bots hesitate, and their aim wobbles */
    if (enemy >= 0) {
        float ex = dx, ey = g->pl[enemy].p[P_CHEST].y - (p->y - 80 * PS);
        float dist = sqrtf(ex * ex + ey * ey) + 0.01f;
        if (p->weapon == W_SWORD || p->weapon == W_HAMMER || p->weapon == W_SPEAR) {
            out->ax = ex / dist;
            out->ay = ey / dist;
            if (dist < 100)
                out->attack = game_rand(g, 8) == 0;
        } else if (p->weapon != W_NONE) {
            out->ax = ex / dist + (game_rand(g, 21) - 10) * 0.012f;
            out->ay = ey / dist + (game_rand(g, 21) - 10) * 0.012f;
            if (dist < 620)
                out->attack = game_rand(g, 26) == 0;
        } else if (dist < 80 * PS) {
            out->ax = ex / dist;
            out->ay = ey / dist;
            out->attack = !p->prev_attack && game_rand(g, 9) == 0;
        }
    }
}
