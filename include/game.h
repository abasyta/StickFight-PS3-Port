#ifndef GAME_H
#define GAME_H
#include <stdint.h>

#define NPLAYERS    4
#define NPOINTS     11
#define MAX_BLOCKS  240
#define MAX_LOOSE   96
#define MAX_SPIKES  24
#define MAX_FUSES   12
#define CRATE       56.0f          /* side of a wooden crate */
#define MAX_DROPS   4
#define MAX_BULLETS 128
#define MAX_PARTS   600
#define MAX_SAWS    3
#define SCARF       4
#define MAX_BOMBS      14
#define BOMB_COUNT     60             /* frames for each of 3, 2, 1 */
/* What the TV offers; a round's rule is one of these or of the two extras
   that only RANDOM deals out. */
enum { MODE_FIGHT, MODE_SURVIVE, MODE_LIGHTS, MODE_RANDOM, NMODES,
       RULE_BLAST = NMODES, RULE_DRAGON };
enum { L_GREEN, L_TURN, L_RED };
#define MAX_SNAKES  24
#define PIT_FLOOR   360.0f
#define KILL_Y      1000.0f
#define PUNCH_LEN   28
#define NHATS       11
#define HEADS       8               /* from here on: a whole head of its own */
#define NFACES      6
#define FLIP_LEN    22
#define PS          0.75f           /* fighter size: small on a big stage */
#define STAGE_ROOM  NSTAGES         /* the menu room, never in the rotation */
#define SLIDE       30              /* frames for a stage to slide in or out */
#define WIN_HOLD    120             /* winner word stays this long */

enum { P_HEAD, P_CHEST, P_HIP, P_ELBOW_L, P_HAND_L, P_ELBOW_R, P_HAND_R,
       P_KNEE_L, P_FOOT_L, P_KNEE_R, P_FOOT_R };
enum { W_NONE, W_PISTOL, W_SHOTGUN, W_ROCKET, W_SMG, W_GRENADE, W_SNAKE,
       W_SWORD, W_SPEAR, W_HOLE, W_MINIGUN, W_SNIPER, W_LASER, W_BOUNCE, W_HAMMER,
       W_BIGSNAKE, W_REVOLVER, W_M4, W_RIFLE, W_STICK, W_CLUSTER, W_FLAMER,
       W_CANNON, W_PLASMA, W_SWARM, W_DRAGON, NWEAPONS };
enum { B_LEAD, B_ROCKET, B_GRENADE, B_SNAKE, B_HOLE, B_BOUNCE, B_BIGSNAKE, B_FLAME, B_ICE };
#define IS_LOB(k) ((k) == B_GRENADE || (k) == B_SNAKE || (k) == B_HOLE || (k) == B_BIGSNAKE)
enum { STAGE_ICE, STAGE_CRATES, STAGE_SPIKES, STAGE_CHAINS, STAGE_BOULDER, STAGE_FOREST,
       STAGE_TOWERS, STAGE_PIT, STAGE_ARENA, STAGE_CRUSHERS, STAGE_FACTORY, STAGE_RAIN,
       STAGE_LAVA, STAGE_DESERT, STAGE_CAVE, STAGE_SHIP, STAGE_SHROOM, STAGE_BLOCKS, NSTAGES };
#define NROTATION (NSTAGES - 2)     /* the rope bridge and crushers are retired */
enum { FX_DOT, FX_SPARK, FX_SMOKE, FX_SQUARE, FX_RING, FX_PUFF, FX_STREAK, FX_STAR, FX_GLOW };
enum { SFX_SHOT = 1, SFX_SHOTGUN = 2, SFX_PUNCH = 4, SFX_JUMP = 8, SFX_SMASH = 16,
       SFX_BOOM = 32, SFX_PICKUP = 64, SFX_WIN = 128, SFX_ZAP = 256, SFX_BEEP = 512,
       SFX_RUMBLE = 1024, SFX_SMG = 2048, SFX_SNIPER = 4096, SFX_LASER = 8192,
       SFX_HISS = 16384, SFX_RIFLE = 32768 };

typedef struct { float x, y; } Vec;
/* hp <= 0: the block is gone. flash: frames to draw it bright after damage. */
typedef struct {
    float x, y, w, h;
    int oneway, hp, flash;
    float hx, hy, ax, ay, phase;    /* home position and swing */
    float dx, dy, belt;             /* last movement; conveyor speed */
    int crate;                      /* 1 wooden crate, 2 TNT: falls if unsupported */
    int terrain, bounce;            /* rolling ground column; springy top */
    float slope;                    /* terrain is drawn from y-slope to y+slope */
} Block;
/* A crate that has been knocked loose. x,y = its centre. */
typedef struct { float x, y, vx, vy, ang, av; int hp, live, tnt, ice; } Loose;
/* Deadly box. crush > 0: a piston, `phase` frames out of step. */
/* fall: a stalactite; t > 0 while it rattles, vy once it drops */
typedef struct { float x, y, w, h; int dir, crush, phase, fall, t; float vy; } Spike;
typedef struct { float x, y, r, hx, hy, ax, phase; } Saw;
/* owner: who threw it (-1: wild). life: frames left, 0 = stays forever. */
typedef struct { float x, y, vx, vy; int hp, bite, owner, life, big; } Snake;

typedef struct {
    float move;            /* -1 .. 1 */
    float ax, ay;          /* aim; (0,0) = straight ahead */
    int jump, attack;      /* held state */
    int down;              /* crouch / tuck the legs */
    int dash, toss;        /* dash kick, throw weapon */
    int human;             /* 0: the game plays this fighter itself */
} Input;

typedef struct {
    float x, y, vx, vy;    /* x,y = between the feet; y grows downward */
    float ax, ay;          /* unit aim vector */
    int dir, grounded, punch_t, has_hit, arm, air_punched;
    int ragdoll, rag_t, getup_t, coyote;
    int prev_jump, prev_attack, prev_dash, prev_toss;
    int dash_t, dash_cd, on_block, on_crate;
    int wall_cd;                    /* pause between wall jumps */
    int hat, face;                  /* what this fighter wears */
    float recoil, climb;            /* heavy fire: lost footing, muzzle rise */
    float sway, sway_v, last_vx;    /* balance: lean of the upper body */
    int jumps;                      /* picks the next jump's shape */
    int ice_t;                      /* frozen in a block of ice */
    int duck, hurt_t, out;          /* crouching; white flash; not playing */
    int hp, dead, weapon, ammo, cooldown, score, human;
    float walk, anim;               /* run cycle; idle and air motion */
    int land_t;                     /* squash after landing */
    int flip_t, flash_t;            /* somersault; muzzle flash */
    int skid_t, dizzy_t, teeter;    /* comic moments; teeter is the drop's side */
    int cheer;                      /* dancing over the last one standing */
    uint32_t color;
    Vec p[NPOINTS], old[NPOINTS];   /* the body, always physically simulated */
    Vec scarf[SCARF], scarf_old[SCARF];
} Player;

typedef struct { int type, ammo, age, thrower, hot; float x, y, vx, vy, spin; } Drop;
typedef struct { int life, owner, dmg, kind; float x, y, vx, vy; } Bullet;
typedef struct { int life, max, kind; float x, y, vx, vy, size; uint32_t color; } Part;
typedef struct { float x, y, zoom; } Camera;

typedef struct {
    Player pl[NPLAYERS];
    Block block[MAX_BLOCKS];
    Loose loose[MAX_LOOSE];
    Spike spike[MAX_SPIKES];
    struct { float x, vx; int warn, on, count; } ball;    /* the spiked boulder */
    struct { float x, y; int t, owner; } hole;            /* black hole */
    Saw saw[MAX_SAWS];
    Snake snake[MAX_SNAKES];
    Drop drop[MAX_DROPS];
    Bullet bullet[MAX_BULLETS];
    Part part[MAX_PARTS];
    Camera cam;
    uint32_t seed, frame;
    struct {                        /* what each computer fighter has in mind */
        int think_t, target, fetch, skip, skip_t, chase_t;
        int see_t, burst_t, rest_t, stuck_t, unstick_t, way;
        float last_x, aim, miss;
        int dir, hold_t, hop_t;     /* committed heading; pause between hops */
    } mind[NPLAYERS];
    int shuffle, bag_at, bag[NSTAGES];  /* stages come in a new order each time */
    float tilt, tilt_v;             /* the ship's roll (rise per unit of x) */
    struct { float x, y, vx, vy; int t, side, on; } shark;
    int part_at;
    int nblocks, nspikes, nsaws, nsnakes, stage, drop_timer, over_t, winner, round;
    int freeze;                     /* hit-stop frames left */
    int round_t;                    /* frames this round has lasted */
    int count;                      /* frames left in the 3-2-1 countdown */
    int fighters;                   /* 2..4 take part */
    int praise;                     /* which winner word */
    struct { float x, y, dx, dy; uint32_t color; int t, fell; } splat[NPLAYERS];
    int color[NPLAYERS];            /* index into game_colors */
    int laser_t; float laser_x;     /* sudden death */
    float shake;
    struct { float x0, y0, x1, y1; int t; } beam;         /* laser rifle flash */
    struct { float x, y; int t; } fuse[MAX_FUSES];        /* TNT about to go off */
    float lava;                     /* height of the lava surface */
    float ko_x, ko_y;               /* where the latest one fell */
    int ev, ev_at, ev_dir;          /* mid-round event; 0 = none this round */
    int drg_hp, drg_hurt;
    struct { float x, y, vy; int state, t, roll; } box;   /* 0 none, 1 waiting, 2 rolling */
    int mode, rule;                 /* chosen; what this round actually is */
    int mix[4], mix_at, plain;      /* RANDOM: specials left, plain rounds due */
    struct { float x, y, vx, vy; int live, t; } bomb[MAX_BOMBS]; /* t: lit on landing */
    struct {                        /* green light, red light */
        int phase, t, len, react[NPLAYERS];
        struct { float x, y; int t; } zap[NPLAYERS];
    } lights;
    unsigned int sfx;               /* sounds to start this frame */
} Game;

#define NCOLORS 8
extern const uint32_t game_colors[NCOLORS];
void game_init(Game *g);
/* The menu room: one fighter, nothing that hurts. */
#define ROOM_FLOOR  300.0f
void game_room_init(Game *g, int color);
void game_room_update(Game *g, const Input *in);
/* A fresh match: scores cleared, first stage. */
void game_start(Game *g, int fighters, const int color[NPLAYERS]);
void game_next_round(Game *g);
void game_update(Game *g, const Input in[NPLAYERS], int screen_w, int screen_h);
Vec game_dragon(const Game *g);
int game_dragon_here(const Game *g);          /* flying and still alive */
float game_dragon_face(const Game *g);
int game_dragon_inhale(const Game *g);        /* warning before the fire */
void game_pose(const Player *pl, Vec out[NPOINTS]);
float game_floor_below(const Game *g, float x, float y);
int game_wall_beside(const Game *g, const Player *pl);
int game_rand(Game *g, int n);
void bot_think(Game *g, int me, Input *out);

/* laser_t counts down: above LASER_FIRE it is only aiming, then it burns */
#define BALL_R      200.0f
#define BALL_FIRST  420           /* about seven seconds into the round */
#define GROUND_Y    300.0f
#define BOX_EVERY    6              /* rounds between mystery boxes */
#define ROLL_TIME   100
#define CUBE        60             /* the cube world's building block */
#define ICE_TIME    180
#define KO_SLOW     32              /* steps played at a third speed */
enum { EV_SNAKES, EV_DRAGON, NEVENTS };
#define DRAGON_TIME 720             /* one pass over and one back */
#define DRAGON_HP   140
#define SUDDEN_DEATH 1800          /* then lasers come on every stage */
#define COUNT_STEP 32
#define LASER_WARN 90
#define LASER_FIRE 20

#endif
