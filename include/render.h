#ifndef RENDER_H
#define RENDER_H
#include "game.h"

/* Plain xRGB surface; the renderer only ever writes to it. */
typedef struct { uint32_t *px; int w, h; } Surface;

void render_game(const Surface *s, const Game *g);

#endif
