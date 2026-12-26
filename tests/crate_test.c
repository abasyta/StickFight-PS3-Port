/* Crates: stacks stand still, fall when undermined, and hold a fighter. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "game.h"

static Game g;
static Input in[NPLAYERS];

static void load(int stage)
{
    int i;
    game_init(&g);
    g.round = stage;
    game_next_round(&g);
    g.count = 0;
    for (i = 0; i < NPLAYERS; i++) { g.pl[i].dead = 1; in[i].human = 1; }
    g.over_t = 1;                       /* nothing ends the round */
}

static void run(int n)
{
    while (n--) { g.over_t = 1; g.drop_timer = 1000000; game_update(&g, in, 1280, 720); }
}

static int crates(int *loose)
{
    int i, n = 0;
    *loose = 0;
    for (i = 0; i < g.nblocks; i++) n += g.block[i].crate && g.block[i].hp > 0;
    for (i = 0; i < MAX_LOOSE; i++) *loose += g.loose[i].live;
    return n;
}

int main(void)
{
    static const int STAGE[2] = { STAGE_CRATES, STAGE_TOWERS };
    int s, i, k, loose, fails = 0, drops = 0;

    for (s = 0; s < 2; s++) {
        int before, after;
        load(STAGE[s]);
        before = crates(&loose);
        run(600);
        after = crates(&loose);
        printf("stage %d: %d crates, %d after waiting, %d loose\n", STAGE[s], before, after, loose);
        if (before != after || loose) fails++;

        /* kick out the whole bottom row: the rest must fall and come to rest */
        for (i = 0; i < g.nblocks; i++)
            if (g.block[i].crate && g.block[i].y > 420 - CRATE - 1) g.block[i].hp = 0;
        run(900);
        after = crates(&loose);
        printf("  undermined: %d standing, %d still loose\n", after, loose);
        if (loose || after == 0) fails++;
        for (i = 0; i < g.nblocks; i++)         /* none inside another */
            for (k = i + 1; k < g.nblocks; k++) {
                const Block *a = &g.block[i], *b = &g.block[k];
                if (a->hp <= 0 || b->hp <= 0 || !a->crate || !b->crate) continue;
                if (fabsf(a->x - b->x) < CRATE - 24 && fabsf(a->y - b->y) < CRATE - 24) {
                    printf("  overlap at %.0f %.0f\n", a->x, a->y);
                    fails++;
                }
            }
    }

    /* fighters dropped from any height land on the crates, never inside */
    for (i = -600; i <= 600; i += 12)
        for (k = 60; k <= 400; k += 68) {
            Player *p;
            int f, q;
            float top;
            load(STAGE_CRATES);
            p = &g.pl[0];
            p->dead = 0;
            top = game_floor_below(&g, (float)i, -100);
            p->x = (float)i; p->y = top - k; p->vx = p->vy = 0; p->grounded = 0;
            game_pose(p, p->p);
            for (q = 0; q < NPOINTS; q++) p->old[q] = p->p[q];
            drops++;
            for (f = 0; f < 90 && !p->grounded && !p->ragdoll; f++) run(1);
            if (p->y > 421) { fails++; printf("fell through at x %d h %d\n", i, k); }
        }
    printf("%d landings, %d failures\n", drops, fails);
    return fails != 0;
}
