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
    if (p->hang) {                      /* climb after a short breath */
        out->jump = !p->prev_jump && game_rand(g, 10) == 0;
        return;
    }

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

    if (fabsf(dx) > (enemy >= 0 ? (p->weapon ? 260 : 55) : 8))
        out->move = dx > 0 ? 1.0f : -1.0f;
    else if (enemy >= 0 && (dx > 0 ? 1 : -1) != p->dir)
        out->move = dx > 0 ? 0.3f : -0.3f;              /* turn to face */

    /* getting between levels: floor (300), side ledges (130), top ledge (-40) */
    if (g->stage == STAGE_PIT && p->y > 300 && (p->weapon != W_NONE || p->hp < 60)) {
        out->move = p->x < 0 ? -1.0f : 1.0f;        /* run for the wall and climb */
        if (fabsf(p->x) > 230) out->jump = !p->prev_jump || p->vy < 0;
    } else if (g->stage == STAGE_LAVA) {
        /* head for the next ledge up once the lava gets close */
        if (g->lava - p->y < 200 || dy < -60) {
            float best_x = 0, best_y = -1e9f;
            for (i = 3; i < g->nblocks; i++) {
                const Block *b = &g->block[i];
                float cx = b->x + b->w / 2;
                if (b->hp > 0 && b->y < p->y - 40 && b->y > best_y &&
                    fabsf(cx - p->x) < 420) { best_y = b->y; best_x = cx; }
            }
            if (best_y > -1e8f) {
                if (fabsf(best_x - p->x) > 40) out->move = best_x > p->x ? 1.0f : -1.0f;
                if (p->grounded && fabsf(best_x - p->x) < 170) out->jump = !p->prev_jump;
            }
        }
    } else if (g->stage >= STAGE_PIT) {
        if (p->grounded && dy < -60 && game_rand(g, 8) == 0) out->jump = 1;
    } else if (p->grounded && dy < -60) {
        if (p->y > 200) {                       /* floor -> nearest side ledge */
            float goal = tx < 0 ? -340.0f : 340.0f;
            if (fabsf(goal - p->x) > 70)
                out->move = goal > p->x ? 1.0f : -1.0f;
            else
                out->jump = game_rand(g, 6) == 0;
        } else {                                /* side ledge -> top ledge */
            out->move = p->x > 0 ? -1.0f : 1.0f;
            if (fabsf(p->x) < 300)
                out->jump = 1;
        }
    } else if (p->grounded && dy > 60 && p->y < 250) {
        /* step off the ledge we are standing on */
        if (p->y < 50) out->move = p->x >= 0 ? 1.0f : -1.0f;
        else           out->move = p->x > 0 ? -1.0f : 1.0f;
    } else if (!p->grounded && dy < -20) {
        out->move = p->y > 140 ? 0.0f : (p->x > 0 ? -1.0f : 1.0f);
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

    /* a human can dodge: bots hesitate, and their aim wobbles */
    if (enemy >= 0) {
        float ex = dx, ey = g->pl[enemy].p[P_CHEST].y - (p->y - 80 * PS);
        float dist = sqrtf(ex * ex + ey * ey) + 0.01f;
        if (p->weapon != W_NONE) {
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
