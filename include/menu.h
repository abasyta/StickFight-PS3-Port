#ifndef MENU_H
#define MENU_H
#include "game.h"
#include "render.h"

/* SCREEN_ROOM is the main menu: walk around and jump into a box. */
enum { SCREEN_ROOM, SCREEN_CLOSING, SCREEN_LOBBY, SCREEN_OPTIONS, SCREEN_EXIT,
       SCREEN_GAME, SCREEN_PAUSE, SCREEN_QUIT };
enum { BOX_PLAY, BOX_OPTIONS, BOX_EXIT };
#define LID_TIME 22                 /* frames for a box to close over you */

/* Buttons that went down this frame. */
typedef struct {
    int up, down, left, right, ok, back, start;
    int hat[NPLAYERS], face[NPLAYERS];      /* triangle and square, per pad */
} MenuInput;

typedef struct {
    int screen, row, back_to;
    int col;                        /* lobby: which fighter's card */
    int fighters;                   /* 2..4 */
    int human[NPLAYERS];            /* chosen in the lobby: a person or a bot */
    int plugged[NPLAYERS];          /* controllers seen (set by the caller) */
    int color[NPLAYERS];
    int hat[NPLAYERS], face[NPLAYERS];
    int music, sfx;                 /* on/off */
    uint32_t frame;
    int box, lid_t, pop_t;          /* box in use; lid animation; just left */
    int flying;                     /* still in the air after popping out */
    float flap[NBOXES][2], flap_v[NBOXES][2];  /* swing away from open */
    float wob[NBOXES], wob_v[NBOXES];           /* the box rocking */
    Game room;
} Menu;

void menu_init(Menu *m);
/* Returns the sounds to play. Starts a match in *g when asked to. */
unsigned int menu_update(Menu *m, const MenuInput *in, const Input *play, Game *g);
void menu_render(const Surface *s, const Menu *m, const Game *g);

#endif
