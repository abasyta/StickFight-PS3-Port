#ifndef AUDIO_H
#define AUDIO_H
void audio_start(void);
void audio_update(unsigned int sfx_mask);   /* call once per frame */
void audio_stop(void);
void audio_set(int music_on, int sfx_on);
void audio_tune(int calm);                  /* 1: the wardrobe tune */
#endif
