/* PS3 entry point: video, controllers and the frame loop (PSL1GHT). */
#include <malloc.h>
#include <string.h>
#include <unistd.h>
#include <altivec.h>
#include <ppu-types.h>
#include <lv2/systime.h>
#include <sysutil/video.h>
#include <sysutil/sysutil.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>
#include <io/pad.h>

#include "game.h"
#include "render.h"
#include "audio.h"
#include "menu.h"

#define CB_SIZE   0x100000
#define HOST_SIZE (32 * 1024 * 1024)

static volatile int running = 1;

static void on_system_event(u64 status, u64 param, void *user)
{
    (void)param; (void)user;
    if (status == SYSUTIL_EXIT_GAME)
        running = 0;
}

static gcmContextData *init_video(u32 *buf_off, u32 **buf, int *w, int *h)
{
    gcmContextData *ctx = NULL;
    videoState state;
    videoResolution res;
    videoConfiguration cfg;
    void *host = memalign(1024 * 1024, HOST_SIZE);
    int i, mode;

    if (!host) return NULL;
    rsxInit(&ctx, CB_SIZE, HOST_SIZE, host);
    if (!ctx) return NULL;
    if (videoGetState(0, 0, &state) != 0 || state.state != 0) return NULL;
    mode = state.displayMode.resolution;
    if (videoGetResolutionAvailability(0, VIDEO_RESOLUTION_720,
                                       VIDEO_ASPECT_AUTO, 0) > 0)
        mode = VIDEO_RESOLUTION_720;     /* fewer pixels for the CPU to draw */
    if (videoGetResolution(mode, &res) != 0) return NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.resolution = mode;
    cfg.format = VIDEO_BUFFER_FORMAT_XRGB;
    cfg.pitch = res.width * sizeof(u32);
    cfg.aspect = state.displayMode.aspect;
    if (videoConfigure(0, &cfg, NULL, 0) != 0) return NULL;
    gcmSetFlipMode(GCM_FLIP_VSYNC);

    for (i = 0; i < 2; i++) {
        buf[i] = (u32 *)rsxMemalign(64, res.width * res.height * sizeof(u32));
        if (!buf[i]) return NULL;
        rsxAddressToOffset(buf[i], &buf_off[i]);
        if (gcmSetDisplayBuffer(i, buf_off[i], res.width * sizeof(u32),
                                res.width, res.height) != 0)
            return NULL;
    }
    *w = res.width;
    *h = res.height;
    gcmResetFlipStatus();
    return ctx;
}

static void flip(gcmContextData *ctx, int id)
{
    __sync_synchronize();               /* finish CPU pixel writes first */
    if (gcmSetFlip(ctx, id) == 0) {
        rsxFlushBuffer(ctx);
        gcmSetWaitFlip(ctx);
    }
}

static void wait_flip(void)
{
    while (gcmGetFlipStatus() != 0)
        usleep(200);
    gcmResetFlipStatus();
}

/* Video memory is slow to write: move 64 bytes at a time with AltiVec. */
static void copy_frame(u32 *dst, const u32 *src, int bytes)
{
    const unsigned char *a = (const unsigned char *)src;
    unsigned char *b = (unsigned char *)dst;
    int i;
    for (i = 0; i + 64 <= bytes; i += 64) {
        __vector unsigned char v0 = vec_ld(i, a), v1 = vec_ld(i + 16, a);
        __vector unsigned char v2 = vec_ld(i + 32, a), v3 = vec_ld(i + 48, a);
        vec_st(v0, i, b); vec_st(v1, i + 16, b);
        vec_st(v2, i + 32, b); vec_st(v3, i + 48, b);
    }
    if (i < bytes) memcpy(b + i, a + i, bytes - i);
}

static float stick(unsigned int v)
{
    float f = ((int)v - 128) / 127.0f;
    if (f > -0.2f && f < 0.2f) return 0;
    f = f > 0 ? (f - 0.2f) / 0.75f : (f + 0.2f) / 0.75f;    /* from a crawl up */
    return f < -1 ? -1 : f > 1 ? 1 : f;
}

/* Each port is read once per frame: a second read would report nothing new.
   ioPadGetData gives len == 0 when nothing changed, so keep the last state. */
static padData pads[NPLAYERS];
static int plugged[NPLAYERS];

static void poll_pads(void)
{
    padInfo info;
    padData data;
    int i;

    ioPadGetInfo(&info);
    for (i = 0; i < NPLAYERS; i++) {
        plugged[i] = info.status[i] != 0;
        if (!plugged[i])
            memset(&pads[i], 0, sizeof(pads[i]));
        else if (ioPadGetData(i, &data) == 0 && data.len > 0)
            pads[i] = data;
    }
}

/* Controller 1 drives the menus: report only new presses. */
static void read_menu(MenuInput *mi)
{
    static int prev[7];
    const padData held = pads[0];
    int now[7], i;

    memset(mi, 0, sizeof(*mi));
    if (!plugged[0]) return;
    now[0] = held.BTN_UP || (held.len && held.ANA_L_V < 48);
    now[1] = held.BTN_DOWN || (held.len && held.ANA_L_V > 208);
    now[2] = held.BTN_LEFT || (held.len && held.ANA_L_H < 48);
    now[3] = held.BTN_RIGHT || (held.len && held.ANA_L_H > 208);
    now[4] = held.BTN_CROSS;
    now[5] = held.BTN_CIRCLE;
    now[6] = held.BTN_START;
    for (i = 0; i < 7; i++) {
        int edge = now[i] && !prev[i];
        prev[i] = now[i];
        ((int *)mi)[i] = edge;
    }
    {   /* every controller dresses its own fighter in the lobby */
        static int was[NPLAYERS][2];
        for (i = 0; i < NPLAYERS; i++) {
            int t = plugged[i] && pads[i].BTN_TRIANGLE, q = plugged[i] && pads[i].BTN_SQUARE;
            mi->hat[i] = t && !was[i][0];
            mi->face[i] = q && !was[i][1];
            was[i][0] = t; was[i][1] = q;
        }
    }
}

static void read_pads(Input in[NPLAYERS], Game *game, const int want[NPLAYERS])
{
    /* Seats set to human in the lobby follow their controller; the game plays
       the rest, and covers a human seat until its controller is there. */
    static Input last[NPLAYERS];
    static int select_held;
    int i;

    for (i = 0; i < NPLAYERS; i++) {
        if (!plugged[i]) {
            memset(&last[i], 0, sizeof(last[i]));
        } else {
            const padData data = pads[i];
            last[i].human = 1;
            if (data.len > 0) {
                if (game && data.BTN_SELECT && !select_held)
                    game_next_round(game);          /* skip to the next stage */
                if (i == 0) select_held = data.BTN_SELECT;
                float m = stick(data.ANA_L_H);
                float ax = stick(data.ANA_R_H), ay = stick(data.ANA_R_V);
                if (data.BTN_LEFT)  m = -1;
                if (data.BTN_RIGHT) m = 1;
                if (ax == 0 && ay == 0) {       /* no right stick: aim with the left */
                    ax = m;
                    ay = stick(data.ANA_L_V);
                    if (data.BTN_UP)   ay = -1;
                    if (data.BTN_DOWN) ay = 1;
                }
                last[i].move = m;
                last[i].down = data.BTN_DOWN || data.BTN_L2 || stick(data.ANA_L_V) > 0.7f;
                last[i].ax = ax;
                last[i].ay = ay;
                last[i].jump = data.BTN_CROSS || data.BTN_L1;
                last[i].attack = data.BTN_SQUARE || data.BTN_R1;
                last[i].dash = data.BTN_CIRCLE;
                last[i].toss = data.BTN_TRIANGLE;
            }
        }
        in[i] = last[i];
        if (!want[i]) memset(&in[i], 0, sizeof(in[i]));
    }
}

int main(void)
{
    gcmContextData *ctx;
    u32 off[2], *buf[2], *canvas;
    int w, h, cur = 0;
    static Game game;
    static Menu menu;
    Input in[NPLAYERS];
    s64 last;

    ctx = init_video(off, buf, &w, &h);
    if (!ctx) return 1;
    ioPadInit(7);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, on_system_event, NULL);
    game_init(&game);
    game.seed = (uint32_t)sysGetSystemTime() | 1;   /* never the same order twice */
    menu_init(&menu);
    audio_start();
    canvas = (u32 *)memalign(128, w * h * sizeof(u32));
    if (!canvas) return 1;

    memset(buf[1], 0, w * h * sizeof(u32));
    flip(ctx, 1);
    last = sysGetSystemTime();
    int splash = SPLASH_TIME;           /* who made this */

    while (running) {
        Surface s;
        sysUtilCheckCallback();
        {
            MenuInput mi;
            unsigned int sfx;
            int was = menu.screen;

            /* One step per 1/60 s of real time. A slow picture takes two or
               three steps, so the fight never turns into slow motion. */
            s64 now = sysGetSystemTime();
            int steps = (int)((now - last + 8333) / 16667), k;
            last = now;
            if (steps < 1) steps = 1;
            if (steps > 3) steps = 3;

            poll_pads();
            read_menu(&mi);
            memcpy(menu.plugged, plugged, sizeof(plugged));
            read_pads(in, was == SCREEN_GAME ? &game : NULL, menu.human);
            sfx = 0;
            if (splash > 0) {
                splash = mi.ok || mi.start ? 0 : splash - steps;
                memset(&mi, 0, sizeof(mi));
                steps = 0;
            }
            for (k = 0; k < steps && menu.screen != SCREEN_QUIT; k++) {
                was = menu.screen;
                sfx |= menu_update(&menu, &mi, &in[0], &game);
                if (menu.screen == SCREEN_GAME && was == SCREEN_GAME) {
                    game_update(&game, in, w, h);
                    sfx |= game.sfx;
                }
                memset(&mi, 0, sizeof(mi));    /* a press counts once */
            }
            if (menu.screen == SCREEN_QUIT) break;
            audio_set(menu.music, menu.sfx);
            audio_tune(menu.screen == SCREEN_LOBBY);
            audio_update(sfx);

            /* draw in main memory (blending needs reads), then copy to video */
            s.px = canvas;
            s.w = w;
            s.h = h;
            if (menu.screen == SCREEN_GAME || menu.screen == SCREEN_PAUSE)
                render_game(&s, &game);
            menu_render(&s, &menu, &game);
            if (splash > 0) render_splash(&s, SPLASH_TIME - splash);
        }

        wait_flip();
        copy_frame(buf[cur], canvas, w * h * sizeof(u32));
        flip(ctx, cur);
        cur ^= 1;
    }

    gcmSetWaitFlip(ctx);
    rsxFinish(ctx, 1);
    audio_stop();
    ioPadEnd();
    return 0;
}
