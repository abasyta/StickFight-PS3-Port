/* Title, lobby, options and pause screens. */
#include <math.h>
#include <string.h>
#include "menu.h"

enum { L_YOU, L_FIGHTERS, L_BOT1, L_BOT2, L_BOT3, L_READY };

static const char *const COLOR_NAME[NCOLORS] = {
    "RED", "BLUE", "GREEN", "YELLOW", "PURPLE", "ORANGE", "TEAL", "WHITE"
};

void menu_init(Menu *m)
{
    int i;
    memset(m, 0, sizeof(*m));
    m->fighters = NPLAYERS;
    for (i = 0; i < NPLAYERS; i++) m->color[i] = i;
    m->music = m->sfx = 1;
}

static int rows(const Menu *m)
{
    return m->screen == SCREEN_TITLE ? 3 : m->screen == SCREEN_LOBBY ? L_READY + 1 :
           m->screen == SCREEN_OPTIONS ? 3 : 3;
}

static void go(Menu *m, int screen, int row)
{
    m->screen = screen;
    m->row = row;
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

unsigned int menu_update(Menu *m, const MenuInput *in, Game *g)
{
    int step = in->right - in->left, n;
    unsigned int sfx = 0;
    m->frame++;

    if (m->screen == SCREEN_GAME) {
        if (in->start) go(m, SCREEN_PAUSE, 0);
        return 0;
    }
    n = rows(m);
    if (in->up)   { m->row = (m->row + n - 1) % n; sfx |= SFX_BEEP; }
    if (in->down) { m->row = (m->row + 1) % n; sfx |= SFX_BEEP; }
    /* unused bot rows are skipped */
    if (m->screen == SCREEN_LOBBY)
        while (m->row >= L_BOT1 && m->row <= L_BOT3 && m->row - L_BOT1 + 1 >= m->fighters)
            m->row = in->up ? m->row - 1 : m->row + 1;
    if (in->ok || step) sfx |= SFX_PICKUP;

    switch (m->screen) {
    case SCREEN_TITLE:
        if (in->ok && m->row == 0) go(m, SCREEN_LOBBY, L_READY);
        else if (in->ok && m->row == 1) { m->back_to = SCREEN_TITLE; go(m, SCREEN_OPTIONS, 0); }
        else if (in->ok) m->screen = SCREEN_QUIT;
        break;
    case SCREEN_LOBBY:
        if (in->back) go(m, SCREEN_TITLE, 0);
        else if (m->row == L_YOU && step) cycle(m, 0, step);
        else if (m->row == L_FIGHTERS && step)
            m->fighters = 2 + (m->fighters - 2 + step + 3) % 3;
        else if (m->row >= L_BOT1 && m->row <= L_BOT3 && step)
            cycle(m, m->row - L_BOT1 + 1, step);
        else if ((in->ok && m->row == L_READY) || in->start) {
            game_start(g, m->fighters, m->color);
            m->screen = SCREEN_GAME;
        }
        break;
    case SCREEN_OPTIONS:
        if (m->row == 0 && (in->ok || step)) m->music = !m->music;
        else if (m->row == 1 && (in->ok || step)) m->sfx = !m->sfx;
        if (in->back || (in->ok && m->row == 2))
            go(m, m->back_to, m->back_to == SCREEN_TITLE ? 1 : 1);
        break;
    case SCREEN_PAUSE:
        if (in->back || in->start || (in->ok && m->row == 0)) m->screen = SCREEN_GAME;
        else if (in->ok && m->row == 1) { m->back_to = SCREEN_PAUSE; go(m, SCREEN_OPTIONS, 0); }
        else if (in->ok) go(m, SCREEN_TITLE, 0);
        break;
    }
    return sfx;
}

static void item(const Surface *s, const Menu *m, int row, int y, const char *label)
{
    int px = s->h / 144;
    int sel = m->row == row;
    if (sel) {
        int half = s->w / 5 + (int)(sinf(m->frame * 0.12f) * 8);
        draw_box(s, s->w / 2 - half, y - 2 * px, s->w / 2 + half, y + 9 * px, 0x00C8324Eu);
    }
    draw_text(s, s->w / 2, y, px, label, sel ? 0x00FFFFFFu : 0x00A8B4D0u);
}

static void puppet(const Surface *s, float x, float y, float k, uint32_t c, float t)
{
    float w = sinf(t) * 6 * k;
    draw_line(s, x, y - 34 * k, x + w * 0.4f, y - 68 * k, 4 * k, c);
    draw_line(s, x, y - 34 * k, x - 16 * k, y, 4 * k, c);
    draw_line(s, x, y - 34 * k, x + 16 * k, y, 4 * k, c);
    draw_line(s, x + w * 0.4f, y - 62 * k, x - 24 * k, y - 46 * k + w, 3.5f * k, c);
    draw_line(s, x + w * 0.4f, y - 62 * k, x + 24 * k, y - 46 * k - w, 3.5f * k, c);
    draw_disc(s, x + w * 0.6f, y - 82 * k, 13 * k, c);
}

static void backdrop(const Surface *s, const Menu *m)
{
    int i;
    for (i = 0; i < 16; i++)
        draw_box(s, 0, s->h * i / 16, s->w, s->h * (i + 1) / 16,
                 ((uint32_t)(10 + i * 2) << 16) | ((uint32_t)(12 + i) << 8) | (uint32_t)(30 + i * 2));
    for (i = 0; i < 9; i++)
        draw_disc(s, s->w * i / 8.0f, s->h * 1.08f, s->h * (0.18f + (i % 3) * 0.05f), 0x00141A30u);
    for (i = 0; i < 70; i++) {
        int x = (int)((i * 397u + m->frame / (2 + i % 3)) % (uint32_t)s->w);
        int y = (int)((i * 211u + m->frame * (1 + i % 2) / 2) % (uint32_t)s->h);
        draw_box(s, x, y, x + 3, y + 3, 0x005B6C9Cu);
    }
}

void menu_render(const Surface *s, const Menu *m, const Game *g)
{
    int px = s->h / 144, gap = s->h / 11, i;
    float k = s->h / 720.0f;
    (void)g;

    if (m->screen == SCREEN_GAME) return;
    if (m->screen != SCREEN_PAUSE) backdrop(s, m);

    if (m->screen == SCREEN_TITLE) {
        draw_text(s, s->w / 2, s->h / 8, s->h / 55, "STICK ARENA", 0x00FF5C57u);
        draw_text(s, s->w / 2, s->h * 30 / 100, px, "PS3 EDITION", 0x00FFD83Du);
        item(s, m, 0, s->h / 2, "PLAY");
        item(s, m, 1, s->h / 2 + gap, "OPTIONS");
        item(s, m, 2, s->h / 2 + gap * 2, "EXIT");
        for (i = 0; i < 4; i++)
            puppet(s, s->w * (i < 2 ? 0.10f + i * 0.11f : 0.79f + (i - 2) * 0.11f),
                   s->h * 0.82f - fabsf(sinf(m->frame * 0.05f + i * 1.3f)) * 90 * k,
                   1.2f * k, game_colors[m->color[i]], m->frame * 0.1f + i);
    } else if (m->screen == SCREEN_LOBBY) {
        draw_text(s, s->w / 2, s->h / 16, px * 2, "GET READY", 0x00FFD83Du);
        for (i = 0; i < m->fighters; i++) {
            float x = s->w / 2 + (i - (m->fighters - 1) * 0.5f) * s->w * 0.17f;
            draw_box(s, (int)(x - 60 * k), (int)(s->h * 0.40f), (int)(x + 60 * k),
                     (int)(s->h * 0.40f + 8 * k), 0x002C3A60u);
            puppet(s, x, s->h * 0.40f, k * 1.1f, game_colors[m->color[i]], m->frame * 0.08f + i);
            draw_text(s, (int)x, (int)(s->h * 0.43f), px / 2 + 1, i ? "BOT" : "YOU",
                      game_colors[m->color[i]]);
        }
        {
            char line[32];
            int y = s->h / 2 + px * 2, h = s->h / 13;
            strcpy(line, "COLOR: < "); strcat(line, COLOR_NAME[m->color[0]]); strcat(line, " >");
            item(s, m, L_YOU, y, line);
            strcpy(line, "FIGHTERS: < 0 >");
            line[12] = (char)('0' + m->fighters);
            item(s, m, L_FIGHTERS, y + h, line);
            for (i = 1; i < m->fighters; i++) {
                strcpy(line, "BOT 0: < "); line[4] = (char)('0' + i);
                strcat(line, COLOR_NAME[m->color[i]]); strcat(line, " >");
                item(s, m, L_BOT1 + i - 1, y + h * (1 + i), line);
            }
            item(s, m, L_READY, y + h * 5 + px * 2, "READY!");
        }
    } else if (m->screen == SCREEN_OPTIONS) {
        draw_text(s, s->w / 2, s->h / 12, px * 2, "OPTIONS", 0x00FFD83Du);
        item(s, m, 0, s->h / 4, m->music ? "MUSIC: ON" : "MUSIC: OFF");
        item(s, m, 1, s->h / 4 + gap, m->sfx ? "SOUNDS: ON" : "SOUNDS: OFF");
        item(s, m, 2, s->h / 4 + gap * 2, "BACK");
        {
            static const char *const HELP[] = {
                "CROSS / L1: JUMP", "SQUARE / R1: PUNCH OR SHOOT", "CIRCLE: KICK",
                "TRIANGLE: THROW WEAPON", "DOWN / L2: DUCK - TUCK LEGS IN AIR",
                "RIGHT STICK: AIM", "START: PAUSE   SELECT: NEXT STAGE",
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
