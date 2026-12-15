/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/drawing.h"
#include "ui/panels.h"
#include "ui/preview.h"
#include <SDL_image.h>
#include <stdio.h>
#include <string.h>

/* open or back NULL: that hint is left out, and the other takes its place,
 * starting at x 20 or ending at x 620. */
static void footer(SDL_Surface *screen, MainUITheme *theme, int page, int total, const char *open,
                   const char *back)
{
    SDL_Rect clip = {0, 420, 640, 60};
    SDL_SetClipRect(screen, &clip);
    /* A preview background reaching the bottom of the screen (420 px and
     * taller) runs on behind the bar: the band is rebuilt from scratch as a
     * full frame draws it, so drawing the footer again never blends the
     * preview over itself. */
    SDL_Surface *preview = theme->footer_preview && theme->preview_background &&
                                   theme->preview_background->h >= MAINUI_PREVIEW_FOOTER_HEIGHT
                               ? theme->preview_background
                               : NULL;
    if (preview) {
        SDL_FillRect(screen, &clip, SDL_MapRGB(screen->format, 24, 24, 24));
    }
    if (theme->background) {
        SDL_Rect destination = clip;
        SDL_BlitSurface(theme->background, &clip, screen, &destination);
    }
    if (preview) {
        /* Its rows 360 to 419 (420 - 60), against the right edge as above
         * them; with preview.json's "width", cut to the pane as they are. */
        SDL_Rect rows = {0, 360, (Uint16)preview->w, 60};
        SDL_Rect destination = {(Sint16)(640 - preview->w), 420, 0, 0};
        SDL_Rect kept;
        SDL_GetClipRect(screen, &kept);
        if (theme->preview_width) {
            mainui_preview_clip_pane(screen, &kept, mainui_preview_edge(theme), 420, 60);
        }
        SDL_BlitSurface(preview, &rows, screen, &destination);
        SDL_SetClipRect(screen, &kept);
    }
    /* Under a popup, the background behind the bar is darkened as the rows
     * above are, before the bar and its hints: where the bar is see-through
     * (rounded corners, a bar apart from the edges) it stayed light. */
    SDL_Surface *dim = theme->footer_dimmed ? mainui_popup_dim(screen, theme) : NULL;
    if (dim) {
        SDL_Rect rows = {0, 0, 640, 60};
        SDL_Rect destination = {0, 420, 0, 0};
        SDL_BlitSurface(dim, &rows, screen, &destination);
    }
    mainui_blit(screen, theme->footer, 0, 420);
    /* Which hints there are is decided before hidden hints become blank. */
    const bool present[] = {open != NULL, back != NULL};
    const char *hints[] = {theme->hide_hints ? " " : open, theme->hide_hints ? " " : back};
    /* Each hint is its button, 5 px, then its text; hints are 30 px apart.
     * Stock's layout starts A's at x 20. The alternative ends B's then A's
     * at x 620, so each button keeps its own action. */
    SDL_Surface *label[2] = {NULL, NULL};
    int width[2] = {0, 0};
    for (int i = 0; i < 2; i++) {
        if (!present[i]) {
            continue;
        }
        if (theme->buttons[i]) {
            width[i] = theme->buttons[i]->w + 5;
        }
        if (!theme->hide_hint_text) {
            label[i] = mainui_theme_text(theme, theme->hint_font, hints[i], theme->hint_color);
            width[i] += label[i] ? label[i]->w : 0;
        }
    }
    int x = 20;
    if (theme->footer_alt) {
        x = 620 - (present[0] ? width[0] : 0) - (present[1] ? width[1] : 0) -
            (present[0] && present[1] ? 30 : 0);
    }
    for (int n = 0; n < 2; n++) {
        int i = theme->footer_alt ? 1 - n : n;
        if (!present[i]) {
            continue;
        }
        SDL_Surface *button = theme->buttons[i];
        int left = x;
        if (button) {
            mainui_blit(screen, button, left, 450 - button->h / 2);
            left += button->w + 5;
        }
        if (label[i]) {
            mainui_blit(screen, label[i], left, 449 - label[i]->h / 2);
        }
        x += width[i] + 30;
    }
    if (total >= 0 && !theme->hide_hint_text) {
        char text[48];
        snprintf(text, sizeof text, "%d", total);
        SDL_Surface *last = mainui_theme_text(theme, theme->hint_font, text, theme->total_color);
        snprintf(text, sizeof text, "%d/", total ? page : 0);
        SDL_Surface *current = mainui_theme_text(theme, theme->hint_font, text, theme->page_color);
        /* Stock 0x31268 reserves another 20px for totals above 99. The
         * counter shares the hints' line, y=449, as Onion's footer draws it.
         * The alternative layout starts it at x 20. */
        int edge = total > 99 ? 600 : 620;
        if (theme->footer_alt) {
            edge = 20 + (current ? current->w : 0) + (last ? last->w : 0);
        }
        if (last) {
            edge -= last->w;
            mainui_blit(screen, last, edge, 449 - last->h / 2);
        }
        if (current) {
            mainui_blit(screen, current, edge - current->w, 449 - current->h / 2);
        }
    }
    SDL_SetClipRect(screen, NULL);
}

void mainui_draw_footer(SDL_Surface *screen, MainUITheme *theme, int page, int total)
{
    footer(screen, theme, page, total, mainui_translate(88, "SELECT"),
           mainui_translate(89, "BACK"));
}

/* The Wi-Fi (or hotspot) icon. `left` is the battery's leftmost pixel, icon
 * or percentage (640 without a battery). Returns the leftmost pixel of the
 * two, `left` when no icon shows. */
static int header_wifi(SDL_Surface *screen, MainUITheme *theme, int left)
{
    int level = theme->wifi_signal_level;
    SDL_Surface *wifi = theme->wifi_signal[level >= 2 && level <= 3 ? level : 1];
    /* Stock (0x16980, 0x1622c) gives each status icon a 48x48 slot from the
     * right, 620 - (68 * slot + 48), y 6, and centers the image in it. The
     * battery holds slot 0, so Wi-Fi is slot 1 at x 504; a wider image, as
     * some themes ship, spreads from it. */
    /* Stock's state 3: a running hotspot and no Wi-Fi connection. */
    if (!theme->wifi_online && theme->hotspot_on) {
        wifi = theme->wifi_hotspot;
    }
    if ((theme->wifi_online || theme->hotspot_on) && wifi) {
        /* A battery percentage can widen the battery past its slot, over
         * this one, where stock leaves the two overlapping. Keep stock's
         * slot unless they would overlap; then sit 8 px left of the
         * battery's leftmost pixel (icon or percentage), as before 1.0.6.
         * Artwork wider than the slot is drawn to spread from it (Super
         * Onion Entertainment System Remix's cloud) and stays as in stock. */
        int x = 504 + (48 - wifi->w) / 2;
        if (wifi->w <= 48 && x + wifi->w > left) {
            x = left - 8 - wifi->w;
        }
        mainui_blit(screen, wifi, x, 6 + (48 - wifi->h) / 2);
        return x < left ? x : left;
    }
    return left;
}

/* The battery and Wi-Fi status; returns the leftmost pixel they use (640
 * with neither). */
static int header_battery(SDL_Surface *screen, MainUITheme *theme)
{
    int percent = theme->battery_percent;
    bool charging = theme->battery_charging || percent == 500;
    /* Stock MainUI's levels (0x16ddc): above 69, 44, 14 and 4 %. Onion's
     * own screens use 90, 60, 30 and 5. */
    int index = charging        ? 5
                : percent <= 4  ? 0
                : percent <= 14 ? 1
                : percent <= 44 ? 2
                : percent <= 69 ? 3
                                : 4;
    SDL_Surface *icon = theme->battery_icons[index];
    if (percent < 0 || !icon) {
        /* No battery to draw (level unknown, or no image): Wi-Fi still is,
         * in its own slot, as in stock. */
        return header_wifi(screen, theme, 640);
    }
    /* Stock hides the percentage while charging; it is shown when known. */
    bool visible = theme->battery_visible && percent <= 100 && icon->w <= 640;
    char value[32];
    snprintf(value, sizeof value, "%d%%", percent);
    SDL_Surface *text =
        visible && theme->battery_font
            ? mainui_theme_text(theme, theme->battery_font, value, theme->battery_color)
            : NULL;
    int width = text ? 2 * (text->w + 5) + icon->w : icon->w;
    if (text && (theme->battery_fixed || theme->battery_align == 1)) {
        width = icon->w > text->w ? icon->w : text->w;
    }
    if (width % 2) {
        width++;
    }
    if (width < 48) {
        width = 48;
    }
    int icon_x = 0, text_x = 0;
    if (text) {
        if (theme->battery_fixed) {
            text_x = theme->battery_align == 2   ? icon->w - text->w
                     : theme->battery_align == 1 ? (icon->w - text->w) / 2
                                                 : 0;
        }
        else if (theme->battery_align == 2) {
            icon_x = text->w + 5;
        }
        else {
            text_x = theme->battery_align == 1 ? (icon->w - text->w) / 2 : icon->w + 5;
        }
    }
    /* Onion theme/render/header.h centers the battery surface at (596,30). */
    int origin = 596 - width / 2;
    int left = origin + icon_x;
    if (text && origin + text_x + theme->battery_offset_x < left) {
        left = origin + text_x + theme->battery_offset_x;
    }
    int leftmost = header_wifi(screen, theme, left);
    /* As Onion's battery surface: an even height of at least 48 (its
     * icon->w is Onion's own, kept for the same pixels), centered at y=30,
     * with the icon and text centered in it. Rounds odd heights up, where
     * centering each at 30 would round them down. */
    int height = text && text->h > icon->h ? text->h : icon->w;
    if (!text) {
        height = icon->h;
    }
    if (height % 2) {
        height++;
    }
    if (height < 48) {
        height = 48;
    }
    int top = 30 - height / 2;
    mainui_blit(screen, icon, origin + icon_x, top + (height - icon->h) / 2);
    if (text) {
        int offset = theme->battery_offset_y;
        const char *family = TTF_FontFaceFamilyName(theme->battery_font);
        if (family && !strncmp(family, "Exo 2", 5)) {
            offset -= (int)(0.075 * TTF_FontHeight(theme->battery_font));
        }
        mainui_blit(screen, text, origin + text_x + theme->battery_offset_x,
                    top + (height - text->h) / 2 + offset);
    }
    return leftmost;
}

static void draw_header_image(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *title,
                              int margin)
{
    SDL_Rect clip = {0, 0, 640, 60};
    SDL_SetClipRect(screen, &clip);
    if (theme->background) {
        SDL_Rect destination = clip;
        SDL_BlitSurface(theme->background, &clip, screen, &destination);
    }
    mainui_blit(screen, theme->titlebar, 0, 0);
    /* Lists draw their title after the shared frame/status (0x318dc). */
    if (!margin) {
        header_battery(screen, theme);
    }
    clip.x = margin;
    clip.w = 640 - 2 * margin;
    SDL_SetClipRect(screen, &clip);
    if (title) {
        if (!theme->hide_title_text) {
            mainui_blit(screen, title, margin + (clip.w - title->w) / 2, (60 - title->h) / 2);
        }
    }
    else if (theme->logo) {
        /* Stock (0x170a0) blits miyoo-topbar.png unclipped: themes draw past
         * the header with a tall image (Super Onion Entertainment System's
         * page dots), as the home screen's later drawing goes on top. */
        SDL_SetClipRect(screen, NULL);
        mainui_blit(screen, theme->logo, 20, (60 - theme->logo->h) / 2);
    }
    clip.x = 0;
    clip.w = 640;
    SDL_SetClipRect(screen, &clip);
    if (margin) {
        header_battery(screen, theme);
    }
    SDL_SetClipRect(screen, NULL);
}

void mainui_draw_header_image(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *title)
{
    /* Shared header 0x17018: x20, width600. */
    draw_header_image(screen, theme, title, 20);
}

void mainui_draw_list_header_image(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *title)
{
    /* MenuWindow::draw 0x318dc: x0, width640. */
    draw_header_image(screen, theme, title, 0);
}

/* RedOnion's header chevron (ui_drawChevron(screen, x, cy, 4, 1, color)):
 * two 45-degree strokes of 2x2 squares, 6 px wide and 10 px tall, its tip's
 * right edge at x and centred on cy. */
static void chevron(SDL_Surface *screen, int x, int cy, Uint32 color)
{
    for (int k = 0; k <= 4; k++) {
        SDL_Rect upper = {(Sint16)(x - 4 + k - 1), (Sint16)(cy - 4 + k - 1), 2, 2};
        SDL_Rect lower = {(Sint16)(x - 4 + k - 1), (Sint16)(cy + 4 - k - 1), 2, 2};
        SDL_FillRect(screen, &upper, color);
        SDL_FillRect(screen, &lower, color);
    }
}

/* title.align "left" (docs/THEMES.md): the page's picture on its badge at
 * x 16, y 14, then the parent page, smaller and on the title's baseline, and
 * the title, centred in the 60 px header, clipped 8 px before the status
 * icons. */
void mainui_draw_page_header(SDL_Surface *screen, MainUITheme *theme, const char *parent,
                             const char *title, MainUIHeaderIcon icon, SDL_Surface *picture)
{
    SDL_Rect clip = {0, 0, 640, 60};
    SDL_SetClipRect(screen, &clip);
    if (theme->background) {
        SDL_Rect destination = clip;
        SDL_BlitSurface(theme->background, &clip, screen, &destination);
    }
    mainui_blit(screen, theme->titlebar, 0, 0);
    int end = header_battery(screen, theme) - 8;
    if (theme->hide_title_text || !title || !*title) {
        SDL_SetClipRect(screen, NULL);
        return;
    }
    /* No picture without its symbol; a symbol without a badge stands alone.
     * A console's 32x32 picture has no badge. */
    int x = 20;
    SDL_Surface *symbol = picture ? NULL : mainui_theme_header_icon(theme, icon);
    if (picture && end >= 48) {
        mainui_blit(screen, picture, 16, 14);
        x = 60;
    }
    else if (symbol && end >= 48) {
        SDL_Surface *badge = mainui_theme_header_badge(theme);
        if (badge) {
            mainui_blit(screen, badge, 16, 14);
        }
        mainui_blit(screen, symbol, 22, 20);
        x = 60;
    }
    SDL_Surface *text = mainui_theme_text(theme, theme->title_font, title, theme->title_color);
    /* As RedOnion's apps draw it: the parent in the small font, then a
     * drawn chevron in its color (so it needs no glyph and stays upright),
     * then the title, 22 px after the parent; all on one baseline. */
    SDL_Surface *above = NULL;
    TTF_Font *small = theme->parent_font;
    SDL_Color color = theme->value_color_set ? theme->value_color : theme->title_color;
    int advance = 0;
    if (parent && *parent && small && text) {
        above = mainui_theme_text(theme, small, parent, color);
        if (above && TTF_SizeUTF8(small, parent, &advance, NULL)) {
            advance = above->w;
        }
    }
    int top = text ? (60 - text->h) / 2 : 0;
    /* The title comes first: the parent shows only where all of it fits. */
    if (above && x + advance + 22 + text->w <= end) {
        int baseline = top + TTF_FontAscent(theme->title_font);
        mainui_blit(screen, above, x, baseline - TTF_FontAscent(small));
        chevron(screen, x + advance + 13, baseline - TTF_FontAscent(small) * 35 / 100,
                SDL_MapRGB(screen->format, color.r, color.g, color.b));
        x += advance + 22;
    }
    /* A title still too wide ends in "...", cut between characters, as a
     * popup's long label does. */
    char shown[512];
    if (text && x + text->w > end && mainui_fit_label(theme->title_font, title, end - x, shown)) {
        text = mainui_theme_text(theme, theme->title_font, shown, theme->title_color);
    }
    if (text && end > x) {
        clip = (SDL_Rect){(Sint16)x, 0, (Uint16)(end - x), 60};
        SDL_SetClipRect(screen, &clip);
        mainui_blit(screen, text, x, top);
    }
    SDL_SetClipRect(screen, NULL);
}

void mainui_draw_header(SDL_Surface *screen, MainUITheme *theme, const char *title)
{
    bool logo = !title || !strcmp(title, "MIYOO");
    SDL_Surface *text = !logo || !theme->logo
                            ? mainui_theme_text(theme, theme->title_font, title ? title : "MIYOO",
                                                theme->title_color)
                            : NULL;
    mainui_draw_header_image(screen, theme, text);
}

void mainui_draw_empty(SDL_Surface *screen, MainUITheme *theme)
{
    /* MainUI-354 at 0x31870..0x318d8 centers against the complete screen. */
    if (theme->empty) {
        mainui_blit(screen, theme->empty, (640 - theme->empty->w) / 2, (480 - theme->empty->h) / 2);
    }
}

void mainui_draw_folder_footer(SDL_Surface *screen, MainUITheme *theme, int count)
{
    mainui_draw_footer(screen, theme, 0, -1);
    if (theme->hide_hint_text) {
        return;
    }
    char value[32];
    snprintf(value, sizeof value, "(%d)", count);
    SDL_Surface *text = mainui_theme_text(theme, theme->hint_font, value, theme->total_color);
    /* Ending at x 620 whatever the count, as the selection changes it, and on
     * the hints' line, y 449. The page counter keeps stock's 20 px above 99
     * (mainui_draw_footer()): its total stays while a list scrolls. */
    if (text) {
        int left = theme->footer_alt ? 20 : 620 - text->w;
        mainui_blit(screen, text, left, 449 - text->h / 2);
    }
}

void mainui_draw_popup_footer(SDL_Surface *screen, MainUITheme *theme)
{
    footer(screen, theme, 0, -1, mainui_translate(46, "OK"), mainui_translate(45, "CANCEL"));
}

/* A chooses a key, not the whole input. Keep the existing theme footer and
 * translated A/B labels. Select All goes on the free side where it fits:
 * Select's picture, 5 px, then "ALL", placed as A's and B's are, or the
 * words alone without the picture; in the hint font, or the smaller
 * description font where that does not fit. */
void mainui_draw_keyboard_footer(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *select)
{
    const char *open = mainui_translate(88, "SELECT");
    const char *cancel = mainui_translate(45, "CANCEL");
    /* The keyboard covers the list: never its preview's background. */
    bool preview = theme->footer_preview;
    theme->footer_preview = false;
    footer(screen, theme, 0, -1, open, cancel);
    theme->footer_preview = preview;
    if (theme->hide_hints || theme->hide_hint_text) {
        return;
    }
    int used = 30;
    const char *hints[] = {open, cancel};
    for (int i = 0; i < 2; i++) {
        int width = 0;
        if (TTF_SizeUTF8(theme->hint_font, hints[i], &width, NULL)) {
            return;
        }
        used += width + (theme->buttons[i] ? theme->buttons[i]->w + 5 : 0);
    }
    const char *words = select ? "ALL" : "SELECT: ALL";
    int button = select ? select->w + 5 : 0;
    TTF_Font *fonts[] = {theme->hint_font, theme->description_font};
    for (int i = 0; i < 2; i++) {
        SDL_Surface *all = mainui_theme_text(theme, fonts[i], words, theme->hint_color);
        if (!all || used + 20 + button + all->w > 600) {
            continue;
        }
        int x = theme->footer_alt ? 20 : 620 - button - all->w;
        SDL_Rect clip = {0, 420, 640, 60};
        SDL_SetClipRect(screen, &clip);
        if (select) {
            mainui_blit(screen, select, x, 450 - select->h / 2);
        }
        mainui_blit(screen, all, x + button, 449 - all->h / 2);
        SDL_SetClipRect(screen, NULL);
        return;
    }
}

void mainui_draw_home_footer(SDL_Surface *screen, MainUITheme *theme)
{
    footer(screen, theme, 0, -1, mainui_translate(88, "SELECT"), NULL);
}

void mainui_draw_back_footer(SDL_Surface *screen, MainUITheme *theme)
{
    footer(screen, theme, 0, -1, NULL, mainui_translate(89, "BACK"));
}

void mainui_draw_detail_counter(SDL_Surface *screen, MainUITheme *theme, int ordinal)
{
    /* 0x1e868 formats %04d, caps at 9999, and centers the digit strip
     * and background in a 124x50 box. The patch aligns the first digit at x276. */
    SDL_Surface *background = theme->number_background, *digits = theme->number_digits;
    if (!background || !digits || digits->w < 10) {
        return;
    }
    if (ordinal < 0) {
        ordinal = 0;
    }
    if (ordinal > 9999) {
        ordinal = 9999;
    }
    char text[5];
    snprintf(text, sizeof text, "%04d", ordinal);
    int width = digits->w / 10;
    int x = 216 + 2 * width + (124 - background->w) / 2;
    mainui_blit(screen, background, x, 55 + (50 - background->h) / 2);
    x += (background->w - 4 * (width + 1)) / 2;
    for (int i = 0; i < 4; i++) {
        SDL_Rect source = {(Sint16)((text[i] - '0') * width), 0, (Uint16)width, (Uint16)digits->h};
        SDL_Rect destination = {(Sint16)(x + i * (width + 1)), (Sint16)(55 + (50 - digits->h) / 2),
                                0, 0};
        SDL_BlitSurface(digits, &source, screen, &destination);
    }
}
