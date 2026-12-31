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
        sfx |= SFX_PUNCH | SFX_ZAP;
    }
    if (struck(m, BAG_X, BAG_Y, BAG_HW, BAG_HH)) {
        m->bag_push = m->room.pl[0].dir * 1.0f;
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

/* The old TV: hit it and the channel is the mode. */
static void mode_tv(const Surface *s, const Camera *c, const Menu *m)
{
    static const char *const NAME[NMODES] = { "FIGHT", "SURVIVAL", "GREEN & RED" };
    static const uint32_t SCREEN[NMODES] = { 0x002858A8u, 0x00286838u, 0x00302040u };
    float k = m->tv_t < 24 ? (24 - m->tv_t) / 24.0f : 0;
    float a = sinf(m->tv_t * 0.9f) * 0.3f * k + sinf(m->frame * 0.03f + 2) * 0.025f;
    float x = TV_X, y = TV_Y - 14 * k;
    int px = s->h / 190, i;
    Vec v, w;

    chain(s, c, x - 44, -220, x - 44, y - TV_HH);
    chain(s, c, x + 44, -220, x + 44, y - TV_HH);
    v = render_point(s, c, x - 8, y - TV_HH);
    w = render_point(s, c, x - 34, y - TV_HH - 34);
    draw_line(s, v.x, v.y, w.x, w.y, 4 * c->zoom, 0x00C8C8D0u);
    w = render_point(s, c, x + 24, y - TV_HH - 40);
    draw_line(s, v.x, v.y, w.x, w.y, 4 * c->zoom, 0x00C8C8D0u);
    slab(s, c, x, y, a, -TV_HW - 4, -TV_HH - 4, TV_HW + 4, TV_HH + 4, 0x00201410u);
    slab(s, c, x, y, a, -TV_HW, -TV_HH, TV_HW, TV_HH, 0x00B07840u);
    slab(s, c, x, y, a, -TV_HW + 8, -TV_HH + 8, TV_HW - 26, TV_HH - 8,
         m->tv_t < 10 ? 0x00B0B0B8u : SCREEN[m->mode]);
    for (i = 0; i < 2; i++)                             /* knobs */
        slab(s, c, x, y, a, TV_HW - 19, -26.0f + i * 28, TV_HW - 6, -13.0f + i * 28, 0x00402818u);
    if (m->tv_t < 10) {                                 /* static */
        for (i = 0; i < 26; i++) {
            float sx = -TV_HW + 10 + (i * 37 + m->tv_t * 53) % 110;
            float sy = -TV_HH + 10 + (i * 61 + m->tv_t * 29) % 92;
            slab(s, c, x, y, a, sx, sy, sx + 12, sy + 5, i & 1 ? 0x00303038u : 0x00FFFFFFu);
        }
        return;
    }
    if (m->mode == MODE_FIGHT) {                        /* two fists meeting */
        slab(s, c, x - 9, y - 12, a, -36, -10, -6, 12, 0x00FF5C57u);
        slab(s, c, x - 9, y - 12, a, 6, -10, 36, 12, 0x004FB8FFu);
        slab(s, c, x - 9, y - 12, a, -4, -22, 4, 24, 0x00FFE05Au);
    } else if (m->mode == MODE_SURVIVE) {               /* dynamite */
        for (i = -1; i <= 1; i++)
            slab(s, c, x - 9, y - 12, a, i * 16.0f - 7, -18, i * 16.0f + 7, 22, 0x00E83840u);
        slab(s, c, x - 9, y - 12, a, -25, -2, 25, 8, 0x00201820u);
        slab(s, c, x - 9, y - 12, a, -2, -30, 2, -18, 0x00FFE05Au);
    } else {                                            /* her eyes */
        slab(s, c, x - 9, y - 12, a, -22, -24, 22, 22, 0x00101018u);
        slab(s, c, x - 9, y - 12, a, -15, -12, 15, 22, 0x00E8F0FFu);
        slab(s, c, x - 9, y - 12, a, -10, -3, -3, 4, 0x00FF2030u);
        slab(s, c, x - 9, y - 12, a, 3, -3, 10, 4, 0x00FF2030u);
    }
    v = render_point(s, c, x - 9, y + 28);
    draw_text(s, (int)v.x, (int)v.y - 4 * px, px, NAME[m->mode], 0x00FFFFFFu);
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
