/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_APP_INFO_H
#define MAINUI_APP_INFO_H
#include "ui/media_text.h"
#include "ui/theme.h"
#include <SDL.h>
#include <stdbool.h>

/* An app's description, from Info in the Apps context menu: a popup over
 * Apps, titled with the app's name, its text wrapped to the popup, a page
 * of it from text.top. It keeps copies of both, so nothing it shows
 * depends on the list after it opens. */
typedef struct {
    bool open;
    char *title;
    MainUITextReader text;
    int page; /* lines a page, as last drawn; 0 before */
} MainUIAppInfo;

/* The description has something to show: a character other than a space,
 * a tab or a line break. Info is offered only then. */
bool mainui_app_info_shown(const char *description);
/* Opens the popup on title and description; false, leaving it closed, when
 * the description has nothing to show or memory runs out. */
bool mainui_app_info_open(MainUIAppInfo *info, const char *title, const char *description);
void mainui_app_info_close(MainUIAppInfo *info);
/* A key while open: A, B and Select close it; Up and Down scroll a line,
 * Left, Right, L2 and R2 a page, never past either end; any other does
 * nothing. */
void mainui_app_info_key(MainUIAppInfo *info, SDLKey key);
/* As a modern dialog with the theme's "dialog" style "modern"; else on the
 * theme's skin/pop-bg.png, as messages are, or the plain panel. */
void mainui_app_info_draw(MainUIAppInfo *info, MainUITheme *theme, SDL_Surface *screen);
#endif
