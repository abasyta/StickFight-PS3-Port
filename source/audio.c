/* Tiny software mixer on top of libaudio (48 kHz stereo float). */
#include <string.h>
#include <ppu-types.h>
#include <audio/audio.h>
#include "audio.h"
#include "game.h"

#include "music_bin.h"
#include "calm_bin.h"
#include "shot_bin.h"
#include "shotgun_bin.h"
#include "punch_bin.h"
#include "jump_bin.h"
#include "smash_bin.h"
#include "boom_bin.h"
#include "pickup_bin.h"
#include "win_bin.h"
#include "zap_bin.h"
#include "beep_bin.h"
#include "rumble_bin.h"
#include "smg_bin.h"
#include "rifle_bin.h"
#include "sniper_bin.h"
#include "laser_bin.h"
#include "hiss_bin.h"

#define VOICES 12
#define LEAD    9          /* blocks kept ahead of the hardware */
#define NBLK   16

typedef struct { const s16 *data; u32 len, pos; float vol; } Voice;

static Voice voice[VOICES], music;
static u32 port, next_block;
static audioPortConfig cfg;
static int ready, sfx_on = 1;
static float music_vol = 0.35f;

void audio_start(void)
{
    audioPortParam p;
    memset(&p, 0, sizeof(p));
    p.numChannels = AUDIO_PORT_2CH;
    p.numBlocks = AUDIO_BLOCK_16;
    p.level = 1.0f;
    if (audioInit() != 0) return;
    if (audioPortOpen(&p, &port) != 0 || audioGetPortConfig(port, &cfg) != 0) return;
    music.data = (const s16 *)music_bin;
    music.len = music_bin_size / 2;
    music.vol = 0.35f;
    audioPortStart(port);
    next_block = 1;
    ready = 1;
}

static void play(const u8 *data, u32 bytes, float vol)
{
    int i, pick = 0, same = 0, oldest = 0;
    /* automatic fire: at most three tails at once, so it never drowns the
       explosions or takes every voice */
    for (i = 0; i < VOICES; i++)
        if (voice[i].pos < voice[i].len && voice[i].data == (const s16 *)data) {
            if (!same || voice[i].pos > voice[oldest].pos) oldest = i;
            same++;
        }
    if (same >= 3) {
        voice[oldest].pos = 0;
        voice[oldest].vol = vol;
        return;
    }
    for (i = 0; i < VOICES; i++) {
        if (voice[i].pos >= voice[i].len) { pick = i; break; }
        if (voice[i].pos > voice[pick].pos) pick = i;
    }
    voice[pick].data = (const s16 *)data;
    voice[pick].len = bytes / 2;
    voice[pick].pos = 0;
    voice[pick].vol = vol;
}

static float next_sample(Voice *v, int loop)
{
    float s;
    if (v->pos >= v->len) {
        if (!loop || !v->len) return 0;
        v->pos = 0;
    }
    s = v->data[v->pos++] / 32768.0f;
    return s * v->vol;
}

void audio_set(int music_on, int effects_on)
{
    music.vol = music_on ? music_vol : 0.0f;
    sfx_on = effects_on;
}

void audio_tune(int calm)
{
    static int now;
    if (calm == now) return;
    now = calm;
    music.data = (const s16 *)(calm ? calm_bin : music_bin);
    music.len = (calm ? calm_bin_size : music_bin_size) / 2;
    music.pos = 0;
}

void audio_update(unsigned int m)
{
    u64 reading;
    float *ring;

    if (!ready) return;
    if (!sfx_on) m = 0;
    if (m & SFX_SHOT)    play(shot_bin, shot_bin_size, 0.75f);
    if (m & SFX_SHOTGUN) play(shotgun_bin, shotgun_bin_size, 0.9f);
    if (m & SFX_SMG)     play(smg_bin, smg_bin_size, 0.6f);
    if (m & SFX_RIFLE)   play(rifle_bin, rifle_bin_size, 0.55f);
    if (m & SFX_SNIPER)  play(sniper_bin, sniper_bin_size, 1.0f);
    if (m & SFX_LASER)   play(laser_bin, laser_bin_size, 0.65f);
    if (m & SFX_HISS)    play(hiss_bin, hiss_bin_size, 0.75f);
    if (m & SFX_PUNCH)   play(punch_bin, punch_bin_size, 0.8f);
    if (m & SFX_JUMP)    play(jump_bin, jump_bin_size, 0.3f);
    if (m & SFX_SMASH)   play(smash_bin, smash_bin_size, 0.7f);
    if (m & SFX_BOOM)    play(boom_bin, boom_bin_size, 0.95f);
    if (m & SFX_PICKUP)  play(pickup_bin, pickup_bin_size, 0.4f);
    if (m & SFX_WIN)     play(win_bin, win_bin_size, 0.5f);
    if (m & SFX_ZAP)     play(zap_bin, zap_bin_size, 0.6f);
    if (m & SFX_BEEP)    play(beep_bin, beep_bin_size, 0.8f);
    if (m & SFX_RUMBLE)  play(rumble_bin, rumble_bin_size, 0.95f);

    reading = *(volatile u64 *)(u64)cfg.readIndex;
    ring = (float *)(u64)cfg.audioDataStart;
    while ((next_block + NBLK - (u32)reading) % NBLK < LEAD) {
        float *out = ring + 2 * AUDIO_BLOCK_SAMPLES * next_block;
        int i, k;
        for (i = 0; i < AUDIO_BLOCK_SAMPLES; i += 2) {   /* 24 kHz -> 48 kHz */
            float s = next_sample(&music, 1);
            for (k = 0; k < VOICES; k++)
                s += next_sample(&voice[k], 0);
            if (s > 0.8f)  s = 0.8f + (s - 0.8f) / (1.0f + (s - 0.8f) * 5.0f);
            if (s < -0.8f) s = -0.8f + (s + 0.8f) / (1.0f - (s + 0.8f) * 5.0f);
            out[i * 2] = out[i * 2 + 1] = out[i * 2 + 2] = out[i * 2 + 3] = s;
        }
        next_block = (next_block + 1) % NBLK;
    }
}

void audio_stop(void)
{
    if (!ready) return;
    audioPortStop(port);
    audioPortClose(port);
    audioQuit();
}
