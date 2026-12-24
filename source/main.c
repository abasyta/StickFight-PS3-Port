/* PS3 entry point: video, controllers and the frame loop (PSL1GHT). */
#include <malloc.h>
#include <string.h>
#include <unistd.h>
#include <ppu-types.h>
#include <sysutil/video.h>
#include <sysutil/sysutil.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>
#include <io/pad.h>

#include "game.h"
#include "render.h"
#include "audio.h"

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

static float stick(unsigned int v)
{
    float f = ((int)v - 128) / 127.0f;
    if (f > -0.25f && f < 0.25f) return 0;
    return f < -1 ? -1 : f > 1 ? 1 : f;
}

/* A port with a controller is a human; the rest are played by the game. */
static void read_pads(Input in[NPLAYERS], Game *game)
{
    /* ioPadGetData reports len == 0 when nothing changed, so keep state */
    static Input last[NPLAYERS];
    static int select_held;
    padInfo info;
    padData data;
    int i;

    ioPadGetInfo(&info);
    for (i = 0; i < NPLAYERS; i++) {
        if (!info.status[i]) {
            memset(&last[i], 0, sizeof(last[i]));
        } else {
            last[i].human = 1;
            if (ioPadGetData(i, &data) == 0 && data.len > 0) {
                if (data.BTN_SELECT && !select_held)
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
                last[i].ax = ax;
                last[i].ay = ay;
                last[i].jump = data.BTN_CROSS || data.BTN_L1;
                last[i].attack = data.BTN_SQUARE || data.BTN_R1;
                last[i].dash = data.BTN_CIRCLE;
                last[i].toss = data.BTN_TRIANGLE;
            }
        }
        in[i] = last[i];
    }
}

int main(void)
{
    gcmContextData *ctx;
    u32 off[2], *buf[2], *canvas;
    int w, h, cur = 0;
    static Game game;
    Input in[NPLAYERS];

    ctx = init_video(off, buf, &w, &h);
    if (!ctx) return 1;
    ioPadInit(7);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, on_system_event, NULL);
    game_init(&game);
    audio_start();
    canvas = (u32 *)memalign(128, w * h * sizeof(u32));
    if (!canvas) return 1;

    memset(buf[1], 0, w * h * sizeof(u32));
    flip(ctx, 1);

    while (running) {
        Surface s;
        sysUtilCheckCallback();
        read_pads(in, &game);
        game_update(&game, in, w, h);
        audio_update(game.sfx);

        /* draw in main memory (blending needs reads), then copy to video */
        s.px = canvas;
        s.w = w;
        s.h = h;
        render_game(&s, &game);

        wait_flip();
        memcpy(buf[cur], canvas, w * h * sizeof(u32));
        flip(ctx, cur);
        cur ^= 1;
    }

    gcmSetWaitFlip(ctx);
    rsxFinish(ctx, 1);
    audio_stop();
    ioPadEnd();
    return 0;
}
