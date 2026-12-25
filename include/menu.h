#ifndef MENU_H
#define MENU_H
#include "game.h"
#include "render.h"

enum { SCREEN_TITLE, SCREEN_LOBBY, SCREEN_OPTIONS, SCREEN_GAME, SCREEN_PAUSE, SCREEN_QUIT };

/* Buttons that went down this frame. */
typedef struct { int up, down, left, right, ok, back, start; } MenuInput;

typedef struct {
    int screen, row, back_to;
    int fighters;                   /* 2..4 */
    int color[NPLAYERS];
    int music, sfx;                 /* on/off */
    uint32_t frame;
} Menu;

void menu_init(Menu *m);
/* Returns the sounds to play. Starts a match in *g when asked to. */
unsigned int menu_update(Menu *m, const MenuInput *in, Game *g);
void menu_render(const Surface *s, const Menu *m, const Game *g);

#endif
