#ifndef MENU_H
#define MENU_H
#include "game.h"
#include "render.h"

/* SCREEN_ROOM is the main menu: walk around, use the wardrobe, punch the TV
   to change the mode and the PLAY bag to start. */
enum { SCREEN_ROOM, SCREEN_STARTING, SCREEN_LOBBY, SCREEN_OPTIONS, SCREEN_EXIT,
       SCREEN_GAME, SCREEN_PAUSE, SCREEN_QUIT, SCREEN_HOME };
#define TV_STATIC     72            /* frames of snow before the new channel */
#define START_TIME    40            /* frames the rock flies before the fight */
#define CLOSET_X      340.0f        /* the wardrobe */
#define CLOSET_HALF    62.0f
#define BAG_X          50.0f        /* the PLAY punching bag */
#define BAG_Y         (ROOM_FLOOR - 185.0f)
#define BAG_HW         48.0f
#define BAG_HH         82.0f
#define TV_X         -190.0f        /* the mode TV */
#define TV_Y          (ROOM_FLOOR - 190.0f)
#define TV_HW          78.0f
#define TV_HH          58.0f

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
    float bag_push;                 /* which way the blow sent the bag */
    int mode, tv_t;                 /* chosen on the TV; frames since a blow */
    int closet_open;                /* 0..16, the doors */
    Game room;
} Menu;

void menu_init(Menu *m);
/* Returns the sounds to play. Starts a match in *g when asked to. */
unsigned int menu_update(Menu *m, const MenuInput *in, const Input *play, Game *g);
void menu_render(const Surface *s, const Menu *m, const Game *g);

#endif
