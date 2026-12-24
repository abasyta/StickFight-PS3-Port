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

    if (fabsf(dx) > (enemy >= 0 ? (p->weapon ? 260 : 55) : 8))
        out->move = dx > 0 ? 1.0f : -1.0f;
    else if (enemy >= 0 && (dx > 0 ? 1 : -1) != p->dir)
        out->move = dx > 0 ? 0.3f : -0.3f;              /* turn to face */

    /* getting between levels: floor (300), side ledges (130), top ledge (-40) */
    if (p->grounded && dy < -60) {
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

    /* never stroll off the stage */
    if (p->grounded && out->move != 0 &&
        game_floor_below(p->x + (out->move > 0 ? 45 : -45), p->y - 2) >= KILL_Y)
        out->move = 0;

    /* falling with nothing below: steer back to the middle */
    if (!p->grounded && game_floor_below(p->x, p->y - 2) >= KILL_Y)
        out->move = p->x > 0 ? -1.0f : 1.0f;

    /* a human can dodge: bots hesitate before they shoot or swing */
    if (enemy >= 0 && fabsf(dy) < 55 && dx * p->dir > 0) {
        if (p->weapon != W_NONE)
            out->attack = game_rand(g, 22) == 0;
        else if (fabsf(dx) < 75)
            out->attack = !p->prev_attack && game_rand(g, 10) == 0;
    }
}
