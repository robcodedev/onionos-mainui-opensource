/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/name_input.h"
#include "ui/drawing.h"
#include "ui/panels.h"
#include <string.h>

/* Four character rows and a six-control row on a ten-column grid.
 * Backspace occupies the last cell of row three in every layer. All
 * printable ASCII characters are available, including space below. */
static const char layers[3][41] = {
    "1234567890qwertyuiopasdfghjkl\bzxcvbnm,./",
    "!@#$%^&*()QWERTYUIOPASDFGHJKL\bZXCVBNM-_?",
    "1234567890%\\|=[]<>{}@#$_&-+()\b*\"':;!?`~/",
};

/* The bottom row's six keys over the grid's ten columns, as cells 40-49.
 * Drawing and navigation both read this table. */
enum {
    KEY_SHIFT,
    KEY_SYMBOLS,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_SPACE,
    KEY_OK,
    KEY_COUNT
};

static const struct {
    int first, span;
} bottom[KEY_COUNT] = {{40, 2}, {42, 2}, {44, 1}, {45, 1}, {46, 2}, {48, 2}};

static int bottom_key(int cell)
{
    for (int i = 0; i < KEY_COUNT; i++) {
        if (cell >= bottom[i].first && cell < bottom[i].first + bottom[i].span) {
            return i;
        }
    }
    return -1;
}

enum {
    LABEL_SHIFT,
    LABEL_ONCE,
    LABEL_CAPS,
    LABEL_SYMBOLS,
    LABEL_ABC,
    LABEL_LEFT,
    LABEL_RIGHT,
    LABEL_SPACE,
    LABEL_DELETE,
    LABEL_OK,
    LABEL_L2,
    LABEL_R2,
    LABEL_L,
    LABEL_R,
    LABEL_X,
    LABEL_Y,
    LABEL_START
};

static const char *const labels[] = {"SHIFT", "ONCE", "CAPS", "?#", "ABC", "<", ">", "SPACE", "DEL",
                                     "OK",    "L2",   "R2",   "L",  "R",   "X", "Y", "START"};
_Static_assert(sizeof labels / sizeof labels[0] == LABEL_START + 1 &&
                   sizeof((MainUINameInput *)0)->labels / sizeof(SDL_Surface *) == LABEL_START + 1,
               "One label, and one cached surface, per name");

static char key_character(const MainUINameInput *input, int index)
{
    return layers[input->symbols ? 2 : input->shift ? 1 : 0][index];
}

void mainui_name_input_close(MainUINameInput *input)
{
    SDL_Surface *owned[] = {input->normal,       input->focused,      input->wide_normal,
                            input->wide_focused, input->field,        input->caps,
                            input->caps_active,  input->symbols_icon, input->abc,
                            input->space,        input->erase,        input->accept,
                            input->hints[0],     input->hints[1],     input->hints[2],
                            input->hints[3],     input->hints[4],     input->select_button};
    for (size_t i = 0; i < sizeof owned / sizeof owned[0]; i++) {
        if (owned[i]) {
            SDL_FreeSurface(owned[i]);
        }
    }
    for (size_t i = 0; i < sizeof input->glyphs / sizeof input->glyphs[0]; i++) {
        if (input->glyphs[i]) {
            SDL_FreeSurface(input->glyphs[i]);
        }
    }
    for (size_t i = 0; i < sizeof input->labels / sizeof input->labels[0]; i++) {
        if (input->labels[i]) {
            SDL_FreeSurface(input->labels[i]);
        }
    }
    if (input->field_text) {
        SDL_FreeSurface(input->field_text);
    }
    *input = (MainUINameInput){0};
}

void mainui_name_input_open(MainUINameInput *input, const MainUITheme *theme, int title_id,
                            const char *initial)
{
    mainui_name_input_close(input);
    input->open = true;
    input->title_id = title_id;
    /* Preserve the original refusal to silently truncate legacy names. */
    if (initial && strlen(initial) < sizeof input->text) {
        strcpy(input->text, initial);
        /* The cursor at the end, as in stock: typing adds to the text. */
        input->cursor = strlen(input->text);
    }
    /* The theme's keyboard pictures, as 1.1.1 loaded them: the profile's
     * skin, the theme's, then the built-in theme's. None is required. */
    if (theme) {
        input->normal = mainui_theme_image(theme, "skin/bg-btn-01-n.png");
        input->focused = mainui_theme_image(theme, "skin/bg-btn-01-f.png");
        input->wide_normal = mainui_theme_image(theme, "skin/bg-btn-02-n.png");
        input->wide_focused = mainui_theme_image(theme, "skin/bg-btn-02-f.png");
        input->field = mainui_theme_image(theme, "skin/input.png");
        input->caps = mainui_theme_image(theme, "skin/icon-shift.png");
        input->caps_active = mainui_theme_image(theme, "skin/icon-shift-active.png");
        input->symbols_icon = mainui_theme_image(theme, "skin/icon-character.png");
        input->abc = mainui_theme_image(theme, "skin/icon-abc.png");
        input->space = mainui_theme_image(theme, "skin/icon-space.png");
        input->erase = mainui_theme_image(theme, "skin/icon-delete.png");
        input->accept = mainui_theme_image(theme, "skin/icon-OK.png");
        input->hints[0] = mainui_theme_image(theme, "skin/icon-L2.png");
        input->hints[1] = mainui_theme_image(theme, "skin/icon-R2.png");
        input->hints[2] = mainui_theme_image(theme, "skin/icon-x.png");
        input->hints[3] = mainui_theme_image(theme, "skin/icon-y.png");
        input->hints[4] = mainui_theme_image(theme, "skin/icon-START.png");
        /* Not in stock themes: then the footer writes "SELECT: ALL". */
        input->select_button = mainui_theme_image(theme, "skin/icon-SELECT-54.png");
    }
}

static bool continuation(char c)
{
    return ((unsigned char)c & 0xc0) == 0x80;
}

static size_t previous(const char *text, size_t cursor)
{
    if (cursor) {
        do {
            cursor--;
        } while (cursor && continuation(text[cursor]));
    }
    return cursor;
}

static size_t next(const char *text, size_t cursor)
{
    if (text[cursor]) {
        do {
            cursor++;
        } while (continuation(text[cursor]));
    }
    return cursor;
}

static void clamp_cursor(MainUINameInput *input)
{
    size_t length = strlen(input->text);
    if (input->cursor > length) {
        input->cursor = length;
    }
    while (input->cursor && continuation(input->text[input->cursor])) {
        input->cursor--;
    }
}

static void move_cursor(MainUINameInput *input, bool right)
{
    if (input->all_selected) {
        input->cursor = right ? strlen(input->text) : 0;
        input->all_selected = false;
    }
    else {
        input->cursor =
            right ? next(input->text, input->cursor) : previous(input->text, input->cursor);
    }
}

static void erase(MainUINameInput *input)
{
    if (input->all_selected) {
        input->text[0] = 0;
        input->cursor = 0;
        input->all_selected = false;
    }
    else if (input->cursor) {
        size_t start = previous(input->text, input->cursor);
        memmove(input->text + start, input->text + input->cursor,
                strlen(input->text + input->cursor) + 1);
        input->cursor = start;
    }
}

static bool character(MainUINameInput *input, unsigned code)
{
    char bytes[4];
    size_t count;
    if (code < 32 || code == 127 || (code >= 0xd800 && code <= 0xdfff) || code > 0xffff) {
        return false;
    }
    if (code < 0x80) {
        bytes[0] = (char)code;
        count = 1;
    }
    else if (code < 0x800) {
        bytes[0] = (char)(0xc0 | (code >> 6));
        bytes[1] = (char)(0x80 | (code & 63));
        count = 2;
    }
    else {
        bytes[0] = (char)(0xe0 | (code >> 12));
        bytes[1] = (char)(0x80 | ((code >> 6) & 63));
        bytes[2] = (char)(0x80 | (code & 63));
        count = 3;
    }
    size_t length = input->all_selected ? 0 : strlen(input->text);
    if (length + count >= sizeof input->text) {
        return false;
    }
    if (input->all_selected) {
        input->text[0] = 0;
        input->cursor = 0;
        input->all_selected = false;
    }
    memmove(input->text + input->cursor + count, input->text + input->cursor,
            length - input->cursor + 1);
    memcpy(input->text + input->cursor, bytes, count);
    input->cursor += count;
    if (input->shift == 1 && code != ' ' && !input->symbols) {
        input->shift = 0;
    }
    return true;
}

static void shift_key(MainUINameInput *input)
{
    if (input->symbols) {
        return;
    }
    Uint32 now = SDL_GetTicks();
    if (input->shift == 1 && input->shift_tapped && now - input->shift_at <= 300) {
        input->shift = 2;
        input->shift_tapped = false;
    }
    else {
        input->shift = input->shift ? 0 : 1;
        input->shift_tapped = input->shift == 1;
        input->shift_at = now;
    }
}

void mainui_name_input_release(MainUINameInput *input, SDLKey key)
{
    if (key == SDLK_RETURN) {
        input->a_down = false;
    }
    else if (key == SDLK_HOME) {
        input->shift_down = false;
    }
    else if (key == SDLK_END) {
        input->symbols_down = false;
    }
    else if (key == SDLK_RCTRL) {
        if (input->select_down && !input->select_combo) {
            input->cursor = strlen(input->text);
            input->all_selected = input->cursor != 0;
            input->error[0] = 0;
        }
        input->select_down = input->select_combo = false;
    }
}

void mainui_name_input_reset_keys(MainUINameInput *input)
{
    input->a_down = input->shift_down = input->symbols_down = input->shift_tapped = false;
    input->select_down = input->select_combo = false;
}

MainUINameResult mainui_name_input_key(MainUINameInput *input, const SDL_keysym *key)
{
    /* Select alone selects all, on release. A keymon Select chord must
     * neither replace the input nor change its layer/cursor. */
    if (key->sym == SDLK_RCTRL) {
        input->select_down = true;
        input->shift_tapped = false;
        return NAME_EDITING;
    }
    if (input->select_down) {
        input->select_combo = true;
        if (key->sym == SDLK_PAGEUP || key->sym == SDLK_PAGEDOWN || key->sym == SDLK_HOME ||
            key->sym == SDLK_END) {
            return NAME_EDITING;
        }
        /* Keymon may have grabbed the Select release. A regular key (in
         * particular B) must never be blocked indefinitely by that chord. */
        input->select_down = false;
    }
    clamp_cursor(input);
    int selected = input->selected;
    bool shift =
        key->sym == SDLK_HOME || (key->sym == SDLK_RETURN && bottom_key(selected) == KEY_SHIFT);
    if (!shift) {
        input->shift_tapped = false;
    }
    input->error[0] = 0;
    switch (key->sym) {
    case SDLK_ESCAPE:
    case SDLK_LCTRL:
        return NAME_CANCEL;
    case SDLK_F2:
        return NAME_SUBMIT;
    case SDLK_LEFT:
    case SDLK_RIGHT: {
        bool left = key->sym == SDLK_LEFT;
        if (selected >= 40) {
            /* From key to key, onto a wide key's first column. */
            int next = (bottom_key(selected) + (left ? KEY_COUNT - 1 : 1)) % KEY_COUNT;
            input->selected = bottom[next].first;
        }
        else {
            input->selected = selected / 10 * 10 + (selected % 10 + (left ? 9 : 1)) % 10;
        }
        break;
    }
    case SDLK_UP:
        input->selected = (selected + 40) % 50;
        break;
    case SDLK_DOWN:
        input->selected = (selected + 10) % 50;
        break;
    case SDLK_HOME:
        if (!input->shift_down) {
            shift_key(input);
        }
        input->shift_down = true;
        break;
    case SDLK_END:
        if (!input->symbols_down) {
            input->symbols = !input->symbols;
        }
        input->symbols_down = true;
        break;
    case SDLK_PAGEUP:
    case SDLK_PAGEDOWN:
        move_cursor(input, key->sym == SDLK_PAGEDOWN);
        break;
    case SDLK_LSHIFT:
        character(input, ' ');
        break;
    case SDLK_LALT:
    case SDLK_BACKSPACE:
        erase(input);
        break;
    case SDLK_RETURN: {
        bool repeat = input->a_down;
        input->a_down = true;
        if (selected < 40) {
            char c = key_character(input, selected);
            if (c == '\b') {
                erase(input);
            }
            else {
                character(input, (unsigned char)c);
            }
        }
        else {
            switch (bottom_key(selected)) {
            case KEY_SHIFT:
                if (!repeat) {
                    shift_key(input);
                }
                break;
            case KEY_SYMBOLS:
                if (!repeat) {
                    input->symbols = !input->symbols;
                }
                break;
            case KEY_LEFT:
            case KEY_RIGHT:
                move_cursor(input, bottom_key(selected) == KEY_RIGHT);
                break;
            case KEY_SPACE:
                character(input, ' ');
                break;
            default:
                if (!repeat) {
                    return NAME_SUBMIT;
                }
                break;
            }
        }
        break;
    }
    default:
        if (key->unicode) {
            character(input, key->unicode);
        }
        break;
    }
    return NAME_EDITING;
}

/* Key text is in the list color, as in 1.1.1, but white in Search, as stock
 * draws it. The field's own text is black on skin/input.png, as stock's. */
static SDL_Color key_color(const MainUINameInput *input, const MainUITheme *theme)
{
    return input->title_id == 153 ? (SDL_Color){255, 255, 255, 0} : theme->color;
}

static const SDL_Color black = {0, 0, 0, 0}, white = {255, 255, 255, 0};

static void fill(SDL_Surface *screen, int x, int y, int w, int h, int r, int g, int b)
{
    SDL_Rect rect = {(Sint16)x, (Sint16)y, (Uint16)w, (Uint16)h};
    SDL_FillRect(screen, &rect, SDL_MapRGB(screen->format, r, g, b));
}

static TTF_Font *field_font(const MainUITheme *theme)
{
    return TTF_FontHeight(theme->menu_font) <= 48 ? theme->menu_font : theme->description_font;
}

static void draw_field(MainUINameInput *input, SDL_Surface *screen, MainUITheme *theme)
{
    if (input->field) {
        mainui_blit(screen, input->field, 24, 64);
    }
    else {
        /* Without input.png, a light field, so the text stays black. */
        fill(screen, 24, 64, 592, 52, 224, 224, 224);
    }
    SDL_Rect clip = {40, 66, 560, 48};
    if (*input->error) {
        /* As 1.1.1 shows a refused input. */
        SDL_Rect area = {24, 66, 592, 48};
        SDL_FillRect(screen, &area, SDL_MapRGB(screen->format, 0, 0, 0));
        SDL_SetClipRect(screen, &area);
        mainui_label(screen, theme->description_font, theme->color, input->error, 28, 90);
        SDL_SetClipRect(screen, NULL);
        return;
    }
    SDL_SetClipRect(screen, &clip);
    clamp_cursor(input);
    char shown[128];
    size_t length = strlen(input->text);
    if (input->secret) {
        /* One mask per byte, as before. No raw password reaches SDL_ttf or
         * the shared theme text cache. */
        memset(shown, '*', length);
        shown[length] = 0;
    }
    else {
        memcpy(shown, input->text, length + 1);
    }
    TTF_Font *font = field_font(theme);
    /* The text and cursor are black, as stock's, or keyboard.color. A
     * selection is a box in that color, its text white or black, whichever
     * stands out more. The kept surface is redrawn when the text or its
     * selection changes. */
    SDL_Color ink = theme->keyboard_color_set ? theme->keyboard_color : black;
    SDL_Color selected = ink.r * 299 + ink.g * 587 + ink.b * 114 > 128000 ? black : white;
    if (strcmp(shown, input->shown) || input->field_selected != input->all_selected ||
        (*shown && !input->field_text)) {
        if (input->field_text) {
            SDL_FreeSurface(input->field_text);
        }
        input->field_text =
            *shown ? TTF_RenderUTF8_Blended(font, shown, input->all_selected ? selected : ink)
                   : NULL;
        input->field_selected = input->all_selected;
        strcpy(input->shown, shown);
    }
    int advance = 0;
    if (input->cursor) {
        shown[input->cursor] = 0;
        if (TTF_SizeUTF8(font, shown, &advance, NULL)) {
            advance = 0;
        }
    }
    SDL_Surface *text = input->field_text;
    int max_offset = text && text->w >= clip.w ? text->w - clip.w + 2 : 0;
    if (input->field_offset > max_offset) {
        input->field_offset = max_offset;
    }
    if (advance < input->field_offset) {
        input->field_offset = advance;
    }
    else if (advance - input->field_offset > clip.w - 2) {
        input->field_offset = advance - clip.w + 2;
    }
    int x = clip.x - input->field_offset;
    int height = TTF_FontHeight(font) < clip.h ? TTF_FontHeight(font) : clip.h;
    if (text) {
        if (input->all_selected) {
            /* 4 px wider than the text on each side, also past the text's
             * own clip, but not past the field. */
            SDL_Rect box = {(Sint16)(clip.x - 4), clip.y, (Uint16)(clip.w + 8), clip.h};
            SDL_SetClipRect(screen, &box);
            fill(screen, x - 4, 90 - height / 2, text->w + 8, height, ink.r, ink.g, ink.b);
            SDL_SetClipRect(screen, &clip);
        }
        mainui_blit(screen, text, x, 90 - text->h / 2);
    }
    if (!input->all_selected) {
        fill(screen, x + advance, 90 - height / 2, 2, height, ink.r, ink.g, ink.b);
    }
    SDL_SetClipRect(screen, NULL);
}

/* Words for keys without a picture, and text hints, are drawn in the
 * description font; the characters in the list font while it fits a key. */
static SDL_Surface *label(MainUINameInput *input, const MainUITheme *theme, int id)
{
    if (!input->labels[id]) {
        input->labels[id] =
            TTF_RenderUTF8_Blended(theme->description_font, labels[id], key_color(input, theme));
    }
    return input->labels[id];
}

static SDL_Surface *glyph(MainUINameInput *input, const MainUITheme *theme, unsigned char c)
{
    if (!input->glyphs[c]) {
        char value[] = {(char)c, 0};
        TTF_Font *font =
            TTF_FontHeight(theme->menu_font) <= 52 ? theme->menu_font : theme->description_font;
        input->glyphs[c] = TTF_RenderUTF8_Blended(font, value, key_color(input, theme));
    }
    return input->glyphs[c];
}

/* One key, clipped to its 52 px high box as in 1.1.1. A theme's pictures
 * are never scaled or left out: when a key's picture or word and its hint
 * do not both fit, the hint is left out. A wide key keeps 1.1.1's
 * arrangement, its hint on the right; a narrow one has its hint above. */
static void draw_key(SDL_Surface *screen, int x, int y, int width, SDL_Surface *background,
                     bool selected, SDL_Surface *content, SDL_Surface *hint, bool bar,
                     SDL_Color color)
{
    SDL_Rect clip = {(Sint16)x, (Sint16)y, (Uint16)width, 52};
    SDL_SetClipRect(screen, &clip);
    if (background) {
        mainui_blit(screen, background, x, y);
    }
    else {
        int shade = selected ? 112 : 64;
        fill(screen, x, y, width, 52, shade, shade, shade);
    }
    int content_w = content ? content->w : 0, content_h = content ? content->h : 0;
    int left = width, top = 0;
    if (hint && width > 52) {
        /* 1.1.1 kept 6 px after a wide START picture and 13 after others. */
        int reserved = hint->w + (hint->w > 40 ? 6 : 13);
        if (content_w + reserved <= width) {
            mainui_blit(screen, hint, x + width - reserved, y + (52 - hint->h) / 2);
            left = width - reserved;
        }
    }
    else if (hint && hint->h + content_h + 2 <= 52 && hint->w + 8 <= width) {
        mainui_blit(screen, hint, x + width - hint->w - 4, y + 1);
        top = hint->h + 1;
    }
    if (content) {
        int cx = x + (left - content_w) / 2, cy = y + top + (52 - top - content_h) / 2;
        mainui_blit(screen, content, cx, cy);
        if (bar && cy + content_h + 4 <= y + 52) {
            /* Caps Lock: a bar under the Shift picture. */
            fill(screen, cx, cy + content_h + 2, content_w, 2, color.r, color.g, color.b);
        }
    }
    SDL_SetClipRect(screen, NULL);
}

void mainui_name_input_draw(MainUINameInput *input, SDL_Surface *screen, MainUITheme *theme)
{
    SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 24, 24, 24));
    mainui_blit(screen, theme->background, 0, 0);
    const char *fallback = input->title_id == 151   ? "Input SSID"
                           : input->title_id == 152 ? "Input Password"
                           : input->title_id == 153 ? "Search"
                           : input->title_id == 400 ? "Create folder"
                                                    : "Rename folder";
    const char *title = mainui_translate(input->title_id, fallback);
    if (theme->title_left) {
        bool wifi = input->title_id == 151 || input->title_id == 152;
        bool folder = input->title_id == 400 || input->title_id == 403;
        const char *parent = wifi     ? mainui_translate(131, "Wi-Fi")
                             : folder ? mainui_translate(1, "Favorites")
                                      : NULL;
        mainui_draw_page_header(screen, theme, parent, title,
                                wifi                     ? MAINUI_HEADER_WIFI
                                : folder                 ? MAINUI_HEADER_FAVORITES
                                : input->title_id == 153 ? MAINUI_HEADER_SEARCH
                                                         : MAINUI_HEADER_NONE,
                                NULL);
    }
    else {
        mainui_draw_header(screen, theme, title);
    }
    /* Stock ImeWindow clears only the area between the shared frame bars. */
    fill(screen, 0, 62, 640, 358, 0, 0, 0);
    draw_field(input, screen, theme);
    SDL_Color color = key_color(input, theme);
    for (int i = 0; i < 40; i++) {
        bool selected = i == input->selected;
        unsigned char c = (unsigned char)key_character(input, i);
        SDL_Surface *content = glyph(input, theme, c), *hint = NULL;
        if (c == '\b') {
            content = input->erase ? input->erase : label(input, theme, LABEL_DELETE);
            hint = input->hints[3] ? input->hints[3] : label(input, theme, LABEL_Y);
        }
        draw_key(screen, 24 + i % 10 * 60, 126 + i / 10 * 60, 52,
                 selected ? input->focused : input->normal, selected, content, hint, false, color);
    }
    SDL_Surface *shift = input->shift ? input->caps_active : input->caps;
    SDL_Surface *contents[KEY_COUNT] = {
        shift ? shift
              : label(input, theme,
                      input->shift == 2 ? LABEL_CAPS
                      : input->shift    ? LABEL_ONCE
                                        : LABEL_SHIFT),
        input->symbols
            ? (input->abc ? input->abc : label(input, theme, LABEL_ABC))
            : (input->symbols_icon ? input->symbols_icon : label(input, theme, LABEL_SYMBOLS)),
        label(input, theme, LABEL_LEFT),
        label(input, theme, LABEL_RIGHT),
        input->space ? input->space : label(input, theme, LABEL_SPACE),
        input->accept ? input->accept : label(input, theme, LABEL_OK)};
    SDL_Surface *hints[KEY_COUNT] = {
        input->hints[0] ? input->hints[0] : label(input, theme, LABEL_L2),
        input->hints[1] ? input->hints[1] : label(input, theme, LABEL_R2),
        label(input, theme, LABEL_L),
        label(input, theme, LABEL_R),
        input->hints[2] ? input->hints[2] : label(input, theme, LABEL_X),
        input->hints[4] ? input->hints[4] : label(input, theme, LABEL_START)};
    for (int i = 0; i < KEY_COUNT; i++) {
        bool wide = bottom[i].span > 1;
        bool selected = bottom_key(input->selected) == i;
        SDL_Surface *background = wide ? (selected ? input->wide_focused : input->wide_normal)
                                       : (selected ? input->focused : input->normal);
        draw_key(screen, 24 + (bottom[i].first - 40) * 60, 362, bottom[i].span * 60 - 8, background,
                 selected, contents[i], hints[i], i == KEY_SHIFT && shift && input->shift == 2,
                 color);
    }
    mainui_draw_keyboard_footer(screen, theme, input->select_button);
}
