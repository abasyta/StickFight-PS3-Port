#ifndef RENDER_H
#define RENDER_H
#include "game.h"

/* Plain xRGB surface; the renderer only ever writes to it. */
typedef struct { uint32_t *px; int w, h; } Surface;

void render_game(const Surface *s, const Game *g);
#define SPLASH_TIME 210             /* frames the maker's screen stays */
void render_splash(const Surface *s, int t);
void render_room(const Surface *s, const Game *g, const Camera *cam);
void render_actor(const Surface *s, const Game *g, const Camera *cam);
void render_figure(const Surface *s, float x, float y, float k, uint32_t color,
                   int hat, int face, float t);
Vec render_point(const Surface *s, const Camera *cam, float x, float y);

/* Small drawing kit shared with the menus. */
void draw_box(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c);
void draw_quad(const Surface *s, const Vec v[4], uint32_t c);
void draw_disc(const Surface *s, float x, float y, float r, uint32_t c);
void draw_line(const Surface *s, float x0, float y0, float x1, float y1, float r, uint32_t c);
void draw_shade(const Surface *s, int x0, int y0, int x1, int y1, uint32_t c, int a);
void draw_text(const Surface *s, int cx, int y, int px, const char *str, uint32_t c);

#endif
