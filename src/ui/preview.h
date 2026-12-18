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
/* With preview.json's "width", covers are larger, so the thumbnails keep to
 * what 32 legacy ones can take at most: 32 x 250 x 360 x 4 bytes. */
#define MAINUI_THUMBNAIL_BUDGET (32u * 250u * 360u * 4u)

/* Whether a thumbnail's visible bounds are known: not yet, none (every
 * pixel transparent), or in visible. */
enum {
    MAINUI_VISIBLE_UNKNOWN,
    MAINUI_VISIBLE_NONE,
    MAINUI_VISIBLE_FOUND
};

typedef struct {
    SDL_Surface *image;
    /* preview.json's "width", 0 as always: covers are fitted within it and
     * 360 px. Set once at startup; mainui_preview_close() keeps it. */
    int width;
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
        /* The rounded style's bounds of image's visible pixels (alpha above
         * 0): x, y, w, h, found when first drawn rounded. */
        Sint16 visible[4];
        uint8_t visible_state; /* MAINUI_VISIBLE_* */
    } cache[MAINUI_THUMBNAIL_CACHE_SIZE];

    uint32_t reduced; /* bit i: cache[i] was scaled down from a larger picture */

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
    bool decoded_reduced;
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
/* The preview pane's left edge: 640 less preview.json's "width", else the
 * theme's preview background's edge, or 390 without one, as always. */
/* For a frame that requests no cover (Home, the console grid, a list
 * with preview.json's "enabled" false): joins a load that has finished,
 * keeping its picture cached, and, with none running, forgets the
 * picture wanted, so nothing holds idle frames back and the next
 * request looks again. Starts nothing. */
void mainui_preview_settle(MainUIPreview *preview);

int mainui_preview_edge(const MainUITheme *theme);
/* Clip to the part of clip right of edge, from top for height px, as a
 * pane's picture is cut to it. */
void mainui_preview_clip_pane(SDL_Surface *screen, const SDL_Rect *clip, int edge, int top,
                              int height);
/* The width a cover is centred in, from the edge: the pane's, else 250. */
int mainui_preview_span(const MainUITheme *theme);

/* The top of a list's cover or video height px tall in the 360 px band
 * from y 60, by preview.json's "valign" (style NULL: centred, as always).
 * At the top or bottom, a rounded style's visible underlay keeps up to its
 * padding from that edge, as far as the room left allows. */
int mainui_preview_top(int height, const MainUIPreviewStyle *style);
/* picture scaled down, never up, to fit within width x 360, keeping its
 * proportions, as covers are; NULL, freeing it, when it cannot be.
 * *reduced, when given, tells whether it was. */
SDL_Surface *mainui_preview_scale(SDL_Surface *picture, int width, bool *reduced);
/* image, a cover the cache holds, was scaled down from a larger picture. */
bool mainui_preview_reduced(const MainUIPreview *preview, const SDL_Surface *image);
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

/* image's visible bounds, its smallest rectangle holding every pixel with
 * alpha above 0 that is not its color key: MAINUI_VISIBLE_FOUND with them
 * in bounds, MAINUI_VISIBLE_NONE with bounds the whole image, or -1 when it
 * cannot be read. Without alpha or a key, the whole image at once. */
int mainui_preview_visible(SDL_Surface *image, SDL_Rect *bounds);

/* The rounded effect's parts, for other pictures drawn the same way (a
 * save's picture). The coverage, 0 to 255, of each pixel of a radius x
 * radius corner square, for mainui_preview_round_corners(), which multiplies
 * the alpha of the four corners of the part r of a 32-bit image with alpha
 * by it. The underlay for a picture of width x height with corners of
 * radius: style's padding larger each side, its color at its opacity, its
 * corners radius + padding; owned, or NULL. */
void mainui_preview_corner_coverage(uint8_t *mask, int radius);
void mainui_preview_round_corners(SDL_Surface *image, SDL_Rect r, int radius, const uint8_t *mask);
SDL_Surface *mainui_preview_underlay(int width, int height, int radius,
                                     const MainUIPreviewStyle *style);
#endif
