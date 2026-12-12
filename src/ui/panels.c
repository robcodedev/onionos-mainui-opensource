/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/panels.h"
#include "ui/drawing.h"
#include "ui/menu_view.h"
#include "ui/modern_dialog.h"
#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* current/total is the footer counter; total -1 shows none. parent and icon
 * are for a left-aligned header only. */
static void list_frame(SDL_Surface *screen, MainUITheme *theme, const char *parent,
                       const char *title, MainUIHeaderIcon icon, int current, int total)
{
    SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 24, 24, 24));
    mainui_blit(screen, theme->background, 0, 0);
    if (theme->title_left) {
        mainui_draw_page_header(screen, theme, parent, title, icon, NULL);
    }
    else {
        mainui_draw_header(screen, theme, title);
    }
    mainui_draw_footer(screen, theme, current, total);
}

void mainui_draw_setting_value(SDL_Surface *screen, MainUITheme *theme, const char *value, int y,
                               int text_y, bool selected)
{
    const MainUISettingsArtwork *art = mainui_theme_settings_artwork(theme);
    SDL_Surface *left = art->left, *right = art->right;
    int right_width = right ? right->w : 24;
    int lane = 640 - right_width - 240, width = 200, measured = 0;
    char shown[256];
    snprintf(shown, sizeof shown, "%s", value);
    TTF_SizeUTF8(theme->menu_font, shown, &measured, NULL);
    /* A value too wide for the lane (a long Wi-Fi address) takes its
     * arrows' room instead of losing its end, and only wider still ends in
     * "...", cut between characters. */
    bool wide = measured > width;
    if (wide) {
        lane -= left ? left->w : 0;
        width += (left ? left->w : 0) + right_width;
        size_t length = strlen(shown);
        while (measured > width && length) {
            do {
                --length;
            } while (length && ((unsigned char)shown[length] & 0xc0) == 0x80);
            snprintf(shown + length, sizeof shown - length, "...");
            TTF_SizeUTF8(theme->menu_font, shown, &measured, NULL);
        }
    }
    else if (selected || !theme->arrows_selected) {
        if (left) {
            mainui_blit(screen, left, lane - left->w, y + (60 - left->h) / 2);
        }
        if (right) {
            mainui_blit(screen, right, 640 - right_width - 40, y + (60 - right->h) / 2);
        }
    }
    SDL_Surface *text = TTF_RenderUTF8_Blended(theme->menu_font, shown,
                                               selected ? theme->color : theme->value_color);
    if (!text) {
        return;
    }
    SDL_Rect row;
    SDL_GetClipRect(screen, &row);
    SDL_Rect clip = {(Sint16)lane, row.y, (Uint16)width, row.h};
    SDL_SetClipRect(screen, &clip);
    mainui_blit(screen, text, lane + (width - text->w) / 2, text_y);
    SDL_SetClipRect(screen, &row);
    SDL_FreeSurface(text);
}

void mainui_draw_settings(SDL_Surface *screen, MainUITheme *theme,
                          const MainUIStockSettings *settings, const char *wifi)
{
    /* Counted as stock counts a list: the selected row of the rows shown. */
    list_frame(screen, theme, NULL, mainui_translate(15, "Settings"), MAINUI_HEADER_SETTINGS,
               settings->count ? settings->selected + 1 : 0,
               settings->count ? settings->count : -1);
    const MainUISettingsArtwork *art = mainui_theme_settings_artwork(theme);
    SDL_Surface *selection = art->selection;
    /* With the left header the rows start at y 62, as on Settings' pages. */
    int top = theme->title_left ? 62 : 60;
    int start = settings->start;
    for (int i = start; i < settings->count && i < start + 6; i++) {
        int y = top + (i - start) * 60;
        SDL_Rect clip = {0, (Sint16)y, 640, (Uint16)(y + 60 > 420 ? 420 - y : 60)};
        SDL_SetClipRect(screen, &clip);
        if (i == settings->selected) {
            mainui_blit(screen, selection, 0, y);
        }
        SDL_Surface *icon = art->icons[settings->rows[i]];
        if (icon) {
            mainui_blit(screen, icon, 20, y + (60 - icon->h) / 2);
        }
        MainUISettingKind kind = settings->rows[i];
        /* Wi-Fi's label stops before its value's left arrow. */
        if (kind == SET_WIFI) {
            int right_width = art->right ? art->right->w : 24;
            int lane = 640 - right_width - 240 - (art->left ? art->left->w : 0);
            SDL_Rect label = {0, (Sint16)y, (Uint16)(lane > 0 ? lane : 0), 60};
            SDL_SetClipRect(screen, &label);
        }
        mainui_label(screen, theme->menu_font, theme->color,
                     mainui_stock_setting_label(settings->rows[i]), 80,
                     y + (60 - TTF_FontHeight(theme->menu_font)) / 2);
        SDL_SetClipRect(screen, &clip);
        if (kind == SET_WIFI) {
            mainui_draw_setting_value(screen, theme, wifi ? wifi : "", y,
                                      y + (60 - TTF_FontHeight(theme->menu_font)) / 2,
                                      i == settings->selected);
        }
        if (kind == SET_BRIGHTNESS || kind == SET_SOUND || kind == SET_SLEEP) {
            char value[48];
            if (kind == SET_SLEEP) {
                if (settings->values[kind]) {
                    snprintf(value, sizeof value, "%d min", settings->values[kind]);
                }
                else {
                    snprintf(value, sizeof value, "%s", mainui_translate(114, "Off"));
                }
            }
            else {
                snprintf(value, sizeof value, "%02d/%02d", settings->values[kind],
                         kind == SET_BRIGHTNESS ? 10 : 20);
            }
            mainui_draw_setting_value(screen, theme, value, y,
                                      y + (60 - TTF_FontHeight(theme->menu_font)) / 2,
                                      i == settings->selected);
        }
    }
    SDL_SetClipRect(screen, NULL);
}

/* The decoded icon for path, kept in the theme's Apps slots so a redraw
 * reuses it; *borrowed is false when the caller must free the surface (no
 * slot was free). Slots not marked `used` by this draw are freed after it. */
static SDL_Surface *app_icon(MainUITheme *theme, const char *path, bool used[4], bool *borrowed)
{
    *borrowed = true;
    if (!path || !*path) {
        return NULL;
    }
    size_t retained = 0;
    for (int i = 0; i < 4; i++) {
        if (theme->app_icon_paths[i] && !strcmp(theme->app_icon_paths[i], path)) {
            used[i] = true;
            return theme->app_icons[i];
        }
        if (theme->app_icons[i]) {
            retained += (size_t)theme->app_icons[i]->pitch * (size_t)theme->app_icons[i]->h;
        }
    }
    /* The icon this one replaces, off screen, is freed before the decode, so
     * it does not count against the budget. */
    int slot = -1;
    for (int i = 0; i < 4 && slot < 0; i++) {
        if (!used[i]) {
            slot = i;
        }
    }
    if (slot >= 0) {
        if (theme->app_icons[slot]) {
            retained -= (size_t)theme->app_icons[slot]->pitch * (size_t)theme->app_icons[slot]->h;
            SDL_FreeSurface(theme->app_icons[slot]);
        }
        free(theme->app_icon_paths[slot]);
        theme->app_icons[slot] = NULL;
        theme->app_icon_paths[slot] = NULL;
    }
    SDL_Surface *icon = mainui_menu_view_icon(theme, path, retained, 0, 0);
    if (slot >= 0 && (theme->app_icon_paths[slot] = strdup(path))) {
        theme->app_icons[slot] = icon;
        used[slot] = true;
        return icon;
    }
    *borrowed = false;
    return icon;
}

/* Clip to rect, within bound when there is one. */
static void clip_within(SDL_Surface *screen, SDL_Rect rect, const SDL_Rect *bound)
{
    if (bound) {
        int left = rect.x > bound->x ? rect.x : bound->x;
        int top = rect.y > bound->y ? rect.y : bound->y;
        int right = rect.x + rect.w < bound->x + bound->w ? rect.x + rect.w : bound->x + bound->w;
        int bottom = rect.y + rect.h < bound->y + bound->h ? rect.y + rect.h : bound->y + bound->h;
        rect = (SDL_Rect){(Sint16)left, (Sint16)top, (Uint16)(right > left ? right - left : 0),
                          (Uint16)(bottom > top ? bottom - top : 0)};
    }
    SDL_SetClipRect(screen, &rect);
}

static SDL_Surface *apps_selection(MainUITheme *theme)
{
    /* Apps constructor 0x1bc80 requests four rows, then sets row height90
     * at 0x1bc94; it passes bg-list-l.png, not the console-grid tiles. */
    if (!theme->apps_selection_loaded) {
        theme->apps_selection = mainui_theme_image(theme, "skin/bg-list-l.png");
        theme->apps_selection_loaded = true;
    }
    return theme->apps_selection;
}

/* Mark the icons a draw shows first, so a new one never takes the slot of
 * another visible row. */
static void mark_icons(MainUITheme *theme, MainUICatalog *apps, const MainUIViewport *view,
                       bool used[4])
{
    for (int i = view->start; i <= view->end; i++) {
        MainUIEntry *app = mainui_catalog_entry(apps, i);
        for (int slot = 0; app && app->icon && slot < 4; slot++) {
            if (theme->app_icon_paths[slot] && !strcmp(theme->app_icon_paths[slot], app->icon)) {
                used[slot] = true;
            }
        }
    }
}

/* The selected app's description, wider than its lane: it scrolls as a
 * long ROM-list title does, after the delay, rolling round or bouncing. It
 * is in the list color, as the selected description is. */
static void scroll_description(SDL_Surface *screen, MainUITheme *theme, const char *description,
                               int x, int y, int width, const SDL_Rect *bound,
                               MainUIAppsScroll *scroll)
{
    SDL_Surface *text = mainui_theme_text(theme, theme->menu_font, description, theme->color);
    if (!text || width <= 0 || text->w <= width) {
        mainui_label(screen, theme->menu_font, theme->color, description, x, y + 45);
        return;
    }
    scroll->animate = true;
    clip_within(screen, (SDL_Rect){(Sint16)x, (Sint16)y, (Uint16)width, 90}, bound);
    if (!scroll->started) {
        mainui_blit(screen, text, x, y + 45);
        return;
    }
    if (scroll->bounce) {
        int position = mainui_marquee_bounce(scroll->moving, scroll->speed, text->w - width);
        SDL_Rect source = {(Sint16)position, 0, (Uint16)width, (Uint16)text->h};
        SDL_Rect destination = {(Sint16)x, (Sint16)(y + 45), 0, 0};
        SDL_BlitSurface(text, &source, screen, &destination);
        return;
    }
    MainUIBlit segments[2];
    int n = mainui_marquee_stream(scroll->offset, 1000, text->w, width, segments);
    for (int part = 0; part < n; part++) {
        SDL_Rect source = {(Sint16)segments[part].source_x, 0, (Uint16)segments[part].width,
                           (Uint16)text->h};
        SDL_Rect destination = {(Sint16)(x + segments[part].destination_x), (Sint16)(y + 45), 0, 0};
        SDL_BlitSurface(text, &source, screen, &destination);
    }
}

/* Row i of the Apps list; bound, when set, limits what it draws. */
static void app_row(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                    const MainUIViewport *view, const bool *favorite, int i, bool used[4],
                    const SDL_Rect *bound, MainUIAppsScroll *scroll)
{
    MainUIEntry *app = mainui_catalog_entry(apps, i);
    if (!app) {
        return;
    }
    SDL_Surface *selection = apps_selection(theme);
    /* Four 90px rows from y=62, as stock draws them. Each is drawn in
     * full: the fourth's highlight reaches y=421, over the footer's top
     * 2 px, as in stock; clipping it at 420 cut off a framed highlight. */
    int y = 62 + (i - view->start) * 90;
    SDL_Rect row = {0, (Sint16)y, 640, 90};
    clip_within(screen, row, bound);
    if (i == view->selected) {
        mainui_blit(screen, selection, 0,
                    y + (selection && selection->h < 90 ? (90 - selection->h) / 2 : 0));
    }
    bool borrowed;
    SDL_Surface *icon = app_icon(theme, app->icon, used, &borrowed);
    int x = 20;
    if (icon) {
        /* Stock 0x20090..0x201e8 reserves a fixed 71px icon lane.
         * Only icons exceeding the row in both dimensions are center-cropped. */
        if (icon->w > 90 && icon->h > 90) {
            SDL_Rect source = {(Sint16)((icon->w - 71) / 2), (Sint16)((icon->h - 71) / 2), 71, 71};
            SDL_Rect destination = {20, (Sint16)y, 0, 0};
            SDL_BlitSurface(icon, &source, screen, &destination);
        }
        else {
            mainui_blit(screen, icon, 20, y + (90 - icon->h) / 2);
        }
        x = 111;
        if (!borrowed) {
            SDL_FreeSurface(icon);
        }
    }
    /* The Favorite mark, unscaled, 20 px from the right and centred in
     * the row. The text lane ends 6 px before it on a Favorite's row and
     * 30 px from the right on others: a toggle moves nothing, but shows
     * or hides the end of a long label. */
    SDL_Surface *mark = theme->favorite;
    int mark_x = mark ? 640 - 20 - mark->w : 640;
    bool marked = mark && favorite && favorite[i - view->start];
    if (marked) {
        mainui_blit(screen, mark, mark_x, y + (90 - mark->h) / 2);
    }
    int end = marked ? mark_x - 6 : 610;
    if (mark) {
        clip_within(screen, (SDL_Rect){0, (Sint16)y, (Uint16)(end > 0 ? end : 0), 90}, bound);
    }
    /* With a description the title sits 30 px above it, not stock's 25,
     * so larger theme fonts keep the two apart. */
    bool description = app->description && *app->description;
    mainui_label(screen, theme->menu_font, theme->color, app->label, x,
                 description ? y + 15 : y + (90 - TTF_FontHeight(theme->menu_font)) / 2);
    if (description && i == view->selected && scroll && scroll->enabled) {
        scroll_description(screen, theme, app->description, x, y, end - x, bound, scroll);
    }
    else if (description) {
        /* grid.color on other rows; on the highlight, the list color that
         * the app's name already uses there, so it stays readable. */
        mainui_label(screen, theme->menu_font,
                     i == view->selected ? theme->color : theme->grid_color[0], app->description, x,
                     y + 45);
    }
}

void mainui_draw_apps(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                      const MainUIViewport *view, const bool *favorite, MainUIAppsScroll *scroll)
{
    bool used[4] = {false};
    /* Stock counts Apps rows as it counts games: 10/15 on row 10 of 15. */
    list_frame(screen, theme, NULL, mainui_translate(107, "Apps"), MAINUI_HEADER_APPS,
               view->total ? view->selected + 1 : 0, view->total ? view->total : -1);
    if (!view->total) {
        mainui_draw_empty(screen, theme);
        return;
    }
    /* TextMenu 0x1f8b0 draws row separators before selection/text. */
    SDL_Rect content = {0, 60, 640, 360};
    SDL_SetClipRect(screen, &content);
    for (int i = 1; i < 4; i++) {
        mainui_blit(screen, theme->divider, 0, 60 + i * 90);
    }
    mark_icons(theme, apps, view, used);
    for (int i = view->start; i <= view->end; i++) {
        app_row(screen, theme, apps, view, favorite, i, used, NULL, scroll);
    }
    SDL_SetClipRect(screen, NULL);
}

SDL_Rect mainui_draw_apps_selected(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                                   const MainUIViewport *view, const bool *favorite,
                                   MainUIAppsScroll *scroll)
{
    int y = 62 + (view->selected - view->start) * 90;
    /* Above the footer: the fourth row's highlight over its top 2 px does
     * not change while the description moves. */
    SDL_Rect area = {0, (Sint16)y, 640, (Uint16)(y + 90 > 420 ? 420 - y : 90)};
    SDL_SetClipRect(screen, &area);
    SDL_FillRect(screen, &area, SDL_MapRGB(screen->format, 24, 24, 24));
    mainui_blit(screen, theme->background, 0, 0);
    for (int i = 1; i < 4; i++) {
        mainui_blit(screen, theme->divider, 0, 60 + i * 90);
    }
    bool used[4] = {false};
    mark_icons(theme, apps, view, used);
    app_row(screen, theme, apps, view, favorite, view->selected, used, &area, scroll);
    SDL_SetClipRect(screen, NULL);
    return area;
}

/* Length of the longest prefix of text, ending at a character boundary, that
 * fits in width; at least one character so a line always advances. */
static size_t fitting_prefix(TTF_Font *font, const char *text, size_t length, int width)
{
    char line[256];
    size_t best = 0;
    for (size_t end = 1; end <= length && end < sizeof line; end++) {
        if (end < length && ((unsigned char)text[end] & 0xc0) == 0x80) {
            continue; /* Inside a UTF-8 character. */
        }
        memcpy(line, text, end);
        line[end] = 0;
        int w = 0;
        if (TTF_SizeUTF8(font, line, &w, NULL) || w > width) {
            break;
        }
        best = end;
    }
    if (!best) {
        while (best < length && (best == 0 || ((unsigned char)text[best] & 0xc0) == 0x80)) {
            best++;
        }
    }
    return best;
}

/* Split text into lines no wider than width, breaking at spaces and inside a
 * word only when it is wider than a line. Returns the number of lines. */
static int wrap_text(TTF_Font *font, const char *text, int width, char lines[][256], int most)
{
    int count = 0;
    while (*text == ' ') {
        text++;
    }
    while (*text && count < most) {
        size_t length = strlen(text);
        size_t fit = fitting_prefix(font, text, length, width);
        size_t cut = fit;
        if (fit < length && text[fit] != ' ') {
            /* Break at the last space that fits, if there is one. */
            for (size_t i = fit; i > 0; i--) {
                if (text[i - 1] == ' ') {
                    cut = i - 1;
                    break;
                }
            }
            if (cut == fit || !cut) {
                cut = fit;
            }
        }
        if (cut >= sizeof lines[0]) {
            cut = sizeof lines[0] - 1;
        }
        memcpy(lines[count], text, cut);
        lines[count][cut] = 0;
        count++;
        text += cut;
        while (*text == ' ') {
            text++;
        }
    }
    return count;
}

static void centered_label(SDL_Surface *screen, TTF_Font *font, SDL_Color color, const char *text,
                           int x, int width, int y)
{
    int w = 0;
    TTF_SizeUTF8(font, text, &w, NULL);
    mainui_label(screen, font, color, text, x + (width - w) / 2, y);
}

/* Stock's NotifyWindow (0x33bac) draws skin/pop-bg.png centred on the
 * screen, as the confirmation dialog does here, in that dialog's colours:
 * the title in the theme's total colour, the text and hint in grid.color. False, drawing nothing, without the
 * image or when the body does not fit it: the plain panel then shows it all. */
static bool draw_message_popup(SDL_Surface *screen, MainUITheme *theme, const char *title,
                               const char *body)
{
    if (!theme->loading_background_loaded) {
        theme->loading_background = mainui_theme_image(theme, "skin/pop-bg.png");
        theme->loading_background_loaded = true;
    }
    SDL_Surface *pop = theme->loading_background;
    if (!pop || pop->w < 200 || pop->h < 150 || pop->w > 640 || pop->h > 480) {
        return false;
    }
    int skip = TTF_FontLineSkip(theme->title_font);
    if (skip < 1) {
        skip = 1;
    }

    /* Title, body and hint as one block, centred in the art between 30 px
     * from its top and 45 px from its bottom, where art often has a frame or
     * a band (Super Onion Entertainment System's red one). Popup art is
     * usually as wide as the screen with a panel inset inside it, so the
     * body keeps 50 px off each side. */
    enum {
        TOP = 30,
        BOTTOM = 45,
        GAP = 20
    };

    int room = pop->h - TOP - BOTTOM - 2 * skip - 2 * GAP;
    int most = room / skip;
    if (most < 1) {
        return false;
    }
    if (most > 8) {
        most = 8;
    }
    char lines[9][256];
    int count = wrap_text(theme->title_font, body ? body : "", pop->w - 100, lines, most + 1);
    if (count > most) {
        return false;
    }
    int x = (640 - pop->w) / 2, y = (480 - pop->h) / 2;
    mainui_blit(screen, pop, x, y);
    SDL_Rect clip = {(Sint16)x, (Sint16)y, (Uint16)pop->w, (Uint16)pop->h};
    SDL_SetClipRect(screen, &clip);
    TTF_Font *font = theme->title_font;
    int block = skip + GAP + count * skip + GAP + skip;
    int top = y + TOP + (pop->h - TOP - BOTTOM - block) / 2;
    centered_label(screen, font, theme->total_color, title ? title : "", x, pop->w, top);
    top += skip + GAP;
    for (int i = 0; i < count; i++) {
        centered_label(screen, font, theme->grid_color[0], lines[i], x, pop->w, top);
        top += skip;
    }
    centered_label(screen, font, theme->grid_color[0], "A / B: close", x, pop->w, top + GAP);
    SDL_SetClipRect(screen, NULL);
    return true;
}

void mainui_draw_message(SDL_Surface *screen, MainUITheme *theme, const char *title,
                         const char *body)
{
    /* Modern: one box, A and B, as either closes it; the classic panels
     * below for a text too long even for a long note. */
    MainUIDialog dialog = {MAINUI_DIALOG_MESSAGE, title, body, "CLOSE", NULL};
    if (mainui_dialog_modern(theme) && mainui_draw_modern_dialog(screen, theme, &dialog)) {
        return;
    }
    if (draw_message_popup(screen, theme, title, body)) {
        return;
    }

    /* The body wraps to as many lines as it needs; the panel grows down for
     * more than one line, up to the bottom of the screen. Messages are
     * deliberately bounded; no path is ever interpreted as a format string or
     * a host command. */
    enum {
        TOP = 145,
        LEFT = 35,
        WIDTH = 570,
        BODY = 215,
        BOTTOM = 470
    };

    int skip = TTF_FontLineSkip(theme->title_font);
    if (skip < 1) {
        skip = 1;
    }
    char lines[8][256];
    int most = (BOTTOM - 10 - skip - 10 - BODY) / skip;
    if (most < 1) {
        most = 1;
    }
    if (most > 8) {
        most = 8;
    }
    int count = wrap_text(theme->title_font, body ? body : "", WIDTH, lines, most);
    int hint = count <= 1 ? 280 : BODY + count * skip + 10;
    int bottom = hint + skip + 10 > TOP + 190 ? hint + skip + 10 : TOP + 190;
    if (bottom > BOTTOM) {
        bottom = BOTTOM;
    }
    SDL_Rect panel = {20, TOP, 600, (Uint16)(bottom - TOP)};
    SDL_FillRect(screen, &panel, SDL_MapRGB(screen->format, 24, 24, 24));
    SDL_Rect clip = {LEFT, TOP + 5, WIDTH, (Uint16)(bottom - TOP - 10)};
    SDL_SetClipRect(screen, &clip);
    mainui_label(screen, theme->title_font, theme->title_color, title, LEFT, 160);
    for (int i = 0; i < count; i++) {
        mainui_label(screen, theme->title_font, theme->color, lines[i], LEFT, BODY + i * skip);
    }
    mainui_label(screen, theme->title_font, theme->hint_color, "A / B: close", LEFT, hint);
    SDL_SetClipRect(screen, NULL);
}

void mainui_draw_languages(SDL_Surface *screen, MainUITheme *theme, const MainUILanguages *list)
{
    list_frame(screen, theme, mainui_translate(15, "Settings"),
               mainui_translate(23, "Change language"), MAINUI_HEADER_LANGUAGE,
               list->count ? list->selected + 1 : 0, list->count);
    /* Settings' selection art, loaded once. */
    SDL_Surface *selection = mainui_theme_settings_artwork(theme)->selection;
    int top = theme->title_left ? 62 : 60;
    int start = list->start;
    for (int i = start; i < list->count && i < start + 6; i++) {
        int y = top + (i - start) * 60;
        SDL_Rect clip = {0, (Sint16)y, 640, (Uint16)(y + 60 > 420 ? 420 - y : 60)};
        SDL_SetClipRect(screen, &clip);
        if (i == list->selected) {
            mainui_blit(screen, selection, 0, y);
        }
        mainui_label(screen, theme->menu_font, theme->color, list->entries[i].name, 20,
                     y + (60 - TTF_FontHeight(theme->menu_font)) / 2);
    }
    SDL_SetClipRect(screen, NULL);
}
