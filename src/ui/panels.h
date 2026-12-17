/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_PANELS_H
#define MAINUI_PANELS_H
#include "catalog/catalog.h"
#include "localization/language.h"
#include "menus/context.h"
#include "menus/stock_settings.h"
#include "ui/theme.h"
void mainui_draw_header_image(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *title);
void mainui_draw_list_header_image(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *title);
void mainui_draw_header(SDL_Surface *screen, MainUITheme *theme, const char *title);
/* A label wider than room, shortened at a character boundary to end in
 * "..." 5 px clear of room's end; false, leaving shown as it was, for one
 * that fits whole. */
bool mainui_fit_label(TTF_Font *font, const char *label, int room, char shown[512]);
/* The header title.align "left" gives a page: its picture, then `parent`
 * (or none) and the title, from the left. A console's own 32x32 `picture`,
 * when not NULL, replaces the page's. */
void mainui_draw_page_header(SDL_Surface *screen, MainUITheme *theme, const char *parent,
                             const char *title, MainUIHeaderIcon icon, SDL_Surface *picture);
void mainui_draw_catalog_loading(SDL_Surface *screen, MainUITheme *theme, bool cancelling);
void mainui_draw_confirmation(SDL_Surface *screen, MainUITheme *theme, int title_id, int body_id);
/* A confirmation's title and body: each its translation, or its own
 * built-in English where missing or blank (none for an unknown ID). */
void mainui_confirmation_texts(int title_id, int body_id, const char **title, const char **body);
void mainui_draw_confirmation_text(SDL_Surface *screen, MainUITheme *theme, const char *title,
                                   const char *body);
/* Black at 0xAA alpha over 640x420, made once for the screen's format. */
SDL_Surface *mainui_popup_dim(SDL_Surface *screen, MainUITheme *theme);
/* Darken everything but the footer (0,0)-(640,420) with black at 0xAA alpha,
 * as stock does before it draws a popup. */
void mainui_dim_popup_background(SDL_Surface *screen, MainUITheme *theme);
/* The same over the whole screen, for a popup over a view without a footer. */
void mainui_dim_popup_screen(SDL_Surface *screen, MainUITheme *theme);
/* ellipsis: shorten a label too wide for the popup to end in "...";
 * without it a label is cut off at the popup's edge, as in v1.0.9. */
void mainui_draw_context(SDL_Surface *screen, MainUITheme *theme, const MainUIContext *context,
                         bool ellipsis);
/* The same themed popup, without the standard OK/CANCEL footer. */
void mainui_draw_media_context(SDL_Surface *screen, MainUITheme *theme,
                               const MainUIContext *context);
void mainui_draw_languages(SDL_Surface *screen, MainUITheme *theme, const MainUILanguages *list);
void mainui_draw_footer(SDL_Surface *screen, MainUITheme *theme, int page, int total);
/* A Settings value between its arrows, centred in the 200 px lane stock's
 * Settings reserves (0x28f34) for the row at y. A wider one takes the
 * arrows' room too, without arrows, and ends in "..." if still too wide.
 * Unselected, it is in list.valuecolor; with list.arrows "selected", only a
 * selected row shows its arrows. The value stays where it is either way.
 * text_y is the value's top. */
void mainui_draw_setting_value(SDL_Surface *screen, MainUITheme *theme, const char *value, int y,
                               int text_y, bool selected);
/* Where every Settings row's label starts: x 80, as stock; with the theme's
 * list.settingsicons "compact", where the icons are centred on x 34, x 65,
 * or 7 px right of the widest icon of the rows listed when that is further,
 * so no label meets an icon. */
int mainui_settings_text_x(MainUITheme *theme, const MainUIStockSettings *settings);
/* wifi: the Wi-Fi row's value (mainui_wifi_status_text()). */
void mainui_draw_settings(SDL_Surface *screen, MainUITheme *theme,
                          const MainUIStockSettings *settings, const char *wifi);

/* favorite[row], for the four rows from view->start (NULL for none): the
 * app is a Favorite, marked with the theme's skin/ic-favorite-mark.png at the
 * row's right. With that image, every row's text stops short of it. */
/* The selected app's description, too long for its row, scrolls as a long
 * ROM-list title does, with .romListTitleScroll's settings: enabled, bounce
 * and speed (px/s); started once its delay has passed; offset (pixels) and
 * moving (ms) say how far, as for a title. animate is set while it is
 * shown, from the selection on, so frames keep coming. */
typedef struct {
    bool enabled, bounce, started;
    int speed;
    uint64_t offset, moving;
    bool animate;
} MainUIAppsScroll;

void mainui_draw_apps(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                      const MainUIViewport *view, const bool *favorite, MainUIAppsScroll *scroll);
/* Only the selected row, over the background, for the description's next
 * frame; the area drawn, above the footer. */
SDL_Rect mainui_draw_apps_selected(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                                   const MainUIViewport *view, const bool *favorite,
                                   MainUIAppsScroll *scroll);
/* Apps as a grid ("apps": "grid" in console-view.json), laid out as the
 * Games grid: eight apps a page, four columns and two rows of 155x170 cells
 * from (10, 75), each app's name under its icon in the grid font and colors,
 * the selected one scrolling within its cell when too long, as a list's
 * long title does with scroll, and the page counter in the footer. Theme
 * tiles and icons are drawn at their own size, cut to their cell.
 * favorite[cell], for the cells from view->start (NULL for none): the app
 * is a Favorite, marked at the cell's top right. */
#define MAINUI_APPS_GRID_COLUMNS 4
#define MAINUI_APPS_GRID_ROWS 2
void mainui_draw_apps_grid(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                           const MainUIViewport *view, const bool *favorite,
                           MainUIAppsScroll *scroll);
/* Only the selected cell's name, over what a full frame has under it, for
 * the scrolling name's next frame; the area drawn. */
SDL_Rect mainui_draw_apps_grid_label(SDL_Surface *screen, MainUITheme *theme, MainUICatalog *apps,
                                     const MainUIViewport *view, const bool *favorite,
                                     MainUIAppsScroll *scroll);
void mainui_draw_message(SDL_Surface *screen, MainUITheme *theme, const char *title,
                         const char *body);
/* A classic message's hint: the button that confirms and stock's OK (ID 46)
 * in the language set, "A: OK", or "B: OK" with .swapab; both close it. Kept
 * until the next call. */
const char *mainui_close_hint(const MainUITheme *theme);
/* Draw stock Empty.png at its natural size, centered in the 640x480 surface. */
void mainui_draw_empty(SDL_Surface *screen, MainUITheme *theme);
/* A folder in a game list, or a listed console, shows its game count, "(N)",
 * instead of the normal current/total, always ending at x 620, or starting
 * at x 20 with the alternative footer. */
void mainui_draw_folder_footer(SDL_Surface *screen, MainUITheme *theme, int count);
/* Popup hints use translated OK/CANCEL with the same theme spacing as lists. */
void mainui_draw_popup_footer(SDL_Surface *screen, MainUITheme *theme);
/* The keyboard's: A's SELECT, B's CANCEL, and on the other side Select's
 * picture and "ALL", or "SELECT: ALL" without one, where it fits. */
void mainui_draw_keyboard_footer(SDL_Surface *screen, MainUITheme *theme, SDL_Surface *select);
/* Draw the stock four-digit game ordinal using theme digit-strip artwork. */
void mainui_draw_detail_counter(SDL_Surface *screen, MainUITheme *theme, int ordinal);
/* B's BACK hint alone, for a screen where A does nothing more. */
void mainui_draw_back_footer(SDL_Surface *screen, MainUITheme *theme);
/* A's SELECT hint alone, for Home, where B does nothing. */
void mainui_draw_home_footer(SDL_Surface *screen, MainUITheme *theme);
#endif
