/* Runs the game logic on a normal computer (no PS3 needed). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    float x, z;
    int i, k;

    game_init(&g);
    run(120);
    assert(g.pl[0].grounded && g.pl[0].y == 300);
    shot(dir, "1_start");

    x = g.pl[0].x;                              /* walking */
    in[0].move = 1; run(20); in[0].move = 0;
    assert(g.pl[0].x > x + 80);

    in[0].jump = 1; run(10);                    /* jumping */
    assert(!g.pl[0].grounded && g.pl[0].y < 200);
    in[0].jump = 0; run(90);
    assert(g.pl[0].grounded);

    g.pl[0].x = -40; g.pl[1].x = 20; g.pl[0].dir = 1;   /* punch */
    in[0].punch = 1; run(12); in[0].punch = 0;
    assert(g.pl[1].ragdoll);
    run(12);
    shot(dir, "2_ragdoll");
    run(300);
    assert(!g.pl[1].ragdoll && g.pl[1].grounded);

    z = g.cam.zoom;                             /* camera zooms out */
    g.pl[0].x = -500; g.pl[1].x = 500; run(200);
    assert(g.cam.zoom < z);
    shot(dir, "3_apart");

    in[1].move = 1; run(150); in[1].move = 0;   /* fall out and respawn */
    printf("fall-out score: %d\n", g.pl[0].score);
    assert(g.pl[0].score >= 1);

    game_init(&g);                              /* random input stress */
    int down[NPLAYERS] = { 0 };
    srand(1);
    for (i = 0; i < 200000; i++) {
        if (i % 15 == 0)
            for (k = 0; k < NPLAYERS; k++) {
                in[k].move = (float)(rand() % 3 - 1);
                in[k].jump = rand() % 3 == 0;
                in[k].punch = rand() % 3 == 0;
            }
        game_update(&g, in, W, H);
        for (k = 0; k < NPLAYERS; k++) {
            assert(isfinite(g.pl[k].x) && isfinite(g.pl[k].y));
            down[k] = g.pl[k].ragdoll ? down[k] + 1 : 0;
            assert(down[k] <= 241);             /* nobody stays down forever */
        }
    }
    printf("all tests passed (scores %d-%d)\n", g.pl[0].score, g.pl[1].score);
    return 0;
}
