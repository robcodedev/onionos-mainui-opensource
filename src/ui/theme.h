/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_THEME_H
#define MAINUI_THEME_H
#include "core/core.h"
#include "menus/stock_settings.h"
#include "platform/files.h"
#include <SDL.h>
#include <SDL_ttf.h>

/* A skin/preview-bg.png at least this tall reaches the bottom of the screen
 * from y 60: on lists showing a preview it runs on behind the footer. */
#define MAINUI_PREVIEW_FOOTER_HEIGHT 420
/* Decoded Apps icons kept (MainUITheme's app_icons): the Apps list uses
 * four, the grid all of them, enough for a page's eight, the selected
 * app's own selected icon, and some of the page before. */
#define MAINUI_APP_ICONS 16

typedef struct {
    bool loaded;
    SDL_Surface *icons[SET_COUNT], *selection, *left, *right;
} MainUISettingsArtwork;

/* The pages a left-aligned header (title.align "left") gives a picture:
 * skin/header/<name>.png, 20x20, on skin/header-badge.png, 32x32. */
typedef enum {
    MAINUI_HEADER_NONE = -1,
    MAINUI_HEADER_SETTINGS,
    MAINUI_HEADER_DISPLAY,
    MAINUI_HEADER_WIFI,
    MAINUI_HEADER_ABOUT,
    MAINUI_HEADER_LANGUAGE,
    MAINUI_HEADER_APPS,
    MAINUI_HEADER_FAVORITES,
    MAINUI_HEADER_RECENTS,
    MAINUI_HEADER_GAMES,
    MAINUI_HEADER_EXPERT,
    MAINUI_HEADER_SEARCH,
    MAINUI_HEADER_COUNT
} MainUIHeaderIcon;

/* A page's parent in a left-aligned header (title.align "left"): its name,
 * and the page picture or the console's picture shown before it, as set by
 * the app for screens drawn without it, such as Game Info. */
typedef struct {
    const char *parent;
    MainUIHeaderIcon icon;
    SDL_Surface *picture;
} MainUIPageParent;

/* A title's line breaks, as offsets into it; the lines' surfaces are kept in
 * the theme's text cache. used is 0 for an empty slot. */
typedef struct {
    TTF_Font *font;
    int width;
    unsigned used, count;
    char title[4096];

    struct {
        unsigned short start, length;
    } lines[256];
} MainUITitleLayout;

typedef enum {
    MAINUI_DIALOG_TITLE_FONT,
    MAINUI_DIALOG_LIST_FONT,
    MAINUI_DIALOG_HINT_FONT
} MainUIDialogFont;

/* Owns all loaded surfaces and fonts. Initialize with mainui_theme_open and
 * release exactly once with mainui_theme_close; both operate on the UI thread.
 * This initial preview loader does not yet implement the full theme contract.
 */
typedef struct {
    SDL_Surface *background, *titlebar, *footer, *selection, *icon, *folder, *preview_background,
        *logo, *empty, *favorite, *number_background, *number_digits, *divider;
    MainUISettingsArtwork settings_artwork;
    SDL_Surface *popup_backgrounds[6], *popup_selection;
    bool popup_loaded[6], popup_selection_loaded;
    SDL_Surface *loading_background;
    bool loading_background_loaded;
    SDL_Surface *apps_selection;
    bool apps_selection_loaded;
    /* Apps' decoded icons, by icon path, so a redraw does not decode them
     * again: the list's visible rows in the first four slots
     * (mainui_draw_apps()), the grid's visible cells and selected icons, and
     * those last shown, in all of them (mainui_draw_apps_grid()). A path
     * with no surface is one that did not decode. app_icon_used orders the
     * slots by last use (app_icon_clock). */
    SDL_Surface *app_icons[MAINUI_APP_ICONS];
    char *app_icon_paths[MAINUI_APP_ICONS];
    unsigned app_icon_used[MAINUI_APP_ICONS], app_icon_clock;

    struct {
        TTF_Font *font;
        SDL_Color color;
        char text[4096];
        SDL_Surface *surface;
        unsigned used;
    } text_cache[32];

    unsigned text_clock;

    /* Game Info title line breaks for the last 5 titles shown, kept while
     * moving between games and leaving Game Info, cleared with the theme. */
    MainUITitleLayout title_layouts[5];
    unsigned title_layout_clock;

    /* Context menu labels as shown, shortened with "..." when too wide for
     * the popup, for the last 6 drawn, cleared with the theme (dialogs.c). */
    struct {
        TTF_Font *font;
        int room;
        char label[512], shown[512];
        unsigned used;
    } context_labels[6];

    unsigned context_label_clock;
    SDL_Surface *detail_default;
    bool detail_default_loaded;
    TTF_Font *battery_font;
    SDL_Surface *battery_icons[6];
    SDL_Surface *wifi_connected, *wifi_locked, *wifi_signal[4];
    SDL_Surface *wifi_hotspot;
    bool wifi_online, hotspot_on;
    int wifi_signal_level;
    char wifi_address[64];
    int battery_percent, battery_align, battery_offset_x, battery_offset_y;
    bool battery_visible, battery_fixed, battery_charging;
    SDL_Color battery_color;
    TTF_Font *font, *title_font, *grid_font, *hint_font, *menu_font, *description_font,
        *detail_font;
    /* Game Info's metadata and description: .gameInfoFontSize's size, or 3/4
     * of the ROM list's font size when that is set (.romListFontSize), at
     * least 15, either info_sized; else detail_font, which TXT walkthroughs
     * keep, and which it is when the sizes match. */
    TTF_Font *info_font;
    bool info_sized;
    SDL_Surface *tiles[2], *dots[2], *buttons[2];
    SDL_Surface *expert_selection; /* skin/bg-ra-list-item.png */
    TTF_Font *expert_font;         /* Expert labels: grid.fontascii or list.font */
    SDL_Surface *popup_dim;        /* black at 0xAA alpha over 640x420 */

    /* config.json's optional "dialog" section, after overrides: the style
     * and, for a modern dialog only, its colors and the overlay's opacity
     * (percent). Classic dialogs are drawn as before. */
    struct {
        bool modern;
        SDL_Color background, title, text, button, button_background, border;
        int overlay;
        /* Modern only: title.font, list.font and hint.font (NULL: the
         * default font) and their sizes, by MainUIDialogFont, to open them
         * smaller for a long text. */
        char *faces[3];
        int sizes[3];
    } dialog;
    /* The modern renderer's fonts, icons, overlay and last dialog, made on
     * first use (ui/modern_dialog.c); never with the classic style. */
    struct MainUIModernDialog *modern_dialog;
    /* Set by the app for each frame drawn under the context menu, a
     * confirmation or a message: footers darken the background behind
     * their bar with popup_dim. */
    bool footer_dimmed;
    /* Set by the app for each list frame showing a preview whose
     * preview-bg.png is at least 420 px tall: footers draw that background's
     * part below y 420 behind their bar (mainui_preview_footer_rows). Not a
     * theme setting. */
    bool footer_preview;
    /* preview.json's "width": the preview pane's, from the right edge; 0 as
     * always (mainui_preview_edge()). Set once at startup. */
    int preview_width;
    SDL_Color grid_color[2], hint_color, title_color, page_color, total_color;
    /* gamelist.searchcolor for the matched part of a title in an in-list
     * search; without it (search_color_set false) a colour that stands out
     * from list.color is chosen. */
    SDL_Color search_color;
    bool search_color_set;
    bool hide_icons, hide_hints;
    /* The footer's alternative layout, from the configuration it was opened
     * with (MainUIConfig.footer_alt): counter left, hints right, B first. */
    bool footer_alt;
    /* MainUIConfig.swap_ab: buttons[0], the confirming button's hint, is the
     * B picture and buttons[1] the A picture. */
    bool swap_ab;
    /* Font size 0 in config.json: stock draws no text in that role. The font
     * itself still opens at the default size for dialogs and other screens. */
    bool hide_title_text, hide_hint_text, hide_grid_text, hide_expert_text;
    char directory[4096], fallback[4096], sd[4096], profile[4096];
    /* The theme's consoles folder, its own pictures for the carousel and
     * the list's consoles, or "" when it has none. */
    char consoles[4096];
    SDL_Color color;
    /* list.selectedcolor: text on the selected row of a list drawn with the
     * selection bar, its value too; else `color`. */
    SDL_Color selected_color;
    /* list.valuecolor: Settings values on unselected rows, else `color`. */
    SDL_Color value_color;
    /* list.arrows "selected": a value's arrows only on the selected row. */
    bool arrows_selected;
    /* list.settingsicons "compact": Settings' labels start nearer their
     * icons, as far as the widest icon allows. */
    bool settings_compact;
    /* title.align "left": page headers start at the left, after a picture
     * and the parent page; "center", missing or invalid keeps stock's. */
    bool title_left;
    /* That parent: the title font at 70% of title.size (opened only for a
     * left-aligned title), in list.valuecolor when the theme sets one
     * (value_color_set), else in the title color. */
    TTF_Font *parent_font;
    bool value_color_set;
    /* keyboard.color: the keyboard field's text, cursor and selection box,
     * for a dark input.png; without it they are black, as in stock. */
    SDL_Color keyboard_color;
    bool keyboard_color_set;
    /* Their pictures, decoded the first time a header asks for them and
     * kept with the theme; NULL when missing or not of their exact size. */
    SDL_Surface *header_badge, *header_icons[MAINUI_HEADER_COUNT];
    bool header_badge_loaded, header_icon_loaded[MAINUI_HEADER_COUNT];
    /* The open console's header picture (32x32), and the name it was
     * decoded from: kept while that console's list and folders are shown,
     * replaced by the next console's. */
    SDL_Surface *header_console;
    char header_console_name[320];
    int icon_margin; /* gamelist.iconleftmargin, or -1 */
    /* A non-English language is saved: prefer wqy-microhei.ttc as fallback font.
     * Read when the theme is opened; a language change that needs another
     * fallback restarts MainUI (docs/THEMES.md). */
    bool language_font;
    /* At least one theme font could not be opened and a built-in one is used. */
    bool fallback_font_used;
    /* First reason mainui_theme_open_sd() failed, when it is not an SDL error. */
    char error[512];
} MainUITheme;

/* Load the selected theme, with the given built-in asset directory as fallback.
 * On failure the context is cleared and any partially loaded resources freed.
 */
bool mainui_theme_open(MainUITheme *theme, const char *directory, const char *fallback,
                       const MainUIConfig *config);
/* Explicit SD root enables profile artwork and device-absolute font mapping.
 * The profile's images replace the theme's, and its config.json is merged
 * over the theme's (apply_overrides in theme.c). Closing/reopening
 * invalidates caches. */
bool mainui_theme_open_sd(MainUITheme *theme, const char *directory, const char *fallback,
                          const char *sd, const MainUIConfig *config);
/* Resolve a configured font path; loading failure uses the built-in default. */
bool mainui_theme_font_path(const MainUITheme *theme, const char *name, char out[4096]);
/* A modern dialog's title, list or hint font at size, opened anew; the
 * caller closes it. NULL with the classic style. */
TTF_Font *mainui_theme_dialog_font(MainUITheme *theme, MainUIDialogFont role, int size);
/* Return caller-owned profile/active/built-in artwork, or NULL. */
SDL_Surface *mainui_theme_image(const MainUITheme *theme, const char *name);
/* Return a caller-owned icon from its resolved path or built-in icon pack. */
SDL_Surface *mainui_theme_console_icon(const MainUITheme *theme, const char *path);
/* Lazy, theme-owned immutable artwork, UI thread only. Missing/undecodable
 * assets are cached too. Borrow until theme_close; do not free or modify.
 * Popup rows must be 1..6; invalid rows return NULL. Theme reopening invalidates
 * every cache and retries assets, including previous misses. */
const MainUISettingsArtwork *mainui_theme_settings_artwork(MainUITheme *theme);
/* A left-aligned header's page picture (20x20) and the badge under it
 * (32x32): the profile's skin, else the theme's own, never the built-in
 * theme's. NULL when missing, unreadable or of another size. */
SDL_Surface *mainui_theme_header_icon(MainUITheme *theme, MainUIHeaderIcon icon);
SDL_Surface *mainui_theme_header_badge(MainUITheme *theme);
/* A console's own header picture, `name` relative to the theme (such as
 * skin/header/consoles/sfc.png), exactly 32x32, drawn without a badge; from
 * the profile's skin or the theme as above. Decoded once per console. */
SDL_Surface *mainui_theme_header_console(MainUITheme *theme, const char *name);
/* A copy of text rendered blended in one color (TTF_RenderUTF8_Blended):
 * the same shapes in `color`. NULL if it cannot be made. */
SDL_Surface *mainui_text_recolor(SDL_Surface *text, SDL_Color color);
SDL_Surface *mainui_theme_text(MainUITheme *, TTF_Font *, const char *, SDL_Color);
SDL_Surface *mainui_theme_popup_background(MainUITheme *theme, int rows);
SDL_Surface *mainui_theme_popup_selection(MainUITheme *theme);
/* Lazy default detail thumbnail, borrowed until theme_close. */
SDL_Surface *mainui_theme_detail_default(MainUITheme *theme);
void mainui_theme_close(MainUITheme *theme);
#endif
