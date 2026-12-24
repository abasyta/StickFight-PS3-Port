#ifndef GAME_H
#define GAME_H
#include <stdint.h>

#define NPLAYERS 2
#define NPOINTS  11

enum { P_HEAD, P_CHEST, P_HIP, P_ELBOW_L, P_HAND_L, P_ELBOW_R, P_HAND_R,
       P_KNEE_L, P_FOOT_L, P_KNEE_R, P_FOOT_R };

typedef struct { float x, y; } Vec;
typedef struct { float x, y, w, h; int oneway; } Block;

typedef struct {
    float move;            /* -1 .. 1 */
    int jump, punch;       /* held state */
} Input;

typedef struct {
    float x, y, vx, vy;    /* x,y = between the feet; y grows downward */
    int dir, grounded, punch_t, has_hit;
    int ragdoll, rag_t, getup_t;
    int prev_jump, prev_punch, score;
    float walk;
    uint32_t color;
    Vec p[NPOINTS], old[NPOINTS];
} Player;

typedef struct { float x, y, zoom; } Camera;

typedef struct {
    Player pl[NPLAYERS];
    Camera cam;
} Game;

extern const Block g_blocks[];
extern const int g_nblocks;

void game_init(Game *g);
void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h);
void game_pose(const Player *pl, Vec out[NPOINTS]);

#endif
