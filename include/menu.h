#ifndef MENU_H
#define MENU_H
#include "game.h"
#include "render.h"

/* SCREEN_ROOM is the main menu: walk around, use the wardrobe, hit PLAY. */
enum { SCREEN_ROOM, SCREEN_STARTING, SCREEN_LOBBY, SCREEN_OPTIONS, SCREEN_EXIT,
       SCREEN_GAME, SCREEN_PAUSE, SCREEN_QUIT, SCREEN_HOME };
#define START_TIME    40            /* frames the rock flies before the fight */
#define CLOSET_X      340.0f        /* the wardrobe */
#define CLOSET_HALF    62.0f
#define ROCK_X          0.0f        /* the floating PLAY rock */
#define ROCK_Y        (ROOM_FLOOR - 205.0f)
#define ROCK_HW        96.0f
#define ROCK_HH        42.0f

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
    int start_t;                    /* since PLAY was hit */
    float rock_vx, rock_vy;         /* which way the blow sent it */
    int closet_open;                /* 0..16, the doors */
    Game room;
} Menu;

void menu_init(Menu *m);
/* Returns the sounds to play. Starts a match in *g when asked to. */
unsigned int menu_update(Menu *m, const MenuInput *in, const Input *play, Game *g);
void menu_render(const Surface *s, const Menu *m, const Game *g);

#endif
