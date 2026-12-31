/* The menu room (wardrobe, mode TV and PLAY punching bag), and the panels. */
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
    m->row = m->col = 0;
    m->start_t = m->closet_open = 0;
    m->tv_t = 1000;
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

/* Out of the wardrobe, back beside it in the new clothes. */
static void leave_closet(Menu *m)
{
    Player *pl = &m->room.pl[0];
    pl->color = game_colors[m->color[0]];
    pl->prev_jump = pl->prev_dash = pl->prev_attack = 1;    /* held buttons */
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

static int by_closet(const Menu *m)
{
    const Player *pl = &m->room.pl[0];
    return pl->grounded && !pl->ragdoll && fabsf(pl->x - CLOSET_X) < CLOSET_HALF + 12;
}

/* A punch or a kick that reaches the thing, usually from a jump. */
static int struck(const Menu *m, float x, float y, float hw, float hh)
{
    static const int LIMB[] = { P_HEAD, P_HIP, P_HAND_L, P_HAND_R, P_FOOT_L, P_FOOT_R };
    const Player *pl = &m->room.pl[0];
    int i;
    if (pl->punch_t <= 0 && pl->dash_t <= 0) return 0;
    for (i = 0; i < 6; i++)
        if (fabsf(pl->p[LIMB[i]].x - x) < hw + 12 &&
            fabsf(pl->p[LIMB[i]].y - y) < hh + 16)
            return 1;
    return 0;
}

/* A thing that was hit stops the fighter there: a small knock back, then
   a plain fall, instead of sailing through it. */
static void thud(Menu *m)
{
    Player *pl = &m->room.pl[0];
    pl->dash_t = 0;
    pl->flip_t = 0;
    pl->vx = -pl->dir * 1.4f;
    if (pl->vy < 0) pl->vy = 0;
}

static unsigned int room_update(Menu *m, const MenuInput *in, const Input *play)
{
    Input walk = *play;
    int near = by_closet(m);
    unsigned int sfx;

    if (near && m->closet_open < 16) m->closet_open += 2;
    if (!near && m->closet_open > 0) m->closet_open -= 2;
    if (in->start) { go(m, SCREEN_HOME, 0); return SFX_PICKUP; }
    if (near) {                                 /* Cross opens, it does not jump */
        if (in->ok) { go(m, SCREEN_LOBBY, L_READY); return SFX_SMASH; }
        walk.jump = 0;
    }
    game_room_update(&m->room, &walk);
    sfx = m->room.sfx;
    if (m->tv_t < 1000) m->tv_t++;
    if (m->tv_t > 24 && struck(m, TV_X, TV_Y, TV_HW, TV_HH)) {
        m->mode = (m->mode + 1) % NMODES;
        m->tv_t = 0;
        thud(m);
        sfx |= SFX_PUNCH | SFX_HISS;
    }
    if (struck(m, BAG_X, BAG_Y, BAG_HW, BAG_HH)) {
        m->bag_push = m->room.pl[0].dir * 1.0f;
        thud(m);
        m->start_t = 0;
        m->screen = SCREEN_STARTING;
        sfx |= SFX_SMASH | SFX_PUNCH;
    }
    return sfx;
}

static void begin_match(Menu *m, Game *g)
{
    int n;
    g->mode = m->mode;
    game_start(g, m->fighters, m->color);
    for (n = 0; n < NPLAYERS; n++) { g->pl[n].hat = m->hat[n]; g->pl[n].face = m->face[n]; }
    m->screen = SCREEN_GAME;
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
    if (m->screen == SCREEN_ROOM) return room_update(m, in, play);
    if (m->screen == SCREEN_STARTING) {         /* the bag swings wild */
        game_room_update(&m->room, play);
        if (++m->start_t >= START_TIME) begin_match(m, g);
        return m->room.sfx;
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
        if (in->back || in->start || (in->ok && m->row == L_READY)) leave_closet(m);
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
            go(m, m->back_to, 1);
        }
        break;
    case SCREEN_EXIT:
        if (in->ok) m->screen = SCREEN_QUIT;
        else if (in->back) go(m, SCREEN_HOME, 2);
        break;
    case SCREEN_HOME:
        if (in->back || in->start || (in->ok && m->row == 0)) leave_closet(m);
        else if (in->ok && m->row == 1) { m->back_to = SCREEN_HOME; go(m, SCREEN_OPTIONS, 0); }
        else if (in->ok) go(m, SCREEN_EXIT, 0);
        break;
    case SCREEN_PAUSE:
        if (in->back || in->start || (in->ok && m->row == 0)) m->screen = SCREEN_GAME;
        else if (in->ok && m->row == 1) { m->back_to = SCREEN_PAUSE; go(m, SCREEN_OPTIONS, 0); }
        else if (in->ok) to_room(m);
        break;
    }
    return sfx;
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
                                            "OMLET", "STEVIE", "DAMI" };
    static const char *const FACE[NFACES] = { "NO FACE", "SHADES", "GLASSES", "MASK",
                                              "SCARF", "MUSTACHE" };
    float k = s->h / 720.0f, ox = (s->w - 1280.0f * k) * 0.5f;
    int px = (int)(3 * k) < 1 ? 1 : (int)(3 * k), i, r, y;
#define X(v) ((int)(ox + (v) * k))
#define Y(v) ((int)((v) * k))

    for (y = 0; y < s->h; y += 4)                       /* a clean night sky */
        draw_box(s, 0, y, s->w, y + 4,
                 darker(0x00403078u, 256 - y * 190 / s->h));
    draw_text(s, s->w / 2, Y(30), px * 2 + 1, "THE WARDROBE", 0x00FFD83Du);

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
        draw_text(s, s->w / 2, Y(624), px + 1, "READY!", 0x00FFFFFFu);
    }
    draw_text(s, s->w / 2, Y(690), px * 2 / 3 < 1 ? 1 : px * 2 / 3,
              "CROSS: CHANGE   TRIANGLE: HAT   SQUARE: FACE   CIRCLE: BACK", 0x00B8B0D8u);
#undef X
#undef Y
}

/* The wardrobe: wooden, a hat left on top, doors that swing as you come. */
static void wardrobe(const Surface *s, const Camera *c, const Menu *m)
{
    float z = c->zoom, o = m->closet_open / 16.0f;
    Vec a = render_point(s, c, CLOSET_X - CLOSET_HALF, ROOM_FLOOR - 188);
    Vec b = render_point(s, c, CLOSET_X + CLOSET_HALF, ROOM_FLOOR - 10);
    int x0 = (int)a.x, y0 = (int)a.y, x1 = (int)b.x, y1 = (int)b.y, mid = (x0 + x1) / 2;
    int u = (int)(8 * z), side;

    draw_box(s, x0 + u, y1, x0 + 3 * u, y1 + (int)(10 * z), 0x004A2C18u);     /* feet */
    draw_box(s, x1 - 3 * u, y1, x1 - u, y1 + (int)(10 * z), 0x004A2C18u);
    rounded(s, x0 - u, y0 - 2 * u, x1 + u, y0 + u, u, 0x00C08850u);          /* crown */
    draw_box(s, x0, y0, x1, y1, 0x008A5A30u);
    draw_box(s, x0 + u, y0 + 2 * u, x1 - u, y1 - u, 0x002A1830u);            /* inside */
    for (side = 0; side < 3; side++) {                  /* clothes on the rail */
        int hx = x0 + (x1 - x0) * (side + 1) / 4;
        uint32_t col = side == 0 ? 0x00E8456Au : side == 1 ? 0x0040B0E8u : 0x00F0C040u;
        draw_line(s, (float)hx, (float)(y0 + 3 * u), (float)hx, (float)(y0 + 5 * u), 2 * z, 0x00C8C8D0u);
        rounded(s, hx - u * 3 / 2, y0 + 5 * u, hx + u * 3 / 2, y0 + 12 * u, u, col);
    }
    for (side = 0; side < 2; side++) {                  /* the two doors */
        int wide = (int)((mid - x0) * (1.0f - o * 0.78f));
        int dx0 = side ? x1 - wide : x0, dx1 = side ? x1 : x0 + wide;
        rounded(s, dx0, y0 + u, dx1, y1, u / 2, 0x00A8723Cu);
        rounded(s, dx0 + u / 2, y0 + 2 * u, dx1 - u / 2, y1 - u, u / 2, 0x00B98448u);
        draw_disc(s, (float)(side ? dx0 + u : dx1 - u), (float)((y0 + y1) / 2), 3.4f * z, 0x00FFD860u);
    }
    rounded(s, mid - 4 * u, y0 - 5 * u, mid + u, y0 - 2 * u, u, 0x00302048u);   /* a top hat */
    draw_box(s, mid - 5 * u, y0 - 5 * u / 2, mid + 2 * u, y0 - 2 * u, 0x00302048u);
    draw_box(s, mid - 4 * u, y0 - 7 * u / 2, mid + u, y0 - 3 * u, 0x00E8456Au);
    if (m->closet_open > 8 && m->screen == SCREEN_ROOM) {
        int px = s->h / 240, y = y0 - 13 * u + (int)(sinf(m->frame * 0.12f) * 4 * z);
        rounded(s, mid - 9 * u, y, mid + 9 * u, y + 5 * u, 2 * u, 0x00FFFFFFu);
        draw_text(s, mid, y + 5 * u / 2 - 4 * px, px, "CROSS", 0x003050C0u);
    }
}

static void chain(const Surface *s, const Camera *c, float x0, float y0, float x1, float y1)
{
    int i;
    for (i = 0; i <= 14; i++) {
        Vec p = render_point(s, c, x0 + (x1 - x0) * i / 14, y0 + (y1 - y0) * i / 14);
        draw_disc(s, p.x, p.y, (i & 1 ? 3.0f : 4.5f) * c->zoom, i & 1 ? 0x00A8A8B8u : 0x00707080u);
    }
}

/* A quad given around a hanging thing's middle, leaning by a. */
static void slab(const Surface *s, const Camera *c, float cx, float cy, float a,
                 float x0, float y0, float x1, float y1, uint32_t col)
{
    static const int CX[4] = { 0, 1, 1, 0 }, CY[4] = { 0, 0, 1, 1 };
    Vec v[4];
    int i;
    for (i = 0; i < 4; i++) {
        float x = CX[i] ? x1 : x0, y = CY[i] ? y1 : y0;
        v[i] = render_point(s, c, cx + x * cosf(a) - y * sinf(a), cy + x * sinf(a) + y * cosf(a));
    }
    draw_quad(s, v, col);
}

/* The PLAY punching bag: it swings on its chain, hard when you mean it. */
static void play_bag(const Surface *s, const Camera *c, const Menu *m)
{
    float t = (float)m->start_t, a = sinf(m->frame * 0.035f) * 0.035f, z = c->zoom;
    float top = BAG_Y - BAG_HH - 100, len = BAG_HH + 100, x, y;
    int px = s->h / 90;
    Vec mid, v;

    if (m->screen == SCREEN_STARTING)
        a = -m->bag_push * sinf(t * 0.21f) * 1.05f * (1.0f - t / (START_TIME * 2.0f));
    x = BAG_X - sinf(a) * len;
    y = top + cosf(a) * len;
    chain(s, c, BAG_X, -220, BAG_X, top);
    chain(s, c, BAG_X, top, x + sinf(a) * BAG_HH, y - cosf(a) * BAG_HH);
    slab(s, c, x, y, a, -BAG_HW - 4, -BAG_HH, BAG_HW + 4, BAG_HH + 4, 0x00401018u);
    slab(s, c, x, y, a, -BAG_HW, -BAG_HH + 4, BAG_HW, BAG_HH, 0x00D83848u);
    slab(s, c, x, y, a, -BAG_HW + 8, -BAG_HH + 8, -BAG_HW + 20, BAG_HH - 6, 0x00F07078u);
    slab(s, c, x, y, a, -BAG_HW - 4, -BAG_HH + 10, BAG_HW + 4, -BAG_HH + 28, 0x00F0C040u);
    slab(s, c, x, y, a, -BAG_HW - 4, BAG_HH - 28, BAG_HW + 4, BAG_HH - 10, 0x00F0C040u);
    slab(s, c, x, y, a, -BAG_HW, -30, BAG_HW, 26, 0x00241C30u);
    v = render_point(s, c, x, y - 2);
    mid = v;
    draw_text(s, (int)mid.x + px / 2, (int)mid.y - 4 * px + px / 2, px, "PLAY", 0x00000000u);
    draw_text(s, (int)mid.x, (int)mid.y - 4 * px, px, "PLAY", 0x00FFE05Au);
    if (m->screen == SCREEN_STARTING && t < 10) {       /* WHAM */
        Vec h = render_point(s, c, x - m->bag_push * BAG_HW, y);
        int i;
        for (i = 0; i < 8; i++) {
            float r = (20 + t * 7) * z, q = i * 0.785f;
            draw_line(s, h.x + cosf(q) * r * 0.5f, h.y + sinf(q) * r * 0.5f,
                      h.x + cosf(q) * r, h.y + sinf(q) * r, 6 * z, 0x00FFFFFFu);
        }
    }
}

/* The hanging TV leans, so everything on it is placed through this. */
typedef struct { const Surface *s; const Camera *c; float x, y, a; } Tv;

static Vec tv_at(const Tv *t, float x, float y)
{
    return render_point(t->s, t->c, t->x + x * cosf(t->a) - y * sinf(t->a),
                        t->y + x * sinf(t->a) + y * cosf(t->a));
}

static void tv_box(const Tv *t, float x0, float y0, float x1, float y1, uint32_t col)
{
    slab(t->s, t->c, t->x, t->y, t->a, x0, y0, x1, y1, col);
}

static void tv_disc(const Tv *t, float x, float y, float r, uint32_t col)
{
    Vec v = tv_at(t, x, y);
    draw_disc(t->s, v.x, v.y, r * t->c->zoom, col);
}

static void tv_line(const Tv *t, float x0, float y0, float x1, float y1, float r, uint32_t col)
{
    Vec a = tv_at(t, x0, y0), b = tv_at(t, x1, y1);
    draw_line(t->s, a.x, a.y, b.x, b.y, r * t->c->zoom, col);
}

static void tv_round(const Tv *t, float x0, float y0, float x1, float y1, float r, uint32_t col)
{
    tv_box(t, x0 + r, y0, x1 - r, y1, col);
    tv_box(t, x0, y0 + r, x1, y1 - r, col);
    tv_disc(t, x0 + r, y0 + r, r, col);
    tv_disc(t, x1 - r, y0 + r, r, col);
    tv_disc(t, x0 + r, y1 - r, r, col);
    tv_disc(t, x1 - r, y1 - r, r, col);
}

/* The picture: x -76..42, y -50..48. */
static void channel(const Tv *t, int mode, uint32_t f)
{
    int i;
    if (mode == MODE_FIGHT) {                           /* two tiny fighters */
        int hit = (f / 24) & 1;
        float jab = (f % 24) < 8 ? 14.0f : 4.0f;
        tv_box(t, -76, -50, 42, 48, 0x002858A8u);
        tv_box(t, -76, 16, 42, 48, 0x001C3C78u);
        for (i = 0; i < 2; i++) {
            float x = i ? 6.0f : -40.0f, d = i ? -1.0f : 1.0f, p = hit == i ? jab : 3.0f;
            uint32_t col = i ? 0x0060C8FFu : 0x00FF6A60u;
            float bob = sinf(f * 0.2f + i * 3) * 2;
            tv_disc(t, x, -26 + bob, 8, col);
            tv_line(t, x, -18 + bob, x - d * 2, 0, 3.5f, col);
            tv_line(t, x - d * 2, 0, x - d * 10, 16, 3.5f, col);
            tv_line(t, x - d * 2, 0, x + d * 8, 16, 3.5f, col);
            tv_line(t, x, -13 + bob, x + d * (8 + p), -14 + bob, 3, col);
        }
        if ((f % 24) < 8) {
            float x = hit ? -22.0f : -12.0f;
            for (i = 0; i < 6; i++)
                tv_line(t, x, -14, x + cosf(i * 1.047f) * 11, -14 + sinf(i * 1.047f) * 11, 2, 0x00FFE05Au);
        }
    } else if (mode == MODE_SURVIVE) {                  /* dynamite and a snake */
        char n[2] = { (char)('3' - (f / 40) % 3), 0 };
        uint32_t stick = (f / 10) & 1 ? 0x00FF5860u : 0x00D82838u;
        Vec v;
        tv_box(t, -76, -50, 42, 48, 0x00286838u);
        tv_box(t, -76, 18, 42, 48, 0x001C4828u);
        for (i = -1; i <= 1; i++) {
            tv_box(t, -30 + i * 17 - 7, -14, -30 + i * 17 + 7, 20, stick);
            tv_box(t, -30 + i * 17 - 7, -19, -30 + i * 17 + 7, -14, 0x00C8C0A8u);
        }
        tv_box(t, -56, -1, -4, 9, 0x00201820u);
        tv_line(t, -30, -19, -22, -31, 2, 0x00E8D8B0u);
        tv_disc(t, -22, -31, 4 + (f / 4) % 3, 0x00FFE05Au);
        for (i = 0; i < 12; i++)                        /* it slithers past */
            tv_disc(t, -66 + i * 7, 32 + sinf(f * 0.18f + i * 0.8f) * 4, i == 11 ? 6 : 4,
                    i == 11 ? 0x00D8F060u : 0x009BD24Au);
        v = tv_at(t, 20, -12);
        draw_text(t->s, (int)v.x, (int)v.y - 4 * (t->s->h / 120), t->s->h / 120, n, 0x00FFE05Au);
    } else if (mode == MODE_RANDOM) {                   /* who knows? */
        static const uint32_t BG[4] = { 0x00602890u, 0x00903060u, 0x00285890u, 0x00906028u };
        Vec v;
        tv_box(t, -76, -50, 42, 48, BG[(f / 14) % 4]);
        for (i = 0; i < 10; i++) {
            float a = f * 0.05f + i * 0.628f;
            tv_disc(t, -17 + cosf(a) * 44, -10 + sinf(a) * 30, 3 + (i & 1) * 2,
                    i & 1 ? 0x00FFE05Au : 0x0070F0FFu);
        }
        v = tv_at(t, -17, -10 + sinf(f * 0.15f) * 4);
        draw_text(t->s, (int)v.x, (int)v.y - 4 * (t->s->h / 90), t->s->h / 90, "?", 0x00FFFFFFu);
    } else {                                            /* she is watching */
        int red = (f / 70) & 1;
        float x = -17, y = -6 + sinf(f * 0.07f) * 3;
        tv_box(t, -76, -50, 42, 48, red ? 0x00681420u : 0x00145840u);
        tv_disc(t, x, y - 8, 30, 0x00100C18u);
        tv_box(t, x - 30, y - 8, x + 30, y + 40, 0x00100C18u);
        tv_disc(t, x, y, 21, 0x00F4ECF0u);
        tv_box(t, x - 23, y - 23, x + 23, y - 11, 0x00100C18u);
        for (i = -1; i <= 1; i += 2) {
            tv_disc(t, x + i * 9, y, 5.5f, 0x00200008u);
            if (red) tv_disc(t, x + i * 9, y, 3.2f, 0x00FF2030u);
            else tv_line(t, x + i * 9 - 4, y, x + i * 9 + 4, y, 1.5f, 0x00F4ECF0u);
        }
        tv_disc(t, 28, -36, 8, red ? 0x00FF3848u : 0x0050E870u);
    }
}

/* The old TV: hit it, snow, and then the channel is the mode. */
static void mode_tv(const Surface *s, const Camera *c, const Menu *m)
{
    static const char *const NAME[NMODES] = { "FIGHT", "SURVIVAL", "GREEN & RED", "RANDOM" };
    static const uint32_t LAMP[NMODES] = { 0x0060A8FFu, 0x0070FF80u, 0x00FF4050u, 0x00E070FFu };
    int hit = m->tv_t < 36, snow = m->tv_t < TV_STATIC, i, j;
    float k = hit ? (36 - m->tv_t) / 36.0f : 0;
    Tv t;
    int px = s->h / 190;
    Vec v;

    t.s = s; t.c = c;
    t.a = sinf(m->tv_t * 0.55f) * 0.2f * k + sinf(m->frame * 0.03f + 2) * 0.022f;
    t.x = TV_X; t.y = TV_Y - 8 * k;

    chain(s, c, t.x - 48, -220, t.x - 48, t.y - 60);
    chain(s, c, t.x + 48, -220, t.x + 48, t.y - 60);
    tv_line(&t, -12, -62, -44, -100, 2.5f, 0x00B8B8C8u);        /* antenna */
    tv_line(&t, -12, -62, 26, -106, 2.5f, 0x00B8B8C8u);
    tv_disc(&t, -44, -100, 5.5f, 0x00E8456Au);
    tv_disc(&t, 26, -106, 5.5f, 0x00E8456Au);
    tv_disc(&t, -12, -62, 11, 0x00383038u);
    tv_box(&t, -64, 58, -48, 72, 0x00402414u);                  /* feet */
    tv_box(&t, 48, 58, 64, 72, 0x00402414u);

    tv_round(&t, -92, -66, 92, 66, 20, 0x00281408u);            /* cabinet */
    tv_round(&t, -88, -62, 88, 62, 17, 0x009C5C28u);
    tv_round(&t, -84, -58, 84, 30, 14, 0x00B87838u);
    for (i = 0; i < 4; i++)                                     /* wood grain */
        tv_line(&t, -70 + i * 9, 55 - i % 2 * 3, 62 - i * 7, 55 - i % 2 * 3, 1, 0x00784018u);
    tv_line(&t, -68, -58, 60, -58, 2, 0x00E8B070u);
    tv_round(&t, -82, -55, 48, 53, 14, 0x00C8A860u);            /* brass rim */
    tv_round(&t, -79, -52, 45, 50, 12, 0x00181418u);

    if (snow) {
        uint32_t seed = m->frame / 2 * 2654435761u + 7u;
        static const uint32_t GREY[4] = { 0x00101014u, 0x00606068u, 0x00B0B0B8u, 0x00F8F8FFu };
        float bar = -50 + (float)((m->tv_t * 4) % 90);
        for (j = 0; j < 12; j++)
            for (i = 0; i < 14; i++) {
                float x = -76 + i * 118.0f / 14, y = -50 + j * 98.0f / 12;
                seed = seed * 1103515245u + 12345u;
                tv_box(&t, x, y, x + 9, y + 9, GREY[(seed >> 16) & 3]);
            }
        tv_box(&t, -76, bar, 42, bar + 9, 0x00202028u);
        tv_box(&t, -76, bar + 12, 42, bar + 14, 0x00FFFFFFu);
    } else if (m->tv_t < TV_STATIC + 10) {                      /* warming up */
        float h = 2 + 47.0f * (m->tv_t - TV_STATIC) / 10.0f;
        tv_box(&t, -76, -50, 42, 48, 0x00000000u);
        tv_box(&t, -76, -1 - h, 42, -1 + h, 0x00E8F4FFu);
    } else {
        channel(&t, m->mode, m->frame);
        tv_box(&t, -76, 28, 42, 48, 0x00101018u);               /* the caption */
        v = tv_at(&t, -17, 38);
        draw_text(s, (int)v.x, (int)v.y - 4 * px, px, NAME[m->mode], 0x00FFFFFFu);
    }
    tv_line(&t, -70, -44, -52, -44, 2.2f, 0x00D8E8F8u);         /* glass shine */
    tv_line(&t, -70, -44, -70, -30, 2.2f, 0x00D8E8F8u);

    for (i = 0; i < 2; i++) {                                   /* knobs */
        float y = -36.0f + i * 26, q = -1.6f + (i ? 0.3f : m->mode * 1.1f);
        tv_disc(&t, 67, y, 11, 0x00281408u);
        tv_disc(&t, 67, y, 8.5f, 0x00D8C8A0u);
        tv_line(&t, 67, y, 67 + cosf(q) * 8, y + sinf(q) * 8, 2, 0x00281408u);
    }
    for (i = 0; i < 4; i++)                                     /* speaker */
        tv_line(&t, 57, 14.0f + i * 7, 77, 14.0f + i * 7, 2, 0x00402414u);
    tv_disc(&t, 67, 47, 4.5f, snow && (m->frame / 4) & 1 ? 0x00FFFFFFu : LAMP[m->mode]);
    if (m->tv_t < 16)                                           /* sparks */
        for (i = 0; i < 9; i++) {
            float q = i * 0.7f + 0.3f, r = 80 + m->tv_t * 5.0f;
            tv_line(&t, cosf(q) * r, sinf(q) * r * 0.75f, cosf(q) * (r + 18), sinf(q) * (r + 18) * 0.75f,
                    2.5f, i & 1 ? 0x00FFE05Au : 0x00FFFFFFu);
        }
}

static void room_render(const Surface *s, const Menu *m)
{
    Camera c = { 0.0f, 138.0f, s->h / 540.0f };
    int px = s->h / 144, bob = (int)(sinf(m->frame * 0.05f) * s->h / 160);

    render_room(s, &m->room, &c);
    draw_text(s, s->w / 2, s->h / 14 + bob, s->h / 56, "STICK ARENA", 0x00FF6A5Cu);
    draw_text(s, s->w / 2, s->h * 22 / 100 + bob, px * 2 / 3, "PS3 EDITION", 0x00FFE05Au);
    wardrobe(s, &c, m);
    mode_tv(s, &c, m);
    play_bag(s, &c, m);
    render_actor(s, &m->room, &c);
    draw_text(s, s->w / 2, s->h * 91 / 100, px / 2 + 1,
              "KICK THE TV: MODE     KICK THE BAG: PLAY     START: MENU", 0x00D8D0E8u);
}

/* A rounded card with a title, over the darkened room or fight. */
static void card(const Surface *s, int half_w, int y0, int y1, const char *title)
{
    int cx = s->w / 2, e = s->h / 180;
    draw_shade(s, 0, 0, s->w, s->h, 0x00080410u, 150);
    rounded(s, cx - half_w - e, y0 - e, cx + half_w + e, y1 + e, 9 * e, 0x00FFD83Du);
    rounded(s, cx - half_w, y0, cx + half_w, y1, 8 * e, 0x00241C48u);
    rounded(s, cx - half_w / 2, y0 - 7 * e, cx + half_w / 2, y0 + 9 * e, 8 * e, 0x00E8456Au);
    draw_text(s, cx, y0 - 3 * e, s->h / 144, title, 0x00FFFFFFu);
}

static void button(const Surface *s, const Menu *m, int row, int y, const char *label)
{
    int sel = m->row == row, e = s->h / 180, px = s->h / 180;
    int half = s->w / 7 + (sel ? (int)(sinf(m->frame * 0.12f) * e) + e : 0);
    int cx = s->w / 2, h = 17 * e;
    if (sel)
        rounded(s, cx - half - e, y - e, cx + half + e, y + h + e, 8 * e, 0x00FFFFFFu);
    rounded(s, cx - half, y, cx + half, y + h, 7 * e, sel ? 0x00E8456Au : 0x00453878u);
    draw_text(s, cx, y + h / 2 - 4 * px, px, label, sel ? 0x00FFFFFFu : 0x00C8CCE8u);
}

void menu_render(const Surface *s, const Menu *m, const Game *g)
{
    int px = s->h / 144, i, h = s->h, w = s->w;
    int paused = m->screen == SCREEN_PAUSE || (m->screen == SCREEN_OPTIONS && m->back_to == SCREEN_PAUSE);
    (void)g;

    if (m->screen == SCREEN_GAME) return;
    if (m->screen == SCREEN_LOBBY) { lobby_render(s, m); return; }
    if (!paused) room_render(s, m);

    if (m->screen == SCREEN_HOME) {
        card(s, w / 4, h * 22 / 100, h * 78 / 100, "MENU");
        button(s, m, 0, h * 34 / 100, "BACK");
        button(s, m, 1, h * 47 / 100, "OPTIONS");
        button(s, m, 2, h * 60 / 100, "EXIT GAME");
    } else if (m->screen == SCREEN_PAUSE) {
        card(s, w / 4, h * 22 / 100, h * 78 / 100, "PAUSED");
        button(s, m, 0, h * 34 / 100, "RESUME");
        button(s, m, 1, h * 47 / 100, "OPTIONS");
        button(s, m, 2, h * 60 / 100, "MAIN MENU");
    } else if (m->screen == SCREEN_EXIT) {
        card(s, w / 4, h * 28 / 100, h * 72 / 100, "BYE?");
        draw_text(s, w / 2, h * 40 / 100, px, "EXIT THE GAME?", 0x00FFD83Du);
        draw_text(s, w / 2, h * 52 / 100, px, "CROSS: YES", 0x00FFFFFFu);
        draw_text(s, w / 2, h * 62 / 100, px, "CIRCLE: NO", 0x00FFFFFFu);
    } else if (m->screen == SCREEN_OPTIONS) {
        static const char *const HELP[] = {
            "CROSS / L1: JUMP", "SQUARE / R1: PUNCH OR SHOOT", "CIRCLE: KICK",
            "TRIANGLE: THROW WEAPON", "DOWN / L2: DUCK     RIGHT STICK: AIM",
        };
        card(s, w * 3 / 10, h * 10 / 100, h * 93 / 100, "OPTIONS");
        button(s, m, 0, h * 20 / 100, m->music ? "MUSIC: ON" : "MUSIC: OFF");
        button(s, m, 1, h * 32 / 100, m->sfx ? "SOUNDS: ON" : "SOUNDS: OFF");
        button(s, m, 2, h * 44 / 100, "BACK");
        for (i = 0; i < 5; i++)
            draw_text(s, w / 2, h * 60 / 100 + i * h / 17, px / 2 + 1, HELP[i], 0x00A8B0D8u);
    }
}
