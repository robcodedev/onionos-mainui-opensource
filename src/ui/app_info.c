/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/app_info.h"
#include "ui/drawing.h"
#include "ui/modern_dialog.h"
#include "ui/panels.h"
#include <stdlib.h>
#include <string.h>

bool mainui_app_info_shown(const char *description)
{
    for (const char *c = description; c && *c; c++) {
        if (*c != ' ' && *c != '\t' && *c != '\r' && *c != '\n') {
            return true;
        }
    }
    return false;
}

bool mainui_app_info_open(MainUIAppInfo *info, const char *title, const char *description)
{
    mainui_app_info_close(info);
    if (!mainui_app_info_shown(description)) {
        return false;
    }
    info->title = strdup(title ? title : "");
    if (!info->title || !mainui_text_open_text(&info->text, description)) {
        mainui_app_info_close(info);
        return false;
    }
    info->open = true;
    return true;
}

void mainui_app_info_close(MainUIAppInfo *info)
{
    free(info->title);
    mainui_text_close(&info->text);
    *info = (MainUIAppInfo){0};
}

void mainui_app_info_key(MainUIAppInfo *info, SDLKey key)
{
    if (key == SDLK_RETURN || key == SDLK_ESCAPE || key == SDLK_RCTRL) {
        mainui_app_info_close(info);
        return;
    }
    int page = info->page > 0 ? info->page : 1;
    int step = key == SDLK_UP                         ? -1
               : key == SDLK_DOWN                     ? 1
               : key == SDLK_LEFT || key == SDLK_HOME ? -page
               : key == SDLK_RIGHT || key == SDLK_END ? page
                                                      : 0;
    MainUITextReader *text = &info->text;
    int top = text->top + step;
    if (text->complete) { /* else the next draw finds the end */
        int last = text->count > page ? text->count - page : 0;
        top = top > last ? last : top;
    }
    text->top = top < 0 ? 0 : top;
}

static int measure(const char *text, void *font)
{
    int width = 0;
    TTF_SizeUTF8(font, text, &width, NULL);
    return width;
}

/* Lays a page of rows lines out at width from text.top; returns how many
 * show, and in size how many the popup is sized for: a short text's own,
 * else rows, so that it keeps its size to the last page. */
static int page_of(MainUIAppInfo *info, TTF_Font *font, int width, int rows, int *size)
{
    info->page = rows;
    int shown = mainui_text_view(&info->text, width, measure, font, rows);
    *size = info->text.top > 0 || info->text.count > rows ? rows : shown;
    return shown;
}

static void centered(SDL_Surface *screen, TTF_Font *font, SDL_Color color, const char *text, int x,
                     int width, int y)
{
    int w = 0;
    TTF_SizeUTF8(font, text, &w, NULL);
    mainui_label(screen, font, color, text, x + (width - w) / 2, y);
}

/* As a message on skin/pop-bg.png (draw_message_popup() in panels.c): the
 * title, text and hint as one block in the art, in its colors. False,
 * drawing nothing, without usable art. */
static bool on_popup(MainUIAppInfo *info, MainUITheme *theme, SDL_Surface *screen, char *line)
{
    if (!theme->loading_background_loaded) {
        theme->loading_background = mainui_theme_image(theme, "skin/pop-bg.png");
        theme->loading_background_loaded = true;
    }
    SDL_Surface *pop = theme->loading_background;
    TTF_Font *font = theme->title_font;
    int skip = font ? TTF_FontLineSkip(font) : 0;
    if (!pop || pop->w < 200 || pop->h < 150 || pop->w > 640 || pop->h > 480 || skip < 1) {
        return false;
    }

    enum {
        TOP = 30,
        BOTTOM = 45,
        GAP = 20
    };

    int rows = (pop->h - TOP - BOTTOM - 2 * skip - 2 * GAP) / skip;
    if (rows < 1) {
        return false;
    }
    int size, shown = page_of(info, font, pop->w - 100, rows, &size);
    int x = (640 - pop->w) / 2, y = (480 - pop->h) / 2;
    mainui_blit(screen, pop, x, y);
    SDL_Rect clip = {(Sint16)x, (Sint16)y, (Uint16)pop->w, (Uint16)pop->h};
    SDL_SetClipRect(screen, &clip);
    int block = skip + GAP + size * skip + GAP + skip;
    int top = y + TOP + (pop->h - TOP - BOTTOM - block) / 2;
    centered(screen, font, theme->total_color, info->title, x, pop->w, top);
    top += skip + GAP;
    for (int i = 0; i < shown; i++) {
        mainui_text_line(&info->text, info->text.top + i, line);
        centered(screen, font, theme->grid_color[0], line, x, pop->w, top + i * skip);
    }
    top += size * skip;
    centered(screen, font, theme->grid_color[0], mainui_close_hint(theme), x, pop->w, top + GAP);
    SDL_SetClipRect(screen, NULL);
    return true;
}

/* As a message's plain panel (mainui_draw_message()), at its tallest. */
static void on_panel(MainUIAppInfo *info, MainUITheme *theme, SDL_Surface *screen, char *line)
{
    enum {
        TOP = 145,
        LEFT = 35,
        WIDTH = 570,
        BODY = 215,
        BOTTOM = 470
    };

    TTF_Font *font = theme->title_font;
    int skip = font ? TTF_FontLineSkip(font) : 0;
    if (skip < 1) {
        return;
    }
    int rows = (BOTTOM - 10 - skip - 10 - BODY) / skip;
    int size, shown = page_of(info, font, WIDTH, rows < 1 ? 1 : rows, &size);
    int hint = size <= 1 ? 280 : BODY + size * skip + 10;
    int bottom = hint + skip + 10 > TOP + 190 ? hint + skip + 10 : TOP + 190;
    bottom = bottom > BOTTOM ? BOTTOM : bottom;
    SDL_Rect panel = {20, TOP, 600, (Uint16)(bottom - TOP)};
    SDL_FillRect(screen, &panel, SDL_MapRGB(screen->format, 24, 24, 24));
    SDL_Rect clip = {LEFT, TOP + 5, WIDTH, (Uint16)(bottom - TOP - 10)};
    SDL_SetClipRect(screen, &clip);
    mainui_label(screen, font, theme->title_color, info->title, LEFT, 160);
    for (int i = 0; i < shown; i++) {
        mainui_text_line(&info->text, info->text.top + i, line);
        mainui_label(screen, font, theme->color, line, LEFT, BODY + i * skip);
    }
    mainui_label(screen, font, theme->hint_color, mainui_close_hint(theme), LEFT, hint);
    SDL_SetClipRect(screen, NULL);
}

void mainui_app_info_draw(MainUIAppInfo *info, MainUITheme *theme, SDL_Surface *screen)
{
    if (!info->open) {
        return;
    }
    if (mainui_draw_modern_text(screen, theme, info->title, &info->text, &info->page)) {
        return;
    }
    char *line = malloc(MAINUI_TEXT_LINE_BYTES);
    if (line && !on_popup(info, theme, screen, line)) {
        on_panel(info, theme, screen, line);
    }
    free(line);
}
