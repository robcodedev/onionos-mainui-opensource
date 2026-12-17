/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/modern_dialog.h"
#include "ui/drawing.h"
#include "ui/image_scale.h"
#include "ui/panels.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* RedOnion's dialog, in logical 640x480 pixels. */
enum {
    WIDTH = 500,
    NARROWEST = 240,
    PADDING = 24,
    RADIUS = 16,
    BUTTON_WIDTH = 220,
    BUTTON_HEIGHT = 46,
    BUTTON_GAP = 12,
    BUTTON_RADIUS = 10,
    OUTLINE = 2,
    BUTTON_PADDING = 12,
    TITLE_GAP = 8,
    ICON_HEIGHT = 26,
    ICON_GAP = 8,
    LINES = 5,
    NOTE_LINES = 9,
    LINE_BYTES = 256,
    FONT_SLOTS = 6
};

struct MainUIModernDialog {
    SDL_Surface *overlay;
    /* A and B, fitted to a box (the theme's own when small enough). */
    SDL_Surface *icons[2];
    bool icon_owned[2], icons_made;

    /* Smaller title, list and hint fonts, least recently used out. */
    struct {
        TTF_Font *font;
        int size;
        MainUIDialogFont role;
        unsigned used;
    } fonts[FONT_SLOTS];

    unsigned clock;
    /* The fonts a dialog being laid out and drawn has chosen: never
     * closed to make room for another until it is drawn. */
    TTF_Font *pinned[2];
    /* The last dialog drawn and what it showed; NULL panel: it did not fit. */
    SDL_Surface *panel;
    char *key;
};

typedef struct {
    TTF_Font *title_font, *body_font;
    char title[512];
    char lines[NOTE_LINES][LINE_BYTES];
    int count, widest, title_width;
} Layout;

static struct MainUIModernDialog *resources(MainUITheme *theme)
{
    if (!theme->modern_dialog) {
        theme->modern_dialog = calloc(1, sizeof *theme->modern_dialog);
    }
    return theme->modern_dialog;
}

void mainui_modern_dialog_free(MainUITheme *theme)
{
    struct MainUIModernDialog *m = theme->modern_dialog;
    if (!m) {
        return;
    }
    for (int i = 0; i < FONT_SLOTS; i++) {
        if (m->fonts[i].font) {
            TTF_CloseFont(m->fonts[i].font);
        }
    }
    for (int i = 0; i < 2; i++) {
        if (m->icon_owned[i]) {
            SDL_FreeSurface(m->icons[i]);
        }
    }
    if (m->overlay) {
        SDL_FreeSurface(m->overlay);
    }
    if (m->panel) {
        SDL_FreeSurface(m->panel);
    }
    free(m->key);
    free(m);
    theme->modern_dialog = NULL;
}

void mainui_dialog_overlay(SDL_Surface *screen, MainUITheme *theme)
{
    if (!theme->dialog.modern || theme->dialog.overlay <= 0) {
        return;
    }
    struct MainUIModernDialog *m = resources(theme);
    if (!m) {
        return;
    }
    SDL_PixelFormat *format = screen->format;
    if (m->overlay && (m->overlay->w != screen->w || m->overlay->h != screen->h ||
                       m->overlay->format->BitsPerPixel != format->BitsPerPixel)) {
        SDL_FreeSurface(m->overlay);
        m->overlay = NULL;
    }
    if (!m->overlay) {
        m->overlay = SDL_CreateRGBSurface(SDL_SWSURFACE, screen->w, screen->h, format->BitsPerPixel,
                                          format->Rmask, format->Gmask, format->Bmask, 0);
        if (!m->overlay) {
            return;
        }
        SDL_FillRect(m->overlay, NULL, SDL_MapRGB(m->overlay->format, 0, 0, 0));
        SDL_SetAlpha(m->overlay, SDL_SRCALPHA, (Uint8)((theme->dialog.overlay * 255 + 50) / 100));
    }
    SDL_BlitSurface(m->overlay, NULL, screen, NULL);
}

static unsigned upper_code(unsigned c)
{
    if (c >= 'a' && c <= 'z') {
        return c - 32;
    }
    if (c >= 0xe0 && c <= 0xfe && c != 0xf7) {
        return c - 0x20;
    }
    if (c == 0xff) {
        return 0x178;
    }
    if (c == 0x131) {
        return 'I';
    }
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177)) {
        return c & ~1u; /* Pairs: capital even, small odd. */
    }
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e)) {
        return c & 1 ? c : c - 1; /* Pairs: capital odd, small even. */
    }
    if (c == 0x3c2) {
        return 0x3a3; /* Final sigma. */
    }
    if ((c >= 0x3b1 && c <= 0x3c9) || (c >= 0x430 && c <= 0x44f)) {
        return c - 0x20;
    }
    if (c >= 0x450 && c <= 0x45f) {
        return c - 0x50;
    }
    return c;
}

void mainui_dialog_upper(const char *text, char *out, size_t size)
{
    size_t used = 0;
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    while (*p) {
        size_t length = 1;
        unsigned c = *p;
        if (c >= 0xc0 && c < 0xe0 && (p[1] & 0xc0) == 0x80) {
            length = 2;
            c = upper_code((c & 0x1fu) << 6 | (p[1] & 0x3fu));
        }
        else if (c < 0x80) {
            c = upper_code(c);
        }
        else {
            /* Copied as it is: no capitals past U+07FF, or not UTF-8. */
            while (length < 4 && (p[length] & 0xc0) == 0x80) {
                length++;
            }
            if (used + length >= size) {
                break;
            }
            memcpy(out + used, p, length);
            used += length;
            p += length;
            continue;
        }
        char encoded[2] = {(char)c, 0};
        size_t bytes = 1;
        if (c >= 0x80) {
            encoded[0] = (char)(0xc0 | c >> 6);
            encoded[1] = (char)(0x80 | (c & 0x3f));
            bytes = 2;
        }
        if (used + bytes >= size) {
            break;
        }
        memcpy(out + used, encoded, bytes);
        used += bytes;
        p += length;
    }
    if (size) {
        out[used] = 0;
    }
}

/* A title, list or hint font at size: the theme's own at its size, else
 * opened once and kept among the last FONT_SLOTS. */
static TTF_Font *font_at(MainUITheme *theme, struct MainUIModernDialog *m, MainUIDialogFont role,
                         int size)
{
    if (size == theme->dialog.sizes[role]) {
        return role == MAINUI_DIALOG_TITLE_FONT  ? theme->title_font
               : role == MAINUI_DIALOG_LIST_FONT ? theme->font
                                                 : theme->hint_font;
    }
    int slot = -1;
    for (int i = 0; i < FONT_SLOTS; i++) {
        TTF_Font *font = m->fonts[i].font;
        if (font && m->fonts[i].size == size && m->fonts[i].role == role) {
            m->fonts[i].used = ++m->clock;
            return font;
        }
        bool pinned = font && (font == m->pinned[0] || font == m->pinned[1]);
        if (!pinned && (slot < 0 || m->fonts[i].used < m->fonts[slot].used)) {
            slot = i;
        }
    }
    TTF_Font *font = mainui_theme_dialog_font(theme, role, size);
    if (!font) {
        return NULL;
    }
    if (m->fonts[slot].font) {
        TTF_CloseFont(m->fonts[slot].font);
    }
    m->fonts[slot].font = font;
    m->fonts[slot].size = size;
    m->fonts[slot].role = role;
    m->fonts[slot].used = ++m->clock;
    return font;
}

static int width_of(TTF_Font *font, const char *text)
{
    int width = 0;
    return TTF_SizeUTF8(font, text, &width, NULL) ? 0 : width;
}

/* The longest start of text, at a character boundary, no wider than width:
 * at least one character, so a line always moves on. */
static size_t fit_prefix(TTF_Font *font, const char *text, size_t length, int width)
{
    char line[LINE_BYTES];
    size_t low = 0, high = length < LINE_BYTES - 1 ? length : LINE_BYTES - 1, best = 0;
    while (low < high) {
        size_t middle = low + (high - low + 1) / 2;
        size_t end = middle;
        while (end < length && end && ((unsigned char)text[end] & 0xc0) == 0x80) {
            --end;
        }
        memcpy(line, text, end);
        line[end] = 0;
        if (end && width_of(font, line) <= width) {
            best = end > best ? end : best;
            low = middle;
        }
        else {
            high = middle - 1;
        }
    }
    if (!best) {
        do {
            best++;
        } while (best < length && ((unsigned char)text[best] & 0xc0) == 0x80);
    }
    return best;
}

/* text's lines no wider than width: at each "\n", then at spaces, and in a
 * word only when it is wider than a line. most + 1 when more would be
 * needed: nothing is silently left out. */
static int wrap(TTF_Font *font, const char *text, int width, char lines[][LINE_BYTES], int most,
                int *widest)
{
    int count = 0;
    *widest = 0;
    if (!text || !*text) {
        return 0;
    }
    for (const char *p = text;;) {
        const char *end = strchr(p, '\n');
        size_t length = end ? (size_t)(end - p) : strlen(p);
        size_t at = 0;
        do {
            size_t rest = length - at;
            size_t cut = rest ? fit_prefix(font, p + at, rest, width) : 0;
            if (cut < rest && p[at + cut] != ' ') {
                for (size_t i = cut; i > 0; i--) {
                    if (p[at + i - 1] == ' ') {
                        cut = i - 1 ? i - 1 : cut;
                        break;
                    }
                }
            }
            if (count == most) {
                return most + 1;
            }
            memcpy(lines[count], p + at, cut);
            lines[count][cut] = 0;
            int w = width_of(font, lines[count]);
            *widest = w > *widest ? w : *widest;
            count++;
            at += cut;
            while (at < length && p[at] == ' ') {
                at++;
            }
        } while (at < length);
        if (!end) {
            break;
        }
        p = end + 1;
    }
    return count;
}

/* Sizes tried for a text that does not fit: 2 at a time, down to tenths
 * of the theme's size, 12 at least. */
static int smallest(int size, int tenths)
{
    int least = size * tenths / 10;
    return least < 12 ? (size < 12 ? size : 12) : least;
}

/* The role's largest font, down to tenths of its size, in which each of
 * the n texts fits its room; else the smallest, to shorten them in. */
static TTF_Font *fitting(MainUITheme *theme, struct MainUIModernDialog *m, MainUIDialogFont role,
                         int tenths, const char *const texts[], const int rooms[], int n)
{
    TTF_Font *found = NULL;
    int base = theme->dialog.sizes[role];
    for (int size = base; size >= smallest(base, tenths); size -= 2) {
        TTF_Font *font = font_at(theme, m, role, size);
        if (!font) {
            continue;
        }
        found = font;
        bool fits = true;
        for (int i = 0; fits && i < n; i++) {
            fits = width_of(font, texts[i]) <= rooms[i];
        }
        if (fits) {
            break;
        }
    }
    return found;
}

static bool lay_out(MainUITheme *theme, struct MainUIModernDialog *m, const MainUIDialog *d,
                    Layout *l)
{
    int inner = WIDTH - 2 * PADDING;
    l->title_font = NULL;
    l->title[0] = 0;
    l->title_width = 0;
    if (d->title && *d->title) {
        char upper[512];
        mainui_dialog_upper(d->title, upper, sizeof upper);
        const char *texts[] = {upper};
        l->title_font = fitting(theme, m, MAINUI_DIALOG_TITLE_FONT, 7, texts, &inner, 1);
        if (!l->title_font) {
            return false;
        }
        m->pinned[0] = l->title_font; /* Kept while the body's size is found. */
        l->title_width = width_of(l->title_font, upper);
        if (l->title_width > inner && mainui_fit_label(l->title_font, upper, inner, l->title)) {
            l->title_width = width_of(l->title_font, l->title);
        }
        else {
            snprintf(l->title, sizeof l->title, "%s", upper);
        }
    }
    int base = theme->dialog.sizes[MAINUI_DIALOG_TITLE_FONT];
    for (int size = base; size >= smallest(base, 6); size -= 2) {
        TTF_Font *font = font_at(theme, m, MAINUI_DIALOG_TITLE_FONT, size);
        if (font) {
            l->body_font = font;
            l->count = wrap(font, d->body, inner, l->lines, LINES, &l->widest);
            if (l->count <= LINES) {
                return true;
            }
        }
    }
    /* A long note: the list font, nine lines. */
    l->body_font =
        font_at(theme, m, MAINUI_DIALOG_LIST_FONT, theme->dialog.sizes[MAINUI_DIALOG_LIST_FONT]);
    if (!l->body_font) {
        return false;
    }
    l->count = wrap(l->body_font, d->body, inner, l->lines, NOTE_LINES, &l->widest);
    return l->count <= NOTE_LINES;
}

static void blend(SDL_Surface *s, int x, int y, SDL_Color c, unsigned a)
{
    Uint32 *p = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch) + x;
    unsigned da = *p >> 24, keep = da * (255 - a) / 255, oa = a + keep;
    if (!oa) {
        return;
    }
    unsigned r = (c.r * a + ((*p >> 16) & 255) * keep) / oa;
    unsigned g = (c.g * a + ((*p >> 8) & 255) * keep) / oa;
    unsigned b = (c.b * a + (*p & 255) * keep) / oa;
    *p = oa << 24 | r << 16 | g << 8 | b;
}

/* A rounded rectangle over s, its corners antialiased 4x4; drawn once for a
 * dialog's panel, never per frame. */
static void round_rect(SDL_Surface *s, int left, int top, int w, int h, int r, SDL_Color c)
{
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned cover = 255;
            if ((x < r || x >= w - r) && (y < r || y >= h - r)) {
                int cx = x < r ? r : w - r, cy = y < r ? r : h - r, inside = 0;
                for (int sy = 0; sy < 4; sy++) {
                    for (int sx = 0; sx < 4; sx++) {
                        int dx = x * 8 + sx * 2 + 1 - cx * 8, dy = y * 8 + sy * 2 + 1 - cy * 8;
                        inside += dx * dx + dy * dy <= r * r * 64;
                    }
                }
                cover = (unsigned)inside * 255 / 16;
            }
            if (cover) {
                blend(s, left + x, top + y, c, cover);
            }
        }
    }
}

static void text_at(SDL_Surface *panel, TTF_Font *font, SDL_Color color, const char *text, int x,
                    int y)
{
    SDL_Surface *surface = *text ? TTF_RenderUTF8_Blended(font, text, color) : NULL;
    if (surface) {
        mainui_blit(panel, surface, x, y);
        SDL_FreeSurface(surface);
    }
}

static SDL_Surface *fitted_icon(SDL_Surface *source, bool *owned)
{
    *owned = false;
    if (!source || source->h <= ICON_HEIGHT) {
        return source;
    }
    SDL_Surface *argb = source;
    if (source->format->BytesPerPixel != 4) {
        argb = SDL_CreateRGBSurface(SDL_SWSURFACE, source->w, source->h, 32, 0xff0000, 0xff00, 0xff,
                                    0xff000000);
        if (!argb) {
            return NULL;
        }
        Uint32 flags = source->flags & SDL_SRCALPHA;
        Uint8 alpha = source->format->alpha;
        SDL_SetAlpha(source, 0, 255);
        SDL_BlitSurface(source, NULL, argb, NULL);
        SDL_SetAlpha(source, flags, alpha);
    }
    SDL_Surface *fitted = mainui_image_fit(argb, 4 * ICON_HEIGHT, ICON_HEIGHT);
    if (argb != source) {
        SDL_FreeSurface(argb);
    }
    *owned = fitted != NULL;
    return fitted; /* NULL: shown as its label alone. */
}

static void make_icons(MainUITheme *theme, struct MainUIModernDialog *m)
{
    if (!m->icons_made) {
        for (int i = 0; i < 2; i++) {
            m->icons[i] = fitted_icon(theme->buttons[i], &m->icon_owned[i]);
        }
        m->icons_made = true;
    }
}

/* A box's buttons: the confirming and cancelling ones' pictures, or both,
 * as the bits 1 and 2 of which. */
static int icons_width(const struct MainUIModernDialog *m, int which)
{
    int used = 0;
    for (int i = 0; i < 2; i++) {
        used += which & (1 << i) && m->icons[i] ? m->icons[i]->w + ICON_GAP : 0;
    }
    return used;
}

/* An outlined box at x, y: its buttons, then label in font, together in
 * its middle, the label shortened with "..." if they still do not fit. */
static void button(SDL_Surface *panel, MainUITheme *theme, struct MainUIModernDialog *m, int x,
                   int y, int width, int which, TTF_Font *font, const char *label)
{
    round_rect(panel, x, y, width, BUTTON_HEIGHT, BUTTON_RADIUS, theme->dialog.border);
    round_rect(panel, x + OUTLINE, y + OUTLINE, width - 2 * OUTLINE, BUTTON_HEIGHT - 2 * OUTLINE,
               BUTTON_RADIUS - OUTLINE, theme->dialog.button_background);
    int used = icons_width(m, which);
    char shown[512];
    int room = width - 2 * BUTTON_PADDING - used;
    const char *text = label;
    if (font && room > 0 && mainui_fit_label(font, label, room, shown)) {
        text = shown;
    }
    SDL_Surface *rendered =
        font && *text ? TTF_RenderUTF8_Blended(font, text, theme->dialog.button) : NULL;
    int total = used + (rendered ? rendered->w : -ICON_GAP);
    int left = x + (width - total) / 2;
    for (int i = 0; i < 2; i++) {
        SDL_Surface *icon = which & (1 << i) ? m->icons[i] : NULL;
        if (icon) {
            mainui_blit(panel, icon, left, y + (BUTTON_HEIGHT - icon->h) / 2);
            left += icon->w + ICON_GAP;
        }
    }
    if (rendered) {
        mainui_blit(panel, rendered, left, y + (BUTTON_HEIGHT - rendered->h) / 2);
        SDL_FreeSurface(rendered);
    }
}

/* The dialog's boxes along its bottom row: B and cancel then A and ok for
 * a confirmation, A and B and ok (CLOSE) for a message, B and cancel for a
 * loading panel; their labels in capitals, in one hint font size. */
static void button_row(SDL_Surface *panel, MainUITheme *theme, struct MainUIModernDialog *m,
                       const MainUIDialog *d, int width, int row)
{
    make_icons(theme, m);
    int count = 0, which[2], x[2], w[2];
    const char *labels[2];
    if (d->kind == MAINUI_DIALOG_CONFIRM) {
        int box = (width - 2 * PADDING - BUTTON_GAP) / 2;
        which[0] = 2, x[0] = PADDING, w[0] = box, labels[0] = d->cancel ? d->cancel : "";
        which[1] = 1, x[1] = width - PADDING - box, w[1] = box, labels[1] = d->ok ? d->ok : "";
        count = 2;
    }
    else if (d->kind == MAINUI_DIALOG_MESSAGE || (d->kind == MAINUI_DIALOG_LOADING && d->cancel)) {
        bool message = d->kind == MAINUI_DIALOG_MESSAGE;
        /* A message's one box shows the button that confirms, A (B with
         * .swapab), though both close it; Loading's, the one that cancels. */
        which[0] = message ? 1 : 2, x[0] = (width - BUTTON_WIDTH) / 2, w[0] = BUTTON_WIDTH;
        labels[0] = message ? (d->ok ? d->ok : mainui_translate(46, "OK")) : d->cancel;
        count = 1;
    }
    char upper[2][512];
    const char *texts[2];
    int rooms[2];
    for (int i = 0; i < count; i++) {
        mainui_dialog_upper(labels[i], upper[i], sizeof upper[i]);
        texts[i] = upper[i];
        rooms[i] = w[i] - 2 * BUTTON_PADDING - icons_width(m, which[i]);
    }
    TTF_Font *font =
        count ? fitting(theme, m, MAINUI_DIALOG_HINT_FONT, 6, texts, rooms, count) : NULL;
    for (int i = 0; i < count; i++) {
        button(panel, theme, m, x[i], row, w[i], which[i], font, texts[i]);
    }
}

static SDL_Surface *compose(MainUITheme *theme, struct MainUIModernDialog *m, const MainUIDialog *d)
{
    Layout *l = malloc(sizeof *l);
    if (!l || !lay_out(theme, m, d, l)) {
        free(l);
        return NULL;
    }
    m->pinned[1] = l->body_font; /* Kept while the buttons' size is found. */
    bool buttons = d->kind != MAINUI_DIALOG_NOTICE;
    int width = WIDTH;
    if (d->kind != MAINUI_DIALOG_CONFIRM) {
        int content = l->widest > l->title_width ? l->widest : l->title_width;
        if (buttons && content < BUTTON_WIDTH) {
            content = BUTTON_WIDTH;
        }
        width = content + 2 * PADDING;
        width = width < NARROWEST ? NARROWEST : width > WIDTH ? WIDTH : width;
    }
    int title_height = l->title[0] ? TTF_FontHeight(l->title_font) + TITLE_GAP : 0;
    int skip = TTF_FontLineSkip(l->body_font);
    int height = PADDING + title_height + l->count * skip +
                 (buttons ? PADDING + BUTTON_HEIGHT : 0) + PADDING;
    if (height > 480 - 2 * OUTLINE) {
        free(l);
        return NULL;
    }
    SDL_Surface *panel =
        SDL_CreateRGBSurface(SDL_SWSURFACE, width, height, 32, 0xff0000, 0xff00, 0xff, 0xff000000);
    if (!panel) {
        free(l);
        return NULL;
    }
    SDL_FillRect(panel, NULL, 0);
    round_rect(panel, 0, 0, width, height, RADIUS, theme->dialog.background);
    int top = PADDING;
    if (l->title[0]) {
        text_at(panel, l->title_font, theme->dialog.title, l->title, PADDING, top);
        top += title_height;
    }
    /* Left under a title; centred alone, and a lone loading text in the
     * panel's middle once its cancel box is gone. */
    if (d->kind == MAINUI_DIALOG_LOADING && !d->cancel) {
        top = (height - l->count * skip) / 2;
    }
    for (int i = 0; i < l->count; i++) {
        int x = l->title[0] ? PADDING : (width - width_of(l->body_font, l->lines[i])) / 2;
        text_at(panel, l->body_font, theme->dialog.text, l->lines[i], x, top);
        top += skip;
    }
    button_row(panel, theme, m, d, width, height - PADDING - BUTTON_HEIGHT);
    free(l);
    SDL_SetAlpha(panel, SDL_SRCALPHA, 255);
    return panel;
}

/* The dialog's panel; the fonts it chose may be closed again afterwards. */
static SDL_Surface *build(MainUITheme *theme, struct MainUIModernDialog *m, const MainUIDialog *d)
{
    SDL_Surface *panel = compose(theme, m, d);
    m->pinned[0] = m->pinned[1] = NULL;
    return panel;
}

static char *key_of(const MainUIDialog *d)
{
    const char *parts[] = {d->title ? d->title : "", d->body ? d->body : "", d->ok ? d->ok : "",
                           d->cancel ? d->cancel : ""};
    size_t length = 8;
    for (int i = 0; i < 4; i++) {
        length += strlen(parts[i]) + 1;
    }
    char *key = malloc(length);
    if (key) {
        snprintf(key, length, "%d%c%s%c%s%c%s%c%s%c", (int)d->kind, 1, parts[0], 1, parts[1], 1,
                 parts[2], 1, parts[3], d->cancel ? 2 : 1);
    }
    return key;
}

bool mainui_draw_modern_dialog(SDL_Surface *screen, MainUITheme *theme, const MainUIDialog *dialog)
{
    struct MainUIModernDialog *m = theme->dialog.modern ? resources(theme) : NULL;
    char *key = m ? key_of(dialog) : NULL;
    if (!key) {
        return false;
    }
    if (m->key && !strcmp(m->key, key)) {
        free(key);
    }
    else {
        if (m->panel) {
            SDL_FreeSurface(m->panel);
        }
        free(m->key);
        m->key = key;
        m->panel = build(theme, m, dialog);
    }
    if (!m->panel) {
        return false;
    }
    mainui_blit(screen, m->panel, (640 - m->panel->w) / 2, (480 - m->panel->h) / 2);
    return true;
}

static int measure(const char *text, void *font)
{
    return width_of(font, text);
}

/* The text's panel: the title as a dialog's, shown lines of text from top
 * in a message's font, in room for size, then the message's box. */
static SDL_Surface *compose_text(MainUITheme *theme, struct MainUIModernDialog *m,
                                 TTF_Font *title_font, const char *title, TTF_Font *body,
                                 const MainUITextReader *text, int shown, int size,
                                 const char *label)
{
    int title_height = *title ? TTF_FontHeight(title_font) + TITLE_GAP : 0;
    int skip = TTF_FontLineSkip(body);
    int height = PADDING + title_height + size * skip + PADDING + BUTTON_HEIGHT + PADDING;
    SDL_Surface *panel =
        SDL_CreateRGBSurface(SDL_SWSURFACE, WIDTH, height, 32, 0xff0000, 0xff00, 0xff, 0xff000000);
    if (!panel) {
        return NULL;
    }
    SDL_FillRect(panel, NULL, 0);
    round_rect(panel, 0, 0, WIDTH, height, RADIUS, theme->dialog.background);
    int y = PADDING;
    if (*title) {
        text_at(panel, title_font, theme->dialog.title, title, PADDING, y);
        y += title_height;
    }
    /* Without the text, no panel: an empty one would be kept for it. */
    char *line = malloc(MAINUI_TEXT_LINE_BYTES);
    if (!line) {
        SDL_FreeSurface(panel);
        return NULL;
    }
    for (int i = 0; i < shown; i++) {
        mainui_text_line(text, text->top + i, line);
        text_at(panel, body, theme->dialog.text, line, PADDING, y);
        y += skip;
    }
    free(line);
    MainUIDialog close = {MAINUI_DIALOG_MESSAGE, NULL, NULL, label, NULL};
    button_row(panel, theme, m, &close, WIDTH, height - PADDING - BUTTON_HEIGHT);
    SDL_SetAlpha(panel, SDL_SRCALPHA, 255);
    return panel;
}

bool mainui_draw_modern_text(SDL_Surface *screen, MainUITheme *theme, const char *title,
                             MainUITextReader *text, int *page)
{
    struct MainUIModernDialog *m = theme->dialog.modern ? resources(theme) : NULL;
    if (!m || !text || !text->data) {
        return false;
    }
    int inner = WIDTH - 2 * PADDING;
    char upper[512], fitted[512];
    mainui_dialog_upper(title ? title : "", upper, sizeof upper);
    TTF_Font *title_font = NULL;
    if (*upper) {
        const char *texts[] = {upper};
        title_font = fitting(theme, m, MAINUI_DIALOG_TITLE_FONT, 7, texts, &inner, 1);
        if (!title_font) {
            return false;
        }
        m->pinned[0] = title_font;
        if (width_of(title_font, upper) > inner &&
            mainui_fit_label(title_font, upper, inner, fitted)) {
            snprintf(upper, sizeof upper, "%s", fitted);
        }
    }
    /* A short message's text: the title's font at its size. */
    TTF_Font *body =
        font_at(theme, m, MAINUI_DIALOG_TITLE_FONT, theme->dialog.sizes[MAINUI_DIALOG_TITLE_FONT]);
    int skip = body ? TTF_FontLineSkip(body) : 0;
    if (skip < 1) {
        m->pinned[0] = NULL;
        return false;
    }
    m->pinned[1] = body;
    /* A page: as many lines as fit the screen, from text->top. */
    int title_height = *upper ? TTF_FontHeight(title_font) + TITLE_GAP : 0;
    int rows = (480 - 2 * OUTLINE - 3 * PADDING - BUTTON_HEIGHT - title_height) / skip;
    rows = rows < 1 ? 1 : rows;
    if (page) {
        *page = rows;
    }
    int shown = mainui_text_view(text, inner, measure, body, rows);
    int size = text->top > 0 || text->count > rows ? rows : shown;
    /* The panel kept as a dialog's is, while the page shown is the same: by
     * the text's contents (its hash, made once as it opened), as another
     * app's text can come at the same address, and where the page is. */
    /* And by its box's label, stock's OK (ID 46) in the language set now:
     * a language chosen since draws it anew. */
    const char *label = mainui_translate(46, "OK");
    char key[960];
    snprintf(key, sizeof key, "text%c%016llx%c%zu%c%d%c%d%c%d%c%d%c%.255s%c%s", 1,
             (unsigned long long)text->hash, 1, text->bytes, 1, text->top, 1, shown, 1, size, 1,
             inner, 1, label, 1, upper);
    if (!m->key || strcmp(m->key, key)) {
        if (m->panel) {
            SDL_FreeSurface(m->panel);
        }
        free(m->key);
        m->key = strdup(key);
        m->panel = compose_text(theme, m, title_font, upper, body, text, shown, size, label);
        if (!m->panel) { /* tried again on the next draw */
            free(m->key);
            m->key = NULL;
        }
    }
    m->pinned[0] = m->pinned[1] = NULL;
    if (!m->panel) {
        return false;
    }
    mainui_blit(screen, m->panel, (640 - m->panel->w) / 2, (480 - m->panel->h) / 2);
    return true;
}
