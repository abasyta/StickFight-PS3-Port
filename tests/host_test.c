/* Runs the game logic on a normal computer (no PS3 needed). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "render.h"

#define W 1280
#define H 720

static Game g;
static Input in[NPLAYERS];

static void run(int frames)
{
    while (frames--) game_update(&g, in, W, H);
}

static void shot(const char *dir, const char *name)
{
    char path[512];
    Surface s = { malloc(W * H * 4), W, H };
    FILE *f;
    int i;
    render_game(&s, &g);
    if (dir) {
        snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
        f = fopen(path, "wb");
        assert(f);
        fprintf(f, "P6 %d %d 255\n", W, H);
        for (i = 0; i < W * H; i++) {
            fputc(s.px[i] >> 16 & 255, f);
            fputc(s.px[i] >> 8 & 255, f);
            fputc(s.px[i] & 255, f);
        }
        fclose(f);
    }
    free(s.px);
}

static void all_human(void)
{
    int i;
    memset(in, 0, sizeof(in));
    for (i = 0; i < NPLAYERS; i++) in[i].human = 1;
    game_init(&g);
    g.drop_timer = 1000000;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    int i, k, f, rounds = 0, armed = 0, shots = 0, wins[NPLAYERS] = { 0 };
    int down[NPLAYERS] = { 0 };

    all_human();                                /* jump reaches the ledges */
    g.pl[2].x = -360; run(5);
    in[2].jump = 1; run(60);
    assert(g.pl[2].grounded && g.pl[2].y == 130);

    all_human();                                /* pick up, shoot, hurt */
    g.pl[2].x = -100; g.pl[3].x = 150;
    g.drop[0] = (Drop){ W_PISTOL, 7, 30, -100, 300, 0, 0 };
    run(2);
    assert(g.pl[2].weapon == W_PISTOL);
    g.pl[2].dir = 1;
    run(15);
    in[2].attack = 1; run(1); in[2].attack = 0; run(20);
    assert(g.pl[3].hp == 66 && g.pl[2].ammo == 6);

    all_human();                                /* a hit disarms */
    g.pl[2].x = -30; g.pl[3].x = 30; g.pl[2].dir = 1;
    g.pl[3].weapon = W_SHOTGUN; g.pl[3].ammo = 4;
    in[2].attack = 1; run(12);
    assert(g.pl[3].weapon == W_NONE && g.pl[3].ragdoll);

    all_human();                                /* last one standing wins */
    for (i = 1; i < NPLAYERS; i++) g.pl[i].y = KILL_Y + 1;
    run(2);
    assert(g.winner == 0 && g.pl[0].score == 1);
    run(160);
    assert(g.round == 2 && !g.pl[1].dead);

    memset(in, 0, sizeof(in));                  /* four bots, long soak */
    game_init(&g);
    for (f = 0; f < 120000; f++) {
        int round = g.round, over = g.over_t;
        game_update(&g, in, W, H);
        if (over == 0 && g.over_t > 0 && g.winner >= 0) wins[g.winner]++;
        rounds += g.round != round;
        for (k = 0; k < NPLAYERS; k++) {
            const Player *p = &g.pl[k];
            armed += p->weapon != W_NONE;
            down[k] = p->ragdoll && !p->dead ? down[k] + 1 : 0;
            assert(isfinite(p->x) && isfinite(p->y));
            assert(down[k] <= 400);
        }
        for (k = 0; k < MAX_BULLETS; k++) shots += g.bullet[k].life == 69;
        if (f == 200)  shot(dir, "1_drop");
        if (dir && g.round >= 3) {
            static int taken;
            int live = 0, guns = 0;
            for (k = 0; k < MAX_BULLETS; k++) live += g.bullet[k].life > 0;
            for (k = 0; k < NPLAYERS; k++) guns += g.pl[k].weapon != W_NONE;
            if (!taken && live && guns > 1) { shot(dir, "2_fight"); taken = 1; }
        }
        if (g.over_t == 30) shot(dir, "3_win");
    }
    printf("rounds %d, wins %d/%d/%d/%d, armed frames %d, pistol shots %d\n",
           rounds, wins[0], wins[1], wins[2], wins[3], armed, shots);
    assert(rounds > 20 && armed > 1000 && shots > 20);
    printf("all tests passed\n");
    return 0;
}
