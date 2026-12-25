#ifndef RENDER_H
#define RENDER_H
#include "game.h"

/* Plain xRGB surface; the renderer only ever writes to it. */
typedef struct { uint32_t *px; int w, h; } Surface;

void render_game(const Surface *s, const Game *g);

/* Small drawing kit shared with the menus. */
void draw_box(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c);
void draw_disc(const Surface *s, float x, float y, float r, uint32_t c);
void draw_line(const Surface *s, float x0, float y0, float x1, float y1, float r, uint32_t c);
void draw_text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c);

#endif
