/* The menu room with its cardboard boxes, and the panels inside them. */
#include <math.h>
#include <string.h>
#include "menu.h"

/* The character select: a card per seat (columns), these rows on each,
   and one big button under them. */
enum { L_WHO, L_COLOR, L_HAT, L_FACE, L_READY };

static const char *const COLOR_NAME[NCOLORS] = {
    "RED", "BLUE", "GREEN", "YELLOW", "PURPLE", "ORANGE", "TEAL", "WHITE"
};

static void to_room(Menu *m)
{
    game_room_init(&m->room, m->color[0]);
    m->screen = SCREEN_ROOM;
    m->row = 0;
    m->lid_t = m->pop_t = m->flying = 0;
    m->col = 0;
}

void menu_init(Menu *m)
{
    int i;
    memset(m, 0, sizeof(*m));
    m->fighters = NPLAYERS;
    m->human[0] = m->plugged[0] = 1;
    for (i = 0; i < NPLAYERS; i++) m->color[i] = i;
    m->music = m->sfx = 1;
    to_room(m);
}

static int rows(const Menu *m)
{
    return m->screen == SCREEN_LOBBY ? L_READY + 1 : 3;
}

static void go(Menu *m, int screen, int row)
{
    m->screen = screen;
    m->row = row;
}

/* The box opens and throws the fighter back into the room. */
static void pop_out(Menu *m)
{
    Player *pl = &m->room.pl[0];
    int i;

    pl->x = game_box_x[m->box];
    pl->y = ROOM_FLOOR - BOX_HIGH - 6;     /* clear of the walls */
    pl->vx = -3.0f;
    pl->vy = -16.0f;
    pl->dir = -1;
    pl->grounded = pl->coyote = pl->ragdoll = 0;
    pl->on_block = -1;
    pl->prev_jump = pl->prev_dash = pl->prev_attack = 1;    /* held buttons */
    pl->dash_t = pl->punch_t = 0;
    pl->color = game_colors[m->color[0]];
    game_pose(pl, pl->p);
    for (i = 0; i < NPOINTS; i++) pl->old[i] = pl->p[i];
    for (i = 0; i < SCARF; i++) pl->scarf[i] = pl->scarf_old[i] = pl->p[P_CHEST];
    m->pop_t = 40;
    m->flying = 1;
    go(m, SCREEN_ROOM, 0);
}

/* Next colour that no other fighter wears. */
static void cycle(Menu *m, int who, int step)
{
    int i, c = m->color[who], used;
    do {
        c = (c + step + NCOLORS) % NCOLORS;
        for (used = i = 0; i < NPLAYERS; i++)
            used |= i != who && m->color[i] == c;
    } while (used);
    m->color[who] = c;
}

#define FLAP_OPEN 2.3f
#define FLAP_LEN  (BOX_HALF + 6)

/* Cardboard is springy: hit it and it swings, wobbles and settles. */
static unsigned int box_physics(Menu *m)
{
    static const int LIMB[] = { P_HEAD, P_HIP, P_HAND_L, P_HAND_R, P_FOOT_L, P_FOOT_R };
    const Player *pl = &m->room.pl[0];
    unsigned int sfx = 0;
    int i, k, side;

    for (i = 0; i < NBOXES; i++) {
        float cx = game_box_x[i], top = ROOM_FLOOR - BOX_HIGH;
        for (k = 0; k < 6; k++) {
            float px = pl->p[LIMB[k]].x, py = pl->p[LIMB[k]].y;
            float vx = px - pl->old[LIMB[k]].x, vy = py - pl->old[LIMB[k]].y;
            float power = pl->punch_t > 6 || pl->dash_t > 0 ? 2.6f : 1.0f;
            if (fabsf(vx) + fabsf(vy) < 1.0f) continue;
            for (side = -1; side <= 1; side += 2) {
                int f = side > 0;
                float ang = FLAP_OPEN + m->flap[i][f];
                float dx = -side * cosf(ang), dy = -sinf(ang);    /* along the flap */
                float hx = cx + side * FLAP_LEN;
                float u = (px - hx) * dx + (py - top) * dy;
                float off = fabsf((px - hx) * dy - (py - top) * dx);
                if (u < 4 || u > FLAP_LEN + 10 || off > 16) continue;
                /* how much of the blow turns the hinge */
                m->flap_v[i][f] += (vx * side * sinf(ang) - vy * cosf(ang)) * 0.011f * power;
                if (power > 1) m->wob_v[i] += vx * 0.004f;
                if (fabsf(vx) + fabsf(vy) > 8) sfx |= SFX_JUMP;
            }
            if (fabsf(px - cx) < FLAP_LEN + 8 && py > top && py < ROOM_FLOOR &&
                (fabsf(vx) > 3 || vy > 6)) {                      /* bumped */
                m->wob_v[i] += vx * 0.0022f * power + (px < cx ? vy : -vy) * 0.0006f;
                if (power > 1) sfx |= SFX_PUNCH;
            }
        }
        for (k = 0; k < 2; k++) {
            m->flap_v[i][k] = fmaxf(-0.35f, fminf(0.35f, m->flap_v[i][k]));
            m->flap_v[i][k] = (m->flap_v[i][k] - m->flap[i][k] * 0.022f) * 0.95f;
            m->flap[i][k] = fmaxf(-2.2f, fminf(1.3f, m->flap[i][k] + m->flap_v[i][k]));
        }
        m->wob_v[i] = fmaxf(-0.05f, fminf(0.05f, m->wob_v[i]));
        m->wob_v[i] = (m->wob_v[i] - m->wob[i] * 0.08f) * 0.9f;
        m->wob[i] = fmaxf(-0.28f, fminf(0.28f, m->wob[i] + m->wob_v[i]));
    }
    return sfx;
}

static unsigned int room_update(Menu *m, const Input *play)
{
    const Player *pl = &m->room.pl[0];
    int i;

    /* the box throws you out: no steering or kicking until you land */
    if (m->flying) {
        Input still;
        memset(&still, 0, sizeof(still));
        still.human = 1;
        still.jump = 1;                             /* keeps the full arc */
        game_room_update(&m->room, &still);
        if (pl->grounded) m->flying = 0;
    } else {
        game_room_update(&m->room, play);
    }
    unsigned int sfx = box_physics(m);

    if (m->pop_t > 0) m->pop_t--;
    else if (pl->grounded && !pl->ragdoll && pl->y > ROOM_FLOOR - 8)
        for (i = 0; i < NBOXES; i++)
            if (fabsf(pl->x - game_box_x[i]) < BOX_HALF) {
                m->box = i;
                m->lid_t = 0;
                m->screen = SCREEN_CLOSING;
                m->wob_v[i] = 0.05f;
                return m->room.sfx | sfx | SFX_SMASH;
            }
    return m->room.sfx | sfx;
}

unsigned int menu_update(Menu *m, const MenuInput *in, const Input *play, Game *g)
{
    int step = in->right - in->left, n;
    unsigned int sfx = 0;
    m->frame++;
    m->room.pl[0].hat = m->hat[0];
    m->room.pl[0].face = m->face[0];
    if (m->screen != SCREEN_ROOM) m->room.frame++;       /* the sky keeps moving */

    if (m->screen == SCREEN_GAME) {
        if (in->start) go(m, SCREEN_PAUSE, 0);
        return 0;
    }
    if (m->screen == SCREEN_ROOM) return room_update(m, play);
    if (m->screen == SCREEN_CLOSING) {
        if (++m->lid_t >= LID_TIME)
            go(m, m->box == BOX_PLAY ? SCREEN_LOBBY :
                  m->box == BOX_OPTIONS ? SCREEN_OPTIONS : SCREEN_EXIT,
               m->box == BOX_PLAY ? L_READY : 0);
        if (m->box == BOX_OPTIONS) m->back_to = SCREEN_ROOM;
        return 0;
    }

    n = rows(m);
    if (m->screen != SCREEN_EXIT) {
        if (in->up)   { m->row = (m->row + n - 1) % n; sfx |= SFX_BEEP; }
        if (in->down) { m->row = (m->row + 1) % n; sfx |= SFX_BEEP; }
    }
    if (m->screen == SCREEN_LOBBY && step && m->row != L_READY) {
        m->col = (m->col + step + NPLAYERS) % NPLAYERS;
        sfx |= SFX_BEEP;
    }
    if (in->ok || (step && m->screen != SCREEN_LOBBY)) sfx |= SFX_PICKUP;

    switch (m->screen) {
    case SCREEN_LOBBY:
        for (n = 0; n < m->fighters; n++) {
            /* your own buttons dress you; player 1 also dresses the card he is on */
            int who = n;
            if (n == 0 && m->row != L_READY && m->col < m->fighters) who = m->col;
            if (in->hat[n])  { m->hat[who] = (m->hat[who] + 1) % NHATS;    sfx |= SFX_PICKUP; }
            if (in->face[n]) { m->face[who] = (m->face[who] + 1) % NFACES; sfx |= SFX_PICKUP; }
        }
        if (in->back) pop_out(m);
        else if (in->start || (in->ok && m->row == L_READY)) {
            game_start(g, m->fighters, m->color);
            for (n = 0; n < NPLAYERS; n++) { g->pl[n].hat = m->hat[n]; g->pl[n].face = m->face[n]; }
            m->screen = SCREEN_GAME;
        }
        else if (in->ok) {
            int who = m->col;
            if (who >= m->fighters) {                   /* an empty seat: fill it */
                m->fighters = who + 1;
                m->human[who] = 0;
            } else if (m->row == L_WHO && who > 0) {    /* bot, person, gone */
                if (!m->human[who]) m->human[who] = 1;
                else if (who >= 2) { m->fighters = who; m->human[who] = 0; }
                else m->human[who] = 0;
            }
            else if (m->row == L_COLOR) cycle(m, who, 1);
            else if (m->row == L_HAT) m->hat[who] = (m->hat[who] + 1) % NHATS;
            else if (m->row == L_FACE) m->face[who] = (m->face[who] + 1) % NFACES;
        }
        break;
    case SCREEN_OPTIONS:
        if (m->row == 0 && (in->ok || step)) m->music = !m->music;
        else if (m->row == 1 && (in->ok || step)) m->sfx = !m->sfx;
        if (in->back || (in->ok && m->row == 2)) {
            if (m->back_to == SCREEN_PAUSE) go(m, SCREEN_PAUSE, 1);
            else pop_out(m);
        }
        break;
    case SCREEN_EXIT:
        if (in->ok) m->screen = SCREEN_QUIT;
        else if (in->back) pop_out(m);
        break;
    case SCREEN_PAUSE:
        if (in->back || in->start || (in->ok && m->row == 0)) m->screen = SCREEN_GAME;
        else if (in->ok && m->row == 1) { m->back_to = SCREEN_PAUSE; go(m, SCREEN_OPTIONS, 0); }
        else if (in->ok) to_room(m);
        break;
    }
    return sfx;
}

static void item(const Surface *s, const Menu *m, int row, int y, const char *label)
{
    int px = s->h / 144;
    int sel = m->row == row;
    if (sel) {
        int half = s->w / 6 + (int)(sinf(m->frame * 0.12f) * 8), e = px;
        draw_box(s, s->w / 2 - half, y - 2 * e, s->w / 2 + half, y + 10 * e, 0x00E8456Au);
        draw_disc(s, (float)(s->w / 2 - half), (float)(y + 4 * e), 6.0f * e, 0x00E8456Au);
        draw_disc(s, (float)(s->w / 2 + half), (float)(y + 4 * e), 6.0f * e, 0x00E8456Au);
    }
    draw_text(s, s->w / 2, y, px, label, sel ? 0x00FFFFFFu : 0x00C8CCE8u);
}

/* A box point, leaned over by the wobble around the middle of its foot. */
static Vec lean(const Surface *s, const Camera *c, float cx, float wob, float x, float y)
{
    float dx = x - cx, dy = y - ROOM_FLOOR, ca = cosf(wob), sa = sinf(wob);
    return render_point(s, c, cx + dx * ca - dy * sa, ROOM_FLOOR + dx * sa + dy * ca);
}

static void panel_quad(const Surface *s, const Camera *c, float cx, float wob,
                       float x0, float y0, float x1, float y1, uint32_t col)
{
    Vec v[4];
    v[0] = lean(s, c, cx, wob, x0, y0);
    v[1] = lean(s, c, cx, wob, x1, y0);
    v[2] = lean(s, c, cx, wob, x1, y1);
    v[3] = lean(s, c, cx, wob, x0, y1);
    draw_quad(s, v, col);
}

/* A cardboard box, drawn over the fighter's legs; lid 0 = open, 1 = shut. */
static void cardboard(const Surface *s, const Camera *c, const Menu *m, int i, float lid)
{
    static const char *const LABEL[NBOXES] = { "PLAY", "OPTIONS", "EXIT" };
    float x = game_box_x[i], h = FLAP_LEN, top = ROOM_FLOOR - BOX_HIGH, wob = m->wob[i];
    int px = (int)(2.7f * c->zoom), side;
    float thick = 4.0f * c->zoom;
    Vec mid;

    panel_quad(s, c, x, wob, x - h, top, x + h, ROOM_FLOOR, 0x00694722u);
    panel_quad(s, c, x, wob, x - h + 4, top + 4, x + h - 4, ROOM_FLOOR - 4, 0x00B98A52u);
    panel_quad(s, c, x, wob, x - 8, top, x + 8, top + 12, 0x00D8C08Au);
    mid = lean(s, c, x, wob, x, (top + ROOM_FLOOR) * 0.5f);
    draw_text(s, (int)mid.x, (int)mid.y - 2 * px, px < 1 ? 1 : px, LABEL[i], 0x00FFF4DCu);
    for (side = -1; side <= 1; side += 2) {         /* the two flaps */
        float ang = (1.0f - lid) * (FLAP_OPEN + m->flap[i][side > 0]);
        float hx = x + side * h, ex = hx - side * cosf(ang) * h, ey = top - sinf(ang) * h;
        Vec p = lean(s, c, x, wob, hx, top), q = lean(s, c, x, wob, ex, ey);
        draw_line(s, p.x, p.y, q.x, q.y, thick + 1, 0x00694722u);
        draw_line(s, p.x, p.y, q.x, q.y, thick - 1, 0x00C99A60u);
    }
}

static void room_render(const Surface *s, const Menu *m)
{
    Camera c = { 0.0f, 138.0f, s->h / 540.0f };
    int i, inside = m->screen != SCREEN_ROOM &&
                    !(m->screen == SCREEN_CLOSING && m->lid_t < LID_TIME / 2);
    int px = s->h / 144;

    render_room(s, &m->room, &c, !inside);
    for (i = 0; i < NBOXES; i++) {
        float lid = 0;
        if (m->screen != SCREEN_ROOM && i == m->box)
            lid = m->screen == SCREEN_CLOSING ? (float)m->lid_t / LID_TIME : 1.0f;
        else if (i == m->box && m->pop_t > 20)
            lid = (m->pop_t - 20) / 20.0f;
        cardboard(s, &c, m, i, lid);
    }
    if (m->screen == SCREEN_ROOM || m->screen == SCREEN_CLOSING) {
        int bob = (int)(sinf(m->frame * 0.05f) * s->h / 120);
        draw_text(s, s->w / 2, s->h / 11 + bob, s->h / 48, "STICK ARENA", 0x00FF6A5Cu);
        draw_text(s, s->w / 2, s->h * 28 / 100 + bob, px, "PS3 EDITION", 0x00FFE05Au);
        draw_text(s, s->w / 2, s->h * 91 / 100, px / 2 + 1,
                  "MOVE AND JUMP INTO A BOX", 0x00D8D0E8u);
    }
}

static void panel(const Surface *s)
{
    int x0 = s->w / 6, x1 = s->w - x0, y0 = s->h / 40, y1 = s->h - y0, e = s->h / 180;
    draw_shade(s, x0, y0, x1, y1, 0x00100820u, 190);
    draw_box(s, x0, y0, x1, y0 + e, 0x00FFC86Au);
    draw_box(s, x0, y1 - e, x1, y1, 0x00FFC86Au);
}

static void rounded(const Surface *s, int x0, int y0, int x1, int y1, int r, uint32_t c)
{
    draw_box(s, x0 + r, y0, x1 - r, y1, c);
    draw_box(s, x0, y0 + r, x1, y1 - r, c);
    draw_disc(s, (float)(x0 + r), (float)(y0 + r), (float)r, c);
    draw_disc(s, (float)(x1 - r), (float)(y0 + r), (float)r, c);
    draw_disc(s, (float)(x0 + r), (float)(y1 - r), (float)r, c);
    draw_disc(s, (float)(x1 - r), (float)(y1 - r), (float)r, c);
}

static uint32_t darker(uint32_t c, int a)      /* a of 256 */
{
    return (((c & 0x00FF00FFu) * a >> 8) & 0x00FF00FFu) |
           (((c & 0x0000FF00u) * a >> 8) & 0x0000FF00u);
}

static void lobby_render(const Surface *s, const Menu *m)
{
    static const char *const HAT[NHATS] = { "NO HAT", "CAP", "TOP HAT", "COWBOY",
                                            "HEADSET", "HORNS", "WIZARD", "HEADBAND",
                                            "OMLET", "STEVIE", "DAMI", "ISAAC", "CRASHITO" };
    static const char *const FACE[NFACES] = { "NO FACE", "SHADES", "GLASSES", "MASK",
                                              "SCARF", "MUSTACHE" };
    float k = s->h / 720.0f, ox = (s->w - 1280.0f * k) * 0.5f;
    int px = (int)(3 * k) < 1 ? 1 : (int)(3 * k), i, r, y;
#define X(v) ((int)(ox + (v) * k))
#define Y(v) ((int)((v) * k))

    for (y = 0; y < s->h; y += 4)                       /* a clean night sky */
        draw_box(s, 0, y, s->w, y + 4,
                 darker(0x00403078u, 256 - y * 190 / s->h));
    draw_text(s, s->w / 2, Y(30), px * 2 + 1, "CHOOSE YOUR FIGHTER", 0x00FFD83Du);

    for (i = 0; i < NPLAYERS; i++) {
        int in = i < m->fighters, on = m->col == i && m->row != L_READY;
        int x0 = X(34 + i * 307), x1 = X(34 + i * 307 + 291), mid = (x0 + x1) / 2;
        int lift = on ? Y(8) : 0;
        uint32_t c = in ? game_colors[m->color[i]] : 0x00606078u;
        char who[4] = { 'P', (char)('1' + i), 0, 0 };
        const char *row[4];

        if (on)                                         /* bright frame */
            rounded(s, x0 - Y(5), Y(105) - lift, x1 + Y(5), Y(597) - lift, Y(27), 0x00FFFFFFu);
        rounded(s, x0, Y(110) - lift, x1, Y(592) - lift, Y(22), in ? darker(c, 92) : 0x001C1830u);
        rounded(s, x0 + Y(8), Y(118) - lift, x1 - Y(8), Y(376) - lift, Y(16),
                in ? darker(c, 46) : 0x00141024u);
        if (in) {
            draw_box(s, mid - Y(92), Y(362) - lift, mid + Y(92), Y(376) - lift, darker(c, 180));
            render_figure(s, (float)mid, (float)(Y(362) - lift), k * 2.25f, c,
                          m->hat[i], m->face[i], m->frame * 0.08f + i);
        } else {
            draw_text(s, mid, Y(210) - lift, px * 3, "+", 0x008880A8u);
            draw_text(s, mid, Y(300) - lift, px, "PRESS CROSS", 0x008880A8u);
        }
        draw_text(s, x0 + Y(34), Y(128) - lift, px, who, c);

        row[L_WHO] = !in ? "OFF" : i == 0 ? "YOU" : !m->human[i] ? "BOT" :
                     m->plugged[i] ? "HUMAN" : "NO PAD";
        row[L_COLOR] = in ? COLOR_NAME[m->color[i]] : "-";
        row[L_HAT] = in ? HAT[m->hat[i]] : "-";
        row[L_FACE] = in && m->hat[i] < HEADS ? FACE[m->face[i]] : "-";
        for (r = L_WHO; r <= L_FACE; r++) {
            int top = 388 + r * 50, sel = on && m->row == r;
            rounded(s, x0 + Y(14), Y(top) - lift, x1 - Y(14), Y(top + 42) - lift, Y(14),
                    sel ? 0x00FFFFFFu : darker(c, in ? 60 : 30));
            draw_text(s, mid, Y(top + 10) - lift, px, row[r],
                      sel ? 0x00E0305Cu : in ? 0x00FFFFFFu : 0x008880A8u);
        }
    }

    {   /* the way out of here */
        int sel = m->row == L_READY, grow = sel ? (int)(sinf(m->frame * 0.12f) * 6 * k) : 0;
        if (sel)
            rounded(s, X(465) - grow - Y(5), Y(609) - Y(5), X(815) + grow + Y(5), Y(673) + Y(5),
                    Y(30), 0x00FFFFFFu);
        rounded(s, X(465) - grow, Y(609), X(815) + grow, Y(673), Y(26),
                sel ? 0x00E8456Au : 0x00702840u);
        draw_text(s, s->w / 2, Y(624), px + 1, "FIGHT!", 0x00FFFFFFu);
    }
    draw_text(s, s->w / 2, Y(690), px * 2 / 3 < 1 ? 1 : px * 2 / 3,
              "CROSS: CHANGE   TRIANGLE: HAT   SQUARE: FACE   CIRCLE: BACK", 0x00B8B0D8u);
#undef X
#undef Y
}

void menu_render(const Surface *s, const Menu *m, const Game *g)
{
    int px = s->h / 144, gap = s->h / 11, i;
    (void)g;

    if (m->screen == SCREEN_GAME) return;
    if (m->screen == SCREEN_LOBBY) { lobby_render(s, m); return; }
    if (m->screen != SCREEN_PAUSE && !(m->screen == SCREEN_OPTIONS && m->back_to == SCREEN_PAUSE))
        room_render(s, m);
    if (m->screen == SCREEN_ROOM || m->screen == SCREEN_CLOSING) return;

    if (m->screen == SCREEN_EXIT) {
        panel(s);
        draw_text(s, s->w / 2, s->h * 35 / 100, px * 2, "EXIT GAME?", 0x00FFD83Du);
        draw_text(s, s->w / 2, s->h * 55 / 100, px, "CROSS: YES", 0x00FFFFFFu);
        draw_text(s, s->w / 2, s->h * 66 / 100, px, "CIRCLE: NO", 0x00FFFFFFu);
    } else if (m->screen == SCREEN_OPTIONS) {
        panel(s);
        draw_text(s, s->w / 2, s->h / 12, px * 2, "OPTIONS", 0x00FFD83Du);
        item(s, m, 0, s->h / 4, m->music ? "MUSIC: ON" : "MUSIC: OFF");
        item(s, m, 1, s->h / 4 + gap, m->sfx ? "SOUNDS: ON" : "SOUNDS: OFF");
        item(s, m, 2, s->h / 4 + gap * 2, "BACK");
        {
            static const char *const HELP[] = {
                "CROSS / L1: JUMP", "SQUARE / R1: PUNCH OR SHOOT", "CIRCLE: KICK",
                "TRIANGLE: THROW WEAPON", "DOWN / L2: DUCK - TUCK LEGS IN AIR",
                "RIGHT STICK: AIM", "START: PAUSE   CIRCLE: LEAVE A BOX",
            };
            for (i = 0; i < 7; i++)
                draw_text(s, s->w / 2, s->h * 57 / 100 + i * s->h / 18, px / 2 + 1,
                          HELP[i], 0x008C9AC0u);
        }
    } else if (m->screen == SCREEN_PAUSE) {
        draw_box(s, s->w / 4, s->h / 4, s->w * 3 / 4, s->h * 3 / 4, 0x000C1022u);
        draw_text(s, s->w / 2, s->h * 3 / 10, px * 2, "PAUSED", 0x00FFD83Du);
        item(s, m, 0, s->h * 46 / 100, "RESUME");
        item(s, m, 1, s->h * 55 / 100, "OPTIONS");
        item(s, m, 2, s->h * 64 / 100, "MAIN MENU");
    }
}
