/* Nothing may fall through a crate: drop a fighter on one in many ways. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game.h"

int main(void)
{
    static Game g;
    static Input in[NPLAYERS];
    static const float ANG[] = { 0, 0.2f, 0.45f, 0.78f, 1.1f, 1.4f, -0.3f, -0.7f };
    int a, off, h, k, f, tries = 0, through = 0, i;

    for (i = 0; i < NPLAYERS; i++) in[i].human = 1;
    for (a = 0; a < 8; a++)
    for (off = -52; off <= 52; off += 4)
    for (h = 20; h <= 260; h += 30) {
        Player *p;
        Crate *c;
        int landed = 0;
        game_init(&g);
        g.round = 1;                            /* next round: crate stage */
        for (i = 1; i < NPLAYERS; i++) g.pl[i].dead = 1;
        g.over_t = 1000;
        g.count = 0;
        game_update(&g, in, 1280, 720);
        g.drop_timer = 1000000;
        g.count = 0;
        c = &g.crate[3];
        c->ang = ANG[a];
        p = &g.pl[0];
        p->x = c->x + off; p->y = c->y - 80 - h; p->vx = p->vy = 0;
        p->grounded = 0;
        game_pose(p, p->p);
        for (k = 0; k < NPOINTS; k++) p->old[k] = p->p[k];
        tries++;
        for (f = 0; f < 60 && !landed; f++) {
            game_update(&g, in, 1280, 720);
            landed = p->grounded || p->ragdoll;
            /* feet deep inside the crate, or already under it */
            if (p->y > c->y + 20 && fabsf(p->x - c->x) < 40) break;
        }
        if (!landed) through++;
    }
    /* a jump that arrives slightly low, sideways, onto a turning crate */
    for (a = 0; a < 8; a++)
    for (off = -1; off <= 1; off += 2)
    for (h = 2; h <= 30; h += 4)
    for (k = -2; k <= 2; k++) {
        Player *p;
        Crate *c;
        int j;
        game_init(&g);
        g.round = 1;
        for (i = 1; i < NPLAYERS; i++) g.pl[i].dead = 1;
        g.over_t = 1000;
        g.count = 0;
        game_update(&g, in, 1280, 720);
        g.drop_timer = 1000000;
        g.count = 0;
        c = &g.crate[3];
        c->ang = ANG[a];
        c->av = k * 0.05f;
        p = &g.pl[0];
        p->x = c->x - off * 74;
        p->y = game_crate_top(c, c->x - off * 40, 0) + h;
        p->vx = off * 7.0f; p->vy = 1; p->grounded = 0;
        game_pose(p, p->p);
        for (j = 0; j < NPOINTS; j++) p->old[j] = p->p[j];
        in[0].move = (float)off;
        tries++;
        game_update(&g, in, 1280, 720);
        for (f = 0; f < 8 && !p->grounded; f++) game_update(&g, in, 1280, 720);
        in[0].move = 0;
        /* bouncing off the side is fine; sinking into or through it is not */
        if (!p->grounded && fabsf(p->x - c->x) < c->size / 2 + 14) {
            through++;
            if (through < 9) printf("fail ang %.2f side %d low %d spin %d: x %.0f y %.0f crate %.0f %.0f\n", ANG[a], off, h, k, p->x - c->x, p->y - c->y, c->x, c->y);
        }
    }

    printf("crate landings: %d tries, %d fell through\n", tries, through);
    return through != 0;
}
