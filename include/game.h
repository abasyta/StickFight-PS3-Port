#ifndef GAME_H
#define GAME_H
#include <stdint.h>

#define NPLAYERS    4
#define NPOINTS     11
#define MAX_DROPS   4
#define MAX_BULLETS 48
#define MAX_PARTS   256
#define KILL_Y      1000.0f
#define GETUP_LEN   12

enum { P_HEAD, P_CHEST, P_HIP, P_ELBOW_L, P_HAND_L, P_ELBOW_R, P_HAND_R,
       P_KNEE_L, P_FOOT_L, P_KNEE_R, P_FOOT_R };
enum { W_NONE, W_PISTOL, W_SHOTGUN };

typedef struct { float x, y; } Vec;
typedef struct { float x, y, w, h; int oneway; } Block;

typedef struct {
    float move;            /* -1 .. 1 */
    int jump, attack;      /* held state */
    int human;             /* 0: the game plays this fighter itself */
} Input;

typedef struct {
    float x, y, vx, vy;    /* x,y = between the feet; y grows downward */
    int dir, grounded, punch_t, has_hit;
    int ragdoll, rag_t, getup_t;
    int prev_jump, prev_attack;
    int hp, dead, weapon, ammo, cooldown, score, human;
    float walk;
    uint32_t color;
    Vec p[NPOINTS], old[NPOINTS];
} Player;

typedef struct { int type, ammo, age; float x, y, vx, vy; } Drop;
typedef struct { int life, owner, dmg; float x, y, vx, vy; } Bullet;
typedef struct { int life; float x, y, vx, vy, size; uint32_t color; } Part;
typedef struct { float x, y, zoom; } Camera;

typedef struct {
    Player pl[NPLAYERS];
    Drop drop[MAX_DROPS];
    Bullet bullet[MAX_BULLETS];
    Part part[MAX_PARTS];
    Camera cam;
    uint32_t seed, frame;
    int drop_timer, over_t, winner, round;
    float shake;
} Game;

extern const Block g_blocks[];
extern const int g_nblocks;

void game_init(Game *g);
void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h);
void game_pose(const Player *pl, Vec out[NPOINTS]);
float game_floor_below(float x, float y);
int game_rand(Game *g, int n);
void bot_think(Game *g, int me, Input *out);

#endif
