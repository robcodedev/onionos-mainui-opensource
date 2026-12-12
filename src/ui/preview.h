/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_PREVIEW_H
#define MAINUI_PREVIEW_H
#include "catalog/catalog.h"
#include "catalog/library.h"
#include "menus/console_view.h"
#include "menus/preview_config.h"
#include "ui/theme.h"
#include <stdatomic.h>

#define MAINUI_THUMBNAIL_CACHE_SIZE 32

/* Owns up to 32 scaled thumbnails (at most about 11 MiB at 32 bpp). The selected
 * image borrows a cache surface. Failed reads occupy a slot too. */
typedef struct {
    SDL_Surface *image;
    /* The console page's thumbnails folder (console-view.json), or NULL:
     * borrowed, set before each request. */
    const char *thumbs;
    /* The theme's consoles folder, tried before thumbs, or NULL or "":
     * borrowed, set before each request like thumbs. */
    const char *theme_consoles;
    const char *theme_fallback; /* borrowed theme path, used only on UI thread */

    struct {
        char key[MAINUI_PATH_MAX];
        SDL_Surface *image;
        uint64_t used;
    } cache[MAINUI_THUMBNAIL_CACHE_SIZE];

    /* The consoles of the last 6 saved games whose saved imgpath could not
     * be used (mainui_catalog_source()), by a hash of catalog, launcher and
     * ROM, so a list redraw reads no launcher's config.json again. */
    struct {
        uint64_t hash, used;
        bool found;
        MainUISource source;
    } sources[6];

    uint64_t clock;
    char key[MAINUI_PATH_MAX];
    SDL_Thread *thread;
    atomic_bool done;
    SDL_Surface *decoded;
    char loading[MAINUI_PATH_MAX];
    bool loading_console;
    /* A console's pictures to try, best first, copied for the worker. */
    char loading_thumbs[MAINUI_CONSOLE_THUMBS][MAINUI_PATH_MAX];
    int loading_thumb_count;
    char loading_icon[MAINUI_PATH_MAX];
    char loading_fallback[MAINUI_PATH_MAX];
    Uint32 changed_at;
    bool pending;
    const MainUICatalog *prefetch_catalog;
    const MainUILibrary *prefetch_library;
    char prefetch_directory[MAINUI_PATH_MAX];
    int prefetch_selected, prefetch_folder, prefetch_next;

    /* preview.json's rounded style, for the picture shown only; allocated
     * when first drawn, never in classic. */
    struct {
        SDL_Surface *underlay; /* for the size and style below */
        int width, height, radius;
        MainUIPreviewStyle style;
        SDL_Surface *rounded;      /* a cover's rounded copy */
        const SDL_Surface *source; /* that cover, a cache surface */
        char source_key[MAINUI_PATH_MAX];
        int rounded_radius;
        uint8_t corner[24 * 24]; /* coverage of a corner of corner_radius */
        int corner_radius;
    } effect;
} MainUIPreview;

/* Decode uncached selection first, then n+1, n+2, n-1 and n-2 on one worker.
 * Neighbors share the bounded cache. Only the UI thread publishes pixels.
 * Synchronous mode is for deterministic snapshots. Close joins outstanding work. */
void mainui_preview_request(MainUIPreview *, MainUICatalog *, const MainUILibrary *, int selected,
                            bool synchronous);
/* Wait up to wait_ms for the selected cover, then fall back to the asynchronous
 * path. 0 never waits; MAINUI_PREVIEW_WAIT_FOREVER decodes synchronously. */
#define MAINUI_PREVIEW_WAIT_FOREVER UINT32_MAX
void mainui_preview_request_within(MainUIPreview *, MainUICatalog *, const MainUILibrary *,
                                   int selected, Uint32 wait_ms);
void mainui_preview_update(MainUIPreview *preview, MainUICatalog *catalog,
                           const MainUILibrary *library, int selected);
int mainui_preview_edge(const MainUITheme *theme);
void mainui_preview_draw(MainUIPreview *preview, const MainUITheme *theme, SDL_Surface *screen);
/* As mainui_preview_draw(), with image (a video frame) in place of the
 * cover, or the cover when image is NULL. With style "rounded"
 * (preview.json), a semi-transparent rounded underlay padding px around the
 * picture, within the preview pane and the current clip, and a cover's
 * corners rounded (a video's stay square); NULL or classic draws as always. */
void mainui_preview_draw_image(MainUIPreview *preview, const MainUITheme *theme,
                               SDL_Surface *screen, SDL_Surface *image,
                               const MainUIPreviewStyle *style);
void mainui_preview_close(MainUIPreview *preview);
#endif
