/* Runs the game logic on a normal computer (no PS3 needed). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "render.h"
#include "menu.h"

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

static void teleport(int i, float x, float y)
{
    Player *p = &g.pl[i];
    int k;
    p->x = x; p->y = y;
    game_pose(p, p->p);
    for (k = 0; k < NPOINTS; k++) p->old[k] = p->p[k];
}

static void all_human(void)
{
    int i;
    memset(in, 0, sizeof(in));
    for (i = 0; i < NPLAYERS; i++) in[i].human = 1;
    game_init(&g);
    g.count = 0;
    g.drop_timer = 1000000;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    int i, k, f, rounds = 0, armed = 0, shots = 0, wins[NPLAYERS] = { 0 };
    int down[NPLAYERS] = { 0 };

    all_human();                                /* jump reaches the ledges */
    teleport(2, -360, 300); run(20);
    in[2].jump = 1; run(70);
    assert(g.pl[2].grounded && g.pl[2].y == 150);

    all_human();                                /* pick up, shoot, hurt */
    teleport(2, -100, 300); teleport(3, 150, 300);
    g.drop[0] = (Drop){ .type = W_PISTOL, .ammo = 7, .age = 30, .x = -100, .y = 300 };
    run(2);
    assert(g.pl[2].weapon == W_PISTOL);
    run(20);
    in[2].ax = 1; in[2].attack = 1; run(1); in[2].attack = 0; run(20);
    assert(g.pl[3].hp == 73 && g.pl[2].ammo == 6);

    all_human();                                /* a hit disarms */
    teleport(2, -30, 300); teleport(3, 30, 300);
    g.pl[3].weapon = W_SHOTGUN; g.pl[3].ammo = 4;
    in[2].ax = 1; in[2].attack = 1; run(14);
    assert(g.pl[3].weapon == W_NONE && g.pl[3].ragdoll);

    all_human();                                /* shooting down breaks the floor */
    teleport(2, -60, 300); g.pl[2].weapon = W_PISTOL; g.pl[2].ammo = 7;
    in[2].ay = 1; in[2].attack = 1; run(80);
    for (k = 0, i = 0; i < g.nblocks; i++) k += g.block[i].hp <= 0;
    assert(k >= 1);

    all_human();                                /* a rocket clears the area */
    teleport(2, -100, 300); teleport(3, 130, 300);
    g.pl[2].weapon = W_ROCKET; g.pl[2].ammo = 3;
    in[2].ax = 1; in[2].attack = 1; run(40);
    assert(g.pl[3].hp < 60);

    all_human();                                /* wall jumps climb a tall side */
    teleport(0, -923, 420); g.pl[0].grounded = 0;
    for (k = 0, f = 0; f < 60; f++) {
        in[0].jump = f % 12 < 8; run(1);
        if (g.pl[0].y < 250) k = 1;
    }
    assert(k);
    teleport(0, -990, 420); g.pl[0].grounded = 0; g.pl[0].vy = 0;
    in[0].jump = 0; run(1); in[0].jump = 1; run(1);
    assert(g.pl[0].vy > 0);

    all_human();                                /* hit in mid air: control returns */
    teleport(2, -30, 120); teleport(3, 30, 120);
    g.pl[2].grounded = g.pl[3].grounded = 0;
    g.pl[2].vy = g.pl[3].vy = -6;
    in[2].ax = 1; in[2].attack = 1; run(14); in[2].attack = 0;
    assert(g.pl[3].ragdoll);
    run(30);
    assert(!g.pl[3].ragdoll);

    all_human();                                /* every new gun does something */
    for (k = W_SMG; k <= W_SNAKE; k++) {
        all_human();
        teleport(2, -100, 300); teleport(3, 90, 300);
        g.pl[2].weapon = k; g.pl[2].ammo = 3;
        in[2].ax = 1; in[2].ay = k == W_SMG ? 0 : -0.1f; in[2].attack = 1;
        run(200);
        assert(g.pl[3].hp < 100);
    }

    all_human();                                /* lava wins against anyone idle */
    g.round = STAGE_LAVA;
    game_next_round(&g);
    g.count = 0;
    run(2600);
    assert(g.round > STAGE_LAVA + 1 || g.pl[0].dead);

    all_human();                                /* snakes bite in the pit */
    g.round = STAGE_PIT;
    game_next_round(&g);
    g.count = 0;
    assert(g.stage == STAGE_PIT && g.nsnakes == 8);
    teleport(0, 0, PIT_FLOOR); run(400);
    assert(g.pl[0].hp < 100);

    all_human();                                /* a sword cuts, a black hole drags */
    teleport(2, -60, 300); teleport(3, 0, 300);
    g.pl[2].weapon = W_SWORD; g.pl[2].ammo = 14;
    in[2].ax = 1; in[2].attack = 1; run(3);
    assert(g.pl[3].hp < 100 && g.pl[2].ammo == 13);
    all_human();
    teleport(2, -300, 300); teleport(3, 60, 300);
    g.pl[2].weapon = W_HOLE; g.pl[2].ammo = 1;
    in[2].ax = 0.8f; in[2].ay = -0.6f; in[2].attack = 1; run(1); in[2].attack = 0;
    for (f = 0; f < 120 && g.hole.t == 0; f++) run(1);
    assert(g.hole.t > 0);
    run(30);
    assert(g.pl[3].ragdoll);

    all_human();                                /* the big ball: duck in a hole */
    g.round = STAGE_BOULDER;
    game_next_round(&g);
    g.count = 0;
    run(30);
    teleport(0, 0, GROUND_Y + 62); teleport(1, 150, GROUND_Y);
    teleport(2, 300, GROUND_Y + 62); teleport(3, -300, GROUND_Y + 62);
    in[0].down = in[3].down = 1;                 /* P3 stays standing */
    g.drop_timer = 1000000;
    run(BALL_FIRST + 420);
    assert(!g.pl[0].dead && !g.pl[3].dead);
    assert(g.pl[1].dead && g.pl[2].dead);

    all_human();                                /* spikes are not a floor */
    g.round = STAGE_SPIKES;
    game_next_round(&g);
    g.count = 0;
    teleport(0, 300, 300); g.pl[0].grounded = 0;
    run(120);
    assert(g.pl[0].dead);

    all_human();                                /* every stage: a safe start */
    for (k = 0; k < NSTAGES; k++) {
        all_human();
        g.round = k;
        game_next_round(&g);
        g.count = 0;
        g.drop_timer = 1000000;
        run(140);
        for (i = 0; i < NPLAYERS; i++) {
            if (g.pl[i].dead) printf("unsafe spawn: stage %d p%d x %.0f y %.0f\n", k, i, g.pl[i].x, g.pl[i].y);
            assert(!g.pl[i].dead);
        }
    }

    all_human();                                /* last one standing wins */
    for (i = 1; i < NPLAYERS; i++) teleport(i, 0, KILL_Y + 60);
    run(2);
    assert(g.winner == 0 && g.pl[0].score == 1);
    run(300);
    assert(g.round == 2 && g.stage == STAGE_CRATES && !g.pl[1].dead);

    all_human();                                /* nobody dies just by spawning */
    for (f = 1; f < 40; f++) {
        for (i = 1; i < NPLAYERS; i++) teleport(i, 0, KILL_Y + 60);
        run(260);
        assert(g.over_t == 0);
        g.drop_timer = 1000000;
        g.count = 0;
        run(45);
        for (i = 0; i < NPLAYERS; i++) {
            if (g.pl[i].dead) printf("spawn death: stage %d p%d x %.0f y %.0f laser %d\n", g.stage, i, g.pl[i].x, g.pl[i].y, g.laser_t);
            assert(!g.pl[i].dead);
        }
    }

    {                                           /* the menu room leads into a match */
        static Menu m;
        MenuInput none, press, ok = { .ok = 1 }, down = { .down = 1 }, start = { .start = 1 },
                  back = { .back = 1 };
        Input play = { 0 };
        Surface s = { malloc(W * H * 4), W, H };
        int step;
        memset(&none, 0, sizeof(none));
        play.human = 1;
        menu_init(&m);
        assert(m.screen == SCREEN_ROOM);
        /* walk to the wardrobe: Cross opens it without a jump, Circle leaves */
        for (step = 0; step < 600; step++) {
            float aim = CLOSET_X - m.room.pl[0].x - m.room.pl[0].vx * 9;
            play.move = aim > 8 ? 1.0f : aim < -8 ? -1.0f : 0.0f;
            menu_update(&m, &none, &play, &g);
            menu_render(&s, &m, &g);
        }
        play.move = 0; play.jump = 1;
        menu_update(&m, &ok, &play, &g);
        assert(m.screen == SCREEN_LOBBY && m.room.pl[0].grounded);
        play.jump = 0;
        menu_update(&m, &back, &play, &g);
        assert(m.screen == SCREEN_ROOM);
        /* Start opens the menu; exit asks first */
        menu_update(&m, &start, &play, &g);
        assert(m.screen == SCREEN_HOME);
        m.row = 2; menu_update(&m, &ok, &play, &g);
        assert(m.screen == SCREEN_EXIT);
        menu_update(&m, &back, &play, &g);
        menu_update(&m, &back, &play, &g);
        assert(m.screen == SCREEN_ROOM);
        {   /* the TV walks through the modes */
            menu_init(&m);
            m.tv_t = 100;
            m.room.pl[0].x = TV_X;
            m.room.pl[0].punch_t = 0;
            for (step = 0; step < 600 && m.mode == MODE_FIGHT; step++) {
                const Player *pl = &m.room.pl[0];
                float aim = TV_X - 40 - pl->x - pl->vx * 9;
                play.move = aim > 10 ? 1.0f : aim < -10 ? -1.0f : 0.0f;
                play.jump = fabsf(aim) < 40 && step % 50 < 22;
                play.dash = !pl->grounded && step % 50 >= 8 && step % 50 < 14;
                menu_update(&m, &none, &play, &g);
                menu_render(&s, &m, &g);
            }
            assert(m.mode == MODE_SURVIVE);
            memset(&play, 0, sizeof(play));
            play.human = 1;
        }
        /* jump by the bag and kick it: the match starts */
        menu_init(&m);
        for (step = 0; step < 900 && m.screen != SCREEN_GAME; step++) {
            const Player *pl = &m.room.pl[0];
            float aim = BAG_X - 40 - pl->x - pl->vx * 9;
            play.move = aim > 10 ? 1.0f : aim < -10 ? -1.0f : 0.0f;
            play.jump = fabsf(aim) < 40 && step % 50 < 22;
            play.dash = !pl->grounded && step % 50 >= 8 && step % 50 < 14;
            menu_update(&m, &none, &play, &g);
            menu_render(&s, &m, &g);
        }
        assert(m.screen == SCREEN_GAME);
        memset(&play, 0, sizeof(play));
        play.human = 1;
        menu_init(&m);
        m.screen = SCREEN_LOBBY; m.row = 4;
        for (step = 0; step < 12; step++) {             /* walk every row */
            menu_update(&m, &down, &play, &g);
            menu_render(&s, &m, &g);
        }
        memset(&press, 0, sizeof(press));
        press.right = 1;
        for (step = 0; step < 20; step++) {             /* colours stay unique */
            menu_update(&m, &press, &play, &g);
            for (i = 0; i < NPLAYERS; i++)
                for (k = i + 1; k < NPLAYERS; k++) assert(m.color[i] != m.color[k]);
        }
        m.fighters = 2;
        m.screen = SCREEN_STARTING; m.start_t = START_TIME - 1;
        menu_update(&m, &none, &play, &g);
        assert(m.screen == SCREEN_GAME && g.fighters == 2 && g.pl[3].out);
        memset(in, 0, sizeof(in));
        run(3000);
        assert(g.pl[2].score == 0 && g.pl[3].score == 0 && g.round > 1);
        menu_update(&m, &start, &play, &g);
        assert(m.screen == SCREEN_PAUSE);
        render_game(&s, &g);
        menu_render(&s, &m, &g);
        m.row = 2;
        menu_update(&m, &ok, &play, &g);
        assert(m.screen == SCREEN_ROOM);
        free(s.px);
        if (dir) {                                      /* pictures of the menus */
            static const int SHOT[] = { SCREEN_ROOM, SCREEN_HOME, SCREEN_LOBBY, SCREEN_OPTIONS };
            int n;
            for (n = 0; n < 4; n++) {
                char path[512];
                Surface v = { malloc(W * H * 4), W, H };
                FILE *out;
                int q;
                menu_init(&m);
                if (n == 0) { m.room.pl[0].x = 330; m.closet_open = 16; game_pose(&m.room.pl[0], m.room.pl[0].p); }
                m.screen = SHOT[n]; m.row = n == 2 ? 4 : 0;
                menu_render(&v, &m, &g);
                snprintf(path, sizeof(path), "%s/0_menu%d.ppm", dir, n);
                out = fopen(path, "wb");
                fprintf(out, "P6 %d %d 255\n", W, H);
                for (q = 0; q < W * H; q++) {
                    fputc(v.px[q] >> 16 & 255, out);
                    fputc(v.px[q] >> 8 & 255, out);
                    fputc(v.px[q] & 255, out);
                }
                fclose(out);
                free(v.px);
            }
        }
    }

    all_human();                                /* ducking lets bullets pass */
    teleport(2, -100, 300); teleport(3, 150, 300);
    g.pl[2].weapon = W_PISTOL; g.pl[2].ammo = 7;
    in[3].down = 1; run(30);
    in[2].ax = 1; in[2].attack = 1; run(1); in[2].attack = 0; run(20);
    assert(g.pl[3].hp == 100);

    all_human();                                /* walking into a crate shoves it */
    g.round = STAGE_CRATES;
    game_next_round(&g);
    g.count = 0;
    g.drop_timer = 1000000;
    for (i = 0; i < g.nblocks && !(g.block[i].crate && g.block[i].hp > 0); i++) ;
    assert(i < g.nblocks);
    g.block[g.nblocks] = g.block[i];            /* a lone one in an aisle */
    i = g.nblocks++;
    g.block[i].crate = 1;
    g.block[i].x = g.block[i].hx = -150; g.block[i].y = g.block[i].hy = 360 - CRATE;
    teleport(0, -72, 360); g.pl[0].grounded = 1;
    in[0].move = -1; run(12);
    assert(g.block[i].x < -155 || g.block[i].hp <= 0);

    for (k = W_MINIGUN; k < NWEAPONS; k++) {    /* every new weapon hurts */
        all_human();
        g.drop_timer = 1000000;
        teleport(2, -100, 300); teleport(3, k == W_HAMMER || k == W_STICK ? -40 : 110, 300);
        g.pl[2].weapon = k; g.pl[2].ammo = 3;
        in[2].ax = 1; in[2].ay = k == W_BIGSNAKE ? -0.1f : 0; in[2].attack = 1;
        run(k == W_BIGSNAKE ? 2 : 6); in[2].attack = 0; run(240);
        if (g.pl[3].hp >= 100) printf("weapon %d did nothing\n", k);
        assert(g.pl[3].hp < 100);
    }

    all_human();                                /* the big snake can be shot dead */
    g.drop_timer = 1000000;
    teleport(2, -300, 300); teleport(3, 500, 300);
    g.pl[2].weapon = W_BIGSNAKE; g.pl[2].ammo = 1;
    in[2].ax = 1; in[2].ay = -0.1f; in[2].attack = 1; run(1); in[2].attack = 0;
    for (f = 0; f < 120 && g.nsnakes == 0; f++) run(1);
    assert(g.nsnakes == 1 && g.snake[0].big);
    for (f = 0; f < 600 && g.snake[0].hp > 0; f++) {
        g.pl[2].weapon = W_PISTOL; g.pl[2].ammo = 7;
        teleport(2, g.snake[0].x - 150, 300);
        in[2].ax = 1; in[2].ay = 0.25f; in[2].attack = f & 1;
        run(1);
    }
    assert(g.snake[0].hp <= 0);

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
            for (i = 0; i < NPOINTS; i++) assert(isfinite(p->p[i].x) && isfinite(p->p[i].y));
            assert(down[k] <= 400);
        }
        for (k = 0; k < MAX_BULLETS; k++) shots += g.bullet[k].life == 69;
        if (f == 200)  shot(dir, "1_ice");
        if (g.stage == STAGE_CRATES && g.laser_t == 12) {
            static int seen;
            if (!seen++) shot(dir, "4_laser");
        }
        if (dir && g.round >= 3) {
            static int taken;
            int live = 0, guns = 0;
            for (k = 0; k < MAX_BULLETS; k++) live += g.bullet[k].life > 0;
            for (k = 0; k < NPLAYERS; k++) guns += g.pl[k].weapon != W_NONE;
            if (!taken && live && guns > 1) { shot(dir, "2_fight"); taken = 1; }
        }
        if (dir && g.round >= 3) {
            static int seen[NSTAGES], wait;
            char name[32];
            wait = g.over_t ? 0 : wait + 1;
            if (!seen[g.stage] && wait > 300) {
                sprintf(name, "3_stage%d", g.stage);
                shot(dir, name);
                seen[g.stage] = 1;
            }
        }
    }
    printf("rounds %d, wins %d/%d/%d/%d, armed frames %d, pistol shots %d\n",
           rounds, wins[0], wins[1], wins[2], wins[3], armed, shots);
    assert(rounds > 20 && armed > 1000 && shots > 20);
    {   /* survival and green/red: computers play them to the end */
        static Game q;
        Surface s = { malloc(W * H * 4), W, H };
        Input none4[NPLAYERS];
        int col[4] = { 0, 1, 2, 3 }, mode, f, rounds, zaps, last = 0, dealt[8] = { 0 };
        memset(none4, 0, sizeof(none4));
        for (mode = MODE_SURVIVE; mode < NMODES; mode++) {
            game_init(&q);
            q.mode = mode;
            game_start(&q, 4, col);
            for (f = rounds = zaps = 0; f < (mode == MODE_RANDOM ? 90000 : 30000); f++) {
                int before = q.round, i;
                game_update(&q, none4, 1280, 720);
                if (f % 5 == 0) render_game(&s, &q);
                rounds += q.round != before;
                for (i = 0; i < NPLAYERS; i++) zaps += q.lights.zap[i].t == 23;
                assert(q.mode == mode);
                for (i = 0; i < NPLAYERS; i++)
                    assert((q.rule != MODE_SURVIVE && q.rule != MODE_LIGHTS) || q.pl[i].weapon == W_NONE);
                if (mode == MODE_RANDOM && q.round != before) {
                    dealt[q.rule]++;
                    if (q.rule != MODE_FIGHT) assert(last == MODE_FIGHT);   /* never back to back */
                    last = q.rule;
                }
            }
            printf("mode %d: %d rounds, %d zaps\n", mode, rounds, zaps);
            assert(rounds > 2);
        }
        printf("random: fight %d, survive %d, lights %d, blast %d, dragon %d\n", dealt[MODE_FIGHT],
               dealt[MODE_SURVIVE], dealt[MODE_LIGHTS], dealt[RULE_BLAST], dealt[RULE_DRAGON]);
        assert(dealt[MODE_SURVIVE] && dealt[MODE_LIGHTS] && dealt[RULE_BLAST] && dealt[RULE_DRAGON]);
    }
    printf("all tests passed\n");
    return 0;
}
