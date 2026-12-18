/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/preview.h"
#include "menus/console_view.h"
#include "platform/timing.h"
#include "ui/artwork.h"
#include "ui/carousel_worker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *json_string(const cJSON *object, const char *key)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(value) ? value->valuestring : "";
}

void mainui_preview_close(MainUIPreview *preview)
{
    int width = preview->width;
    if (preview->thread) {
        SDL_WaitThread(preview->thread, NULL);
    }
    if (preview->decoded) {
        SDL_FreeSurface(preview->decoded);
    }
    for (int i = 0; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (preview->cache[i].image) {
            SDL_FreeSurface(preview->cache[i].image);
        }
    }
    if (preview->effect.underlay) {
        SDL_FreeSurface(preview->effect.underlay);
    }
    if (preview->effect.rounded) {
        SDL_FreeSurface(preview->effect.rounded);
    }
    *preview = (MainUIPreview){0};
    preview->width = width;
}

static uint64_t mix(uint64_t hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < length; i++) {
        hash = (hash ^ bytes[i]) * 1099511628211u;
    }
    return hash;
}

/* The console of a saved game, kept for the last 6 looked up. */
static const MainUISource *saved_source(MainUIPreview *preview, const MainUICatalog *catalog,
                                        const char *rom, const char *launch)
{
    uint64_t hash = mix(14695981039346656037u, &catalog, sizeof catalog);
    hash = mix(hash, rom ? rom : "", rom ? strlen(rom) + 1 : 1);
    hash = mix(hash, launch ? launch : "", launch ? strlen(launch) + 1 : 1);
    int slot = 0;
    for (int i = 0; i < 6; i++) {
        if (preview->sources[i].used && preview->sources[i].hash == hash) {
            preview->sources[i].used = ++preview->clock;
            return preview->sources[i].found ? &preview->sources[i].source : NULL;
        }
        if (preview->sources[i].used < preview->sources[slot].used) {
            slot = i;
        }
    }
    preview->sources[slot].hash = hash;
    preview->sources[slot].used = ++preview->clock;
    preview->sources[slot].found =
        mainui_catalog_source(catalog, rom, launch, &preview->sources[slot].source);
    return preview->sources[slot].found ? &preview->sources[slot].source : NULL;
}

static bool image_path(MainUIPreview *preview, char out[MAINUI_PATH_MAX], MainUICatalog *catalog,
                       const MainUILibrary *library, int selected)
{
    if (!catalog || selected < 0) {
        return false;
    }
    const char *rom = NULL, *images = NULL, *saved = NULL;
    const char *root = catalog->sd;
    bool folder = false;
    if (library) {
        if (selected >= library->visible_count || mainui_library_is_folder(library, selected)) {
            return false;
        }
        const MainUILibraryItem *item = &library->items[library->visible[selected]];
        rom = item->rom;
        saved = json_string(item->json, "imgpath");
        /* An absolute saved PNG path needs no console. A relative one is in
         * its console's ROM folder, and without one the cover is looked for in
         * the console's image folder: the console found by the saved
         * launcher, as Game Info finds it. */
        bool absolute = saved && (strstr(saved, ".png") || strstr(saved, ".PNG")) &&
                        (saved[0] == '/' || saved[0] == '\\');
        if (!absolute) {
            const MainUISource *source = saved_source(preview, catalog, item->rom, item->launch);
            if (source) {
                images = source->images;
                root = source->rom_root;
            }
        }
    }
    else {
        if (!catalog->depth) {
            /* A console listed: its first picture to try, as the cache's
             * key, the theme's when it has a consoles folder (so another
             * theme's pictures are not reused), else the thumbs folder's. */
            const MainUIEntry *entry = mainui_catalog_entry(catalog, selected);
            return mainui_console_thumb(out, preview->theme_consoles, entry) ||
                   mainui_console_thumb(out, preview->thumbs, entry);
        }
        MainUIEntry *entry = mainui_catalog_entry(catalog, selected);
        if (!entry) {
            return false;
        }
        /* A folder, at any depth, shows <image folder>/<folder name>.png, as
         * a ROM shows its name's. Its cache row keeps stock's imgpath, the
         * folder's own path, so it is worked out here. */
        folder = entry->directory;
        rom = entry->path;
        saved = folder ? NULL : entry->artwork;
        /* Search results name their source console's artwork directory. */
        images =
            entry->images && *entry->images ? entry->images : catalog->pages[catalog->depth].images;
        root = catalog->pages[1].path;
    }
    if (saved && *saved && (strstr(saved, ".png") || strstr(saved, ".PNG"))) {
        return mainui_catalog_path(out, catalog->sd, root, saved);
    }
    if (!rom || !images || !*images) {
        return false;
    }
    /* Paths may arrive with either separator. Use the same normalized
     * path for the basename as for source-system matching above. */
    char normalized[MAINUI_PATH_MAX];
    if (!mainui_catalog_path(normalized, catalog->sd, catalog->sd, rom)) {
        return false;
    }
    const char *name = strrchr(normalized, '/');
    name = name ? name + 1 : normalized;
    char png[MAINUI_PATH_MAX];
    int size = snprintf(png, sizeof png, "%s", name);
    if (size < 0 || size >= (int)sizeof png - 4) {
        return false;
    }
    /* A ROM's name loses its extension; a folder's is kept whole. */
    char *dot = folder ? NULL : strrchr(png, '.');
    if (dot) {
        *dot = 0;
    }
    strcat(png, ".png");
    return mainui_catalog_path(out, catalog->sd, images, png);
}

SDL_Surface *mainui_preview_scale(SDL_Surface *image, int bound, bool *reduced)
{
    if (reduced) {
        *reduced = false;
    }
    if (!image) {
        return NULL;
    }
    /* Opaque cover art is drawn as a plain copy, not blended: it is drawn
     * again on every frame of a scrolling title. */
    if (image->w <= bound && image->h <= 360) {
        mainui_artwork_blend(image);
        return image;
    }
    if (reduced) {
        *reduced = true;
    }
    /* Normalize indexed artwork before stretching: a new paletted surface would
     * otherwise have an unrelated palette. Keep alpha for theme compositing. */
    SDL_Surface *normalized = mainui_artwork_software(image);
    SDL_FreeSurface(image);
    if (!normalized) {
        return NULL;
    }
    image = normalized;
    /* Downscale only, preserving aspect ratio. */
    int width = bound, height = (int)((int64_t)image->h * bound / image->w);
    if (height > 360) {
        height = 360;
        width = (int)((int64_t)image->w * 360 / image->h);
    }
    if (width < 1) {
        width = 1;
    }
    if (height < 1) {
        height = 1;
    }
    SDL_Surface *scaled = SDL_CreateRGBSurface(
        SDL_SWSURFACE, width, height, image->format->BitsPerPixel, image->format->Rmask,
        image->format->Gmask, image->format->Bmask, image->format->Amask);
    if (scaled && SDL_SoftStretch(image, NULL, scaled, NULL) == 0) {
        SDL_FreeSurface(image);
        mainui_artwork_blend(scaled);
        return scaled;
    }
    else if (scaled) {
        SDL_FreeSurface(scaled);
    }
    SDL_FreeSurface(image);
    return NULL;
}

/* The listed console cover follows the carousel's fallback order without
 * probing the SD card on every frame: its pictures in order, then the
 * theme icon. */
/* The cover loading, scaled for the pane; *reduced tells whether it was
 * scaled down. */
static SDL_Surface *preview_load(const MainUIPreview *preview, bool *reduced)
{
    int bound = preview->width ? preview->width : 250;
    if (!preview->loading_console) {
        return mainui_preview_scale(mainui_artwork_load(preview->loading), bound, reduced);
    }
    SDL_Surface *image = NULL;
    for (int i = 0; i < preview->loading_thumb_count && !image; i++) {
        image = mainui_artwork_load(preview->loading_thumbs[i]);
    }
    if (!image && *preview->loading_icon) {
        image = mainui_carousel_theme_icon(preview->loading_icon, preview->loading_fallback);
    }
    return mainui_preview_scale(image, bound, reduced);
}

/* Copy all path data before starting the worker: catalog rediscovery can
 * replace its entries while decoding is in progress. */
static void preview_sources(MainUIPreview *preview, MainUICatalog *catalog,
                            const MainUILibrary *library, int index)
{
    preview->loading_icon[0] = preview->loading_fallback[0] = 0;
    preview->loading_thumb_count = 0;
    bool thumbs = (preview->thumbs && *preview->thumbs) ||
                  (preview->theme_consoles && *preview->theme_consoles);
    preview->loading_console = catalog && !library && !catalog->depth && thumbs;
    if (!preview->loading_console) {
        return;
    }
    MainUIEntry *entry = mainui_catalog_entry(catalog, index);
    preview->loading_thumb_count = mainui_console_thumbs(
        preview->loading_thumbs, preview->theme_consoles, preview->thumbs, entry);
    if (entry && entry->icon) {
        snprintf(preview->loading_icon, sizeof preview->loading_icon, "%s", entry->icon);
        snprintf(preview->loading_fallback, sizeof preview->loading_fallback, "%s",
                 preview->theme_fallback ? preview->theme_fallback : "");
    }
}

static int decode_image(void *context)
{
    MainUIPreview *preview = context;
    /* The worker owns only this copied path and decoded surface. It never reads
     * catalog entries, which paging can invalidate, or touches the display.
     * Scaling uses software surfaces only, so it stays off the UI thread too. */
    preview->decoded = preview_load(preview, &preview->decoded_reduced);
    atomic_store_explicit(&preview->done, true, memory_order_release);
    SDL_Event event = {.type = SDL_USEREVENT};
    SDL_PushEvent(&event);
    return 0;
}

static bool cached_image(MainUIPreview *preview, const char *path, bool select)
{
    for (int i = 0; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (*path && !strcmp(preview->cache[i].key, path)) {
            preview->cache[i].used = ++preview->clock;
            if (select) {
                preview->image = preview->cache[i].image;
            }
            return true;
        }
    }
    return false;
}

/* Free slot's picture, letting go of what borrows it. */
static void drop_image(MainUIPreview *preview, int slot)
{
    if (!preview->cache[slot].image) {
        return;
    }
    if (preview->image == preview->cache[slot].image) {
        preview->image = NULL;
    }
    if (preview->effect.source == preview->cache[slot].image) {
        /* Its rounded copy goes with it: the address may come back. */
        SDL_FreeSurface(preview->effect.rounded);
        preview->effect.rounded = NULL;
        preview->effect.source = NULL;
    }
    SDL_FreeSurface(preview->cache[slot].image);
    preview->cache[slot].image = NULL;
}

_Static_assert(MAINUI_THUMBNAIL_CACHE_SIZE <= 32, "one bit of reduced a thumbnail");

static size_t image_bytes(const SDL_Surface *image)
{
    return image ? (size_t)image->pitch * (size_t)image->h : 0;
}

/* Takes ownership of an already scaled surface, or NULL for a failed read. */
static void cache_image(MainUIPreview *preview, const char *path, SDL_Surface *scaled, bool reduced)
{
    int slot = 0;
    for (int i = 1; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (preview->cache[i].used < preview->cache[slot].used) {
            slot = i;
        }
    }
    drop_image(preview, slot);
    snprintf(preview->cache[slot].key, sizeof preview->cache[slot].key, "%s", path);
    preview->cache[slot].image = scaled;
    preview->cache[slot].visible_state = MAINUI_VISIBLE_UNKNOWN;
    preview->reduced = reduced ? preview->reduced | (1u << slot) : preview->reduced & ~(1u << slot);
    preview->cache[slot].used = ++preview->clock;
    if (!preview->width) {
        return;
    }
    /* Wider covers: the least recently used others go while the pictures
     * take more than the budget; never the one just kept, or the one shown. */
    for (;;) {
        size_t total = 0;
        int oldest = -1;
        for (int i = 0; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
            total += image_bytes(preview->cache[i].image);
            if (i != slot && preview->cache[i].image && preview->cache[i].image != preview->image &&
                (oldest < 0 || preview->cache[i].used < preview->cache[oldest].used)) {
                oldest = i;
            }
        }
        if (total <= MAINUI_THUMBNAIL_BUDGET || oldest < 0) {
            return;
        }
        drop_image(preview, oldest);
        mainui_count_add("preview-budget-evictions", 1);
        preview->cache[oldest].key[0] = 0;
        preview->cache[oldest].used = 0;
        preview->cache[oldest].visible_state = MAINUI_VISIBLE_UNKNOWN;
    }
}

bool mainui_preview_reduced(const MainUIPreview *preview, const SDL_Surface *image)
{
    for (int i = 0; image && i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (preview->cache[i].image == image) {
            return preview->reduced >> i & 1u;
        }
    }
    return false;
}

/* Wait for the current decode until the deadline; forever ignores it. */
static bool await_decode(MainUIPreview *preview, Uint32 deadline, bool forever)
{
    while (!atomic_load_explicit(&preview->done, memory_order_acquire)) {
        if (!forever && (Sint32)(SDL_GetTicks() - deadline) >= 0) {
            return false;
        }
        SDL_Delay(1);
    }
    return true;
}

/* Join a finished decode and select it if it is the current key. */
static void reap_decode(MainUIPreview *preview, const char *path)
{
    SDL_WaitThread(preview->thread, NULL);
    preview->thread = NULL;
    cache_image(preview, preview->loading, preview->decoded, preview->decoded_reduced);
    preview->decoded = NULL;
    if (*path && cached_image(preview, path, true)) {
        preview->pending = false;
    }
}

/* A neighbour's picture to read ahead, which is optional. Round an end only
 * a row read already: the other end of a long cached list is another window,
 * read on the UI thread, and the selected row's again on the next frame.
 * With an error kept for the list, only rows read already either, so it
 * stays. One whose window fails to read leaves no error for the list, so A
 * still launches the selected game; visiting that page reports it, and
 * recovers, as before. Its path goes into loading, as no decode runs. Not
 * inlined, to keep the caller's frame small. */
static __attribute__((noinline)) bool neighbor_path(MainUIPreview *preview, MainUICatalog *catalog,
                                                    const MainUILibrary *library, int index,
                                                    bool wrapped)
{
    if (!catalog) {
        return false;
    }
    bool clean = !*catalog->error;
    if (!library && (wrapped || !clean) && !mainui_catalog_entry_loaded(catalog, index)) {
        return false;
    }
    preview->loading[0] = 0;
    bool found = image_path(preview, preview->loading, catalog, library, index);
    if (clean) {
        catalog->error[0] = 0;
    }
    return found;
}

void mainui_preview_settle(MainUIPreview *preview)
{
    if (preview->thread && atomic_load_explicit(&preview->done, memory_order_acquire)) {
        reap_decode(preview, "");
    }
    if (!preview->thread && preview->pending) {
        preview->pending = false;
        preview->image = NULL;
        preview->key[0] = 0;
    }
}

void mainui_preview_request(MainUIPreview *preview, MainUICatalog *catalog,
                            const MainUILibrary *library, int selected, bool synchronous)
{
    mainui_preview_request_within(preview, catalog, library, selected,
                                  synchronous ? MAINUI_PREVIEW_WAIT_FOREVER : 0);
}

void mainui_preview_request_within(MainUIPreview *preview, MainUICatalog *catalog,
                                   const MainUILibrary *library, int selected, Uint32 wait_ms)
{
    bool synchronous = wait_ms == MAINUI_PREVIEW_WAIT_FOREVER;
    Uint32 deadline = SDL_GetTicks() + wait_ms;
    char path[MAINUI_PATH_MAX] = "";
    image_path(preview, path, catalog, library, selected);
    const char *directory = catalog ? catalog->pages[catalog->depth].path : "";
    int folder = library ? library->current : -1;
    if (strcmp(path, preview->key) || selected != preview->prefetch_selected ||
        catalog != preview->prefetch_catalog || library != preview->prefetch_library ||
        folder != preview->prefetch_folder || strcmp(directory, preview->prefetch_directory)) {
        preview->prefetch_next = 0;
        preview->prefetch_selected = selected;
        preview->prefetch_catalog = catalog;
        preview->prefetch_library = library;
        preview->prefetch_folder = folder;
        snprintf(preview->prefetch_directory, sizeof preview->prefetch_directory, "%s", directory);
    }
    if (strcmp(path, preview->key)) {
        preview->image = NULL;
        snprintf(preview->key, sizeof preview->key, "%s", path);
        preview->changed_at = SDL_GetTicks();
        preview->pending = *path && !cached_image(preview, path, true);
    }
    /* A bounded wait covers both an in-flight decode (often a neighbor) and the
     * selected decode it starts; past the deadline both finish asynchronously. */
    if (preview->thread && (atomic_load_explicit(&preview->done, memory_order_acquire) ||
                            (wait_ms && await_decode(preview, deadline, synchronous)))) {
        reap_decode(preview, path);
    }
    if (!preview->thread && preview->pending) {
        if (synchronous) {
            snprintf(preview->loading, sizeof preview->loading, "%s", path);
            preview_sources(preview, catalog, library, selected);
            bool reduced = false;
            SDL_Surface *loaded = preview_load(preview, &reduced);
            cache_image(preview, path, loaded, reduced);
            cached_image(preview, path, true);
            preview->pending = false;
        }
        else {
            snprintf(preview->loading, sizeof preview->loading, "%s", path);
            preview_sources(preview, catalog, library, selected);
            /* The flag is reused across decodes, so store, not initialize:
             * atomic_init on a live object is not an atomic operation. */
            atomic_store(&preview->done, false);
            preview->thread = SDL_CreateThread(decode_image, preview);
            if (!preview->thread) {
                preview->pending = false;
            }
            else if (wait_ms && await_decode(preview, deadline, false)) {
                reap_decode(preview, path);
            }
        }
    }
    /* One decoder at a time: a changed selection takes priority over all queued
     * neighbors. Resolve paths on the UI thread; the worker never touches the
     * catalog or library. Do not prefetch in deterministic snapshot mode. */
    /* -1 is the ".." row of a ROM subfolder: prefetch the games below it too. */
    if (!synchronous && !preview->thread && !preview->pending && selected >= -1) {
        static const int offsets[] = {1, 2, -1, -2};
        int total = library   ? library->visible_count
                    : catalog ? catalog->pages[catalog->depth].count
                              : 0;
        /* Up and Down wrap round a list's ends, so its neighbours do too:
         * past the last row the first ones, above the first the last. Rows
         * count a ROM subfolder's "..", index -1, which has no picture. */
        int parent = !library && catalog && catalog->depth > 1;
        int rows = total + parent;
        while (preview->prefetch_next < 4) {
            int64_t index = (int64_t)selected + offsets[preview->prefetch_next++];
            bool wrapped = index < -parent || index >= total;
            if (rows > 0) {
                index = ((index + parent) % rows + rows) % rows - parent;
            }
            /* Its path straight into loading, free with no decode running. */
            if (index < 0 || index >= total ||
                !neighbor_path(preview, catalog, library, (int)index, wrapped) ||
                cached_image(preview, preview->loading, false)) {
                continue;
            }
            preview_sources(preview, catalog, library, (int)index);
            atomic_store(&preview->done, false);
            preview->thread = SDL_CreateThread(decode_image, preview);
            break;
        }
    }
}

void mainui_preview_update(MainUIPreview *preview, MainUICatalog *catalog,
                           const MainUILibrary *library, int selected)
{
    mainui_preview_request(preview, catalog, library, selected, true);
}

int mainui_preview_edge(const MainUITheme *theme)
{
    if (theme->preview_width) {
        return 640 - theme->preview_width;
    }
    return 640 - (theme->preview_background ? theme->preview_background->w : 250);
}

void mainui_preview_clip_pane(SDL_Surface *screen, const SDL_Rect *clip, int edge, int top,
                              int height)
{
    edge = edge < 0 ? 0 : edge > 640 ? 640 : edge;
    int left = clip->x > edge ? clip->x : edge;
    int up = clip->y > top ? clip->y : top;
    int right = clip->x + clip->w < 640 ? clip->x + clip->w : 640;
    int bottom = clip->y + clip->h < top + height ? clip->y + clip->h : top + height;
    SDL_Rect pane = {(Sint16)left, (Sint16)up, (Uint16)(right > left ? right - left : 0),
                     (Uint16)(bottom > up ? bottom - up : 0)};
    SDL_SetClipRect(screen, &pane);
}

int mainui_preview_span(const MainUITheme *theme)
{
    return theme->preview_width ? theme->preview_width : 250;
}

int mainui_preview_top(int height, const MainUIPreviewStyle *style)
{
    int room = 360 - height;
    if (!style || style->valign == MAINUI_VALIGN_CENTER) {
        return 60 + room / 2;
    }
    room = room < 0 ? 0 : room;
    int inset = style->rounded && style->opacity > 0 ? style->padding : 0;
    inset = inset < room ? inset : room;
    return style->valign == MAINUI_VALIGN_TOP ? 60 + inset : 420 - height - inset;
}

void mainui_preview_draw(MainUIPreview *preview, const MainUITheme *theme, SDL_Surface *screen)
{
    mainui_preview_draw_image(preview, theme, screen, NULL, NULL);
}

/* Coverage, 0 to 255, of each pixel of a radius x radius corner square
 * whose rounded corner is at [0]: 4x4 samples per pixel against a circle of
 * radius centred at (radius, radius). */
void mainui_preview_corner_coverage(uint8_t *mask, int radius)
{
    for (int y = 0; y < radius; y++) {
        for (int x = 0; x < radius; x++) {
            int inside = 0;
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++) {
                    float dx = (float)radius - ((float)x + ((float)sx + 0.5f) / 4.0f);
                    float dy = (float)radius - ((float)y + ((float)sy + 0.5f) / 4.0f);
                    inside += dx * dx + dy * dy <= (float)(radius * radius);
                }
            }
            mask[y * radius + x] = (uint8_t)(inside * 255 / 16);
        }
    }
}

/* Multiply the alpha of the four radius-sized corners of the part r of image
 * by mask. image is 32-bit with an alpha channel. */
void mainui_preview_round_corners(SDL_Surface *image, SDL_Rect r, int radius, const uint8_t *mask)
{
    if (SDL_MUSTLOCK(image) && SDL_LockSurface(image)) {
        return;
    }
    const SDL_PixelFormat *format = image->format;
    int left = r.x, top = r.y, right = r.x + r.w - 1, bottom = r.y + r.h - 1;
    for (int y = 0; y < radius; y++) {
        for (int x = 0; x < radius; x++) {
            int corners[4][2] = {{left + x, top + y},
                                 {right - x, top + y},
                                 {left + x, bottom - y},
                                 {right - x, bottom - y}};
            for (int c = 0; c < 4; c++) {
                Uint32 *pixel = (Uint32 *)((Uint8 *)image->pixels + corners[c][1] * image->pitch) +
                                corners[c][0];
                Uint32 alpha = (*pixel & format->Amask) >> format->Ashift;
                alpha = alpha * mask[y * radius + x] / 255;
                *pixel = (*pixel & ~format->Amask) | (alpha << format->Ashift);
            }
        }
    }
    if (SDL_MUSTLOCK(image)) {
        SDL_UnlockSurface(image);
    }
}

/* The underlay for a picture of width x height with corners of radius:
 * padding px larger each side, its corners radius + padding. */
SDL_Surface *mainui_preview_underlay(int width, int height, int radius,
                                     const MainUIPreviewStyle *style)
{
    int outer = radius + style->padding;
    int w = width + 2 * style->padding, h = height + 2 * style->padding;
    outer = outer > w / 2 ? w / 2 : outer > h / 2 ? h / 2 : outer;
    SDL_Surface *underlay = SDL_CreateRGBSurface(SDL_SWSURFACE, w, h, 32, 0x00ff0000, 0x0000ff00,
                                                 0x000000ff, 0xff000000);
    uint8_t *mask = outer > 0 ? malloc((size_t)outer * (size_t)outer) : NULL;
    if (!underlay || (outer > 0 && !mask)) {
        if (underlay) {
            SDL_FreeSurface(underlay);
        }
        free(mask);
        return NULL;
    }
    Uint32 alpha = (Uint32)(style->opacity * 255 + 50) / 100;
    SDL_FillRect(
        underlay, NULL,
        SDL_MapRGBA(underlay->format, style->red, style->green, style->blue, (Uint8)alpha));
    if (mask) {
        mainui_preview_corner_coverage(mask, outer);
        mainui_preview_round_corners(underlay, (SDL_Rect){0, 0, (Uint16)w, (Uint16)h}, outer, mask);
        free(mask);
    }
    SDL_SetAlpha(underlay, SDL_SRCALPHA, SDL_ALPHA_OPAQUE);
    return underlay;
}

/* The key the cover is cached under, or "". */
static const char *cover_key(const MainUIPreview *preview, const SDL_Surface *image)
{
    for (int i = 0; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (preview->cache[i].image == image) {
            return preview->cache[i].key;
        }
    }
    return "";
}

/* The bounds of image's pixels that are not fully transparent, read as
 * they are: alpha above 0, and not the color key. -1 when the pixels
 * cannot be read, else MAINUI_VISIBLE_NONE or _FOUND, with *bounds. */
/* The pixel at x in row, of bytes 1 to 4, as SDL keeps it. */
static inline __attribute__((always_inline)) Uint32 pixel_at(const Uint8 *row, int x, int bytes)
{
    const Uint8 *at = row + x * bytes;
    if (bytes == 4) {
        return *(const Uint32 *)at;
    }
    if (bytes == 2) {
        return *(const Uint16 *)at;
    }
    if (bytes == 1) {
        return *at;
    }
    return SDL_BYTEORDER == SDL_BIG_ENDIAN ? (Uint32)(at[2] | at[1] << 8 | at[0] << 16)
                                           : (Uint32)(at[0] | at[1] << 8 | at[2] << 16);
}

/* Visible: alpha above 0 when there is alpha, and not the color key. */
static inline __attribute__((always_inline)) bool seen(Uint32 pixel, Uint32 alpha, bool keyed,
                                                       Uint32 key)
{
    return !(keyed && pixel == key) && (!alpha || (pixel & alpha));
}

/* The edges, each found by stopping at it: the first and last rows with a
 * visible pixel, then in the rows between, only the pixels left of the
 * leftmost and right of the rightmost so far. Inlined with bytes 4, the
 * usual case, and once more for any other. */
static inline __attribute__((always_inline)) int scan_edges(const SDL_Surface *image, int bytes,
                                                            Uint32 alpha, bool keyed, Uint32 key,
                                                            SDL_Rect *bounds)
{
    const Uint8 *pixels = image->pixels;
    int w = image->w, h = image->h, top = 0, bottom = h - 1, left = w, right = -1;
    for (bool found = false; top < h && !found; top += !found) {
        const Uint8 *row = pixels + top * image->pitch;
        for (int x = 0; x < w && !found; x++) {
            found = seen(pixel_at(row, x, bytes), alpha, keyed, key);
        }
    }
    if (top == h) {
        return MAINUI_VISIBLE_NONE;
    }
    for (bool found = false; bottom > top && !found; bottom -= !found) {
        const Uint8 *row = pixels + bottom * image->pitch;
        for (int x = 0; x < w && !found; x++) {
            found = seen(pixel_at(row, x, bytes), alpha, keyed, key);
        }
    }
    for (int y = top; y <= bottom && (left > 0 || right < w - 1); y++) {
        const Uint8 *row = pixels + y * image->pitch;
        for (int x = 0; x < left; x++) {
            if (seen(pixel_at(row, x, bytes), alpha, keyed, key)) {
                left = x;
                break;
            }
        }
        for (int x = w - 1; x > right && x >= left; x--) {
            if (seen(pixel_at(row, x, bytes), alpha, keyed, key)) {
                right = x;
                break;
            }
        }
    }
    *bounds = (SDL_Rect){(Sint16)left, (Sint16)top, (Uint16)(right - left + 1),
                         (Uint16)(bottom - top + 1)};
    return MAINUI_VISIBLE_FOUND;
}

int mainui_preview_visible(SDL_Surface *image, SDL_Rect *bounds)
{
    const SDL_PixelFormat *format = image->format;
    bool keyed = image->flags & SDL_SRCCOLORKEY;
    *bounds = (SDL_Rect){0, 0, (Uint16)image->w, (Uint16)image->h};
    if (!format->Amask && !keyed) {
        return image->w && image->h ? MAINUI_VISIBLE_FOUND : MAINUI_VISIBLE_NONE;
    }
    int bytes = format->BytesPerPixel;
    if (bytes < 1 || bytes > 4 || (SDL_MUSTLOCK(image) && SDL_LockSurface(image))) {
        return -1;
    }
    int state = !image->w || !image->h ? MAINUI_VISIBLE_NONE
                : bytes == 4
                    ? scan_edges(image, 4, format->Amask, keyed, format->colorkey, bounds)
                    : scan_edges(image, bytes, format->Amask, keyed, format->colorkey, bounds);
    if (SDL_MUSTLOCK(image)) {
        SDL_UnlockSurface(image);
    }
    if (state == MAINUI_VISIBLE_NONE) {
        *bounds = (SDL_Rect){0, 0, (Uint16)image->w, (Uint16)image->h};
    }
    return state;
}

/* image's visible bounds, scanned once for a cached cover and kept with it.
 * Not inlined: draw_rounded()'s callers are large. */
static __attribute__((noinline)) int visible_bounds(MainUIPreview *preview, SDL_Surface *image,
                                                    SDL_Rect *bounds)
{
    for (int i = 0; i < MAINUI_THUMBNAIL_CACHE_SIZE; ++i) {
        if (preview->cache[i].image != image) {
            continue;
        }
        Sint16 *kept = preview->cache[i].visible;
        if (preview->cache[i].visible_state == MAINUI_VISIBLE_UNKNOWN) {
            int state = mainui_preview_visible(image, bounds);
            if (state < 0) {
                return state;
            }
            preview->cache[i].visible_state = (uint8_t)state;
            kept[0] = bounds->x, kept[1] = bounds->y;
            kept[2] = (Sint16)bounds->w, kept[3] = (Sint16)bounds->h;
            mainui_count_add("preview-visible-scans", 1);
        }
        *bounds = (SDL_Rect){kept[0], kept[1], (Uint16)kept[2], (Uint16)kept[3]};
        return preview->cache[i].visible_state;
    }
    return mainui_preview_visible(image, bounds);
}

/* The rounded style: false when it could not be prepared, to draw classic.
 * A cover's corners and underlay follow its visible pixels' bounds, so a
 * transparent margin gets neither; a video's frame is all visible. */
static bool draw_rounded(MainUIPreview *preview, const MainUITheme *theme, SDL_Surface *screen,
                         SDL_Surface *image, bool video, SDL_Rect place,
                         const MainUIPreviewStyle *style)
{
    SDL_Rect seen = {0, 0, (Uint16)image->w, (Uint16)image->h};
    if (!video) {
        int state = visible_bounds(preview, image, &seen);
        if (state < 0) {
            return false;
        }
        if (state == MAINUI_VISIBLE_NONE) {
            SDL_BlitSurface(image, NULL, screen, &place);
            return true;
        }
    }
    int shortest = seen.w < seen.h ? seen.w : seen.h;
    int radius = video ? 0 : style->radius < shortest / 2 ? style->radius : shortest / 2;
    SDL_Surface *picture = image;
    if (radius > 0) {
        const char *key = cover_key(preview, image);
        if (!preview->effect.rounded || preview->effect.source != image ||
            preview->effect.rounded_radius != radius || strcmp(preview->effect.source_key, key)) {
            if (preview->effect.corner_radius != radius) {
                mainui_preview_corner_coverage(preview->effect.corner, radius);
                preview->effect.corner_radius = radius;
            }
            if (preview->effect.rounded) {
                SDL_FreeSurface(preview->effect.rounded);
            }
            preview->effect.rounded = mainui_artwork_software(image);
            preview->effect.source = image;
            preview->effect.rounded_radius = radius;
            snprintf(preview->effect.source_key, sizeof preview->effect.source_key, "%s", key);
            if (!preview->effect.rounded) {
                preview->effect.source = NULL;
                return false;
            }
            mainui_preview_round_corners(preview->effect.rounded, seen, radius,
                                         preview->effect.corner);
            mainui_artwork_blend(preview->effect.rounded);
        }
        picture = preview->effect.rounded;
    }
    if (style->opacity > 0) {
        if (!preview->effect.underlay || preview->effect.width != seen.w ||
            preview->effect.height != seen.h || preview->effect.radius != radius ||
            memcmp(&preview->effect.style, style, sizeof *style)) {
            if (preview->effect.underlay) {
                SDL_FreeSurface(preview->effect.underlay);
            }
            preview->effect.underlay = mainui_preview_underlay(seen.w, seen.h, radius, style);
            preview->effect.width = seen.w;
            preview->effect.height = seen.h;
            preview->effect.radius = radius;
            preview->effect.style = *style;
            if (!preview->effect.underlay) {
                return false;
            }
        }
        /* Within the preview pane and whatever is being redrawn now. */
        SDL_Rect clip, pane = {(Sint16)mainui_preview_edge(theme), 60, 0, 360};
        pane.x = pane.x < 0 ? 0 : pane.x;
        pane.w = (Uint16)(640 - pane.x);
        SDL_GetClipRect(screen, &clip);
        int left = clip.x > pane.x ? clip.x : pane.x;
        int top = clip.y > pane.y ? clip.y : pane.y;
        int right = clip.x + clip.w < pane.x + pane.w ? clip.x + clip.w : pane.x + pane.w;
        int bottom = clip.y + clip.h < pane.y + pane.h ? clip.y + clip.h : pane.y + pane.h;
        if (right > left && bottom > top) {
            SDL_Rect inner = {(Sint16)left, (Sint16)top, (Uint16)(right - left),
                              (Uint16)(bottom - top)};
            SDL_Rect at = {(Sint16)(place.x + seen.x - style->padding),
                           (Sint16)(place.y + seen.y - style->padding), 0, 0};
            SDL_SetClipRect(screen, &inner);
            SDL_BlitSurface(preview->effect.underlay, NULL, screen, &at);
            SDL_SetClipRect(screen, &clip);
        }
    }
    SDL_BlitSurface(picture, NULL, screen, &place);
    return true;
}

void mainui_preview_draw_image(MainUIPreview *preview, const MainUITheme *theme,
                               SDL_Surface *screen, SDL_Surface *image,
                               const MainUIPreviewStyle *style)
{
    bool video = image != NULL;
    image = image ? image : preview->image;
    if (!image) {
        return;
    }
    /* Stock 0x31698 overlays the theme background after the list. At 0x31794
     * the cover is centered in a 250x360 area starting at that background's
     * edge. With preview.json's "width", the background, at its own size
     * against the right edge as always, is cut to the pane, and the cover is
     * centred in the pane. "valign" moves the cover alone, up or down. */
    int edge = mainui_preview_edge(theme);
    if (theme->preview_background) {
        SDL_Rect background = {(Sint16)(640 - theme->preview_background->w), 60, 0, 0};
        SDL_Rect clip;
        SDL_GetClipRect(screen, &clip);
        if (theme->preview_width) {
            mainui_preview_clip_pane(screen, &clip, edge, 60, 360);
        }
        SDL_BlitSurface(theme->preview_background, NULL, screen, &background);
        SDL_SetClipRect(screen, &clip);
    }
    SDL_Rect destination = {(Sint16)(edge + (mainui_preview_span(theme) - image->w) / 2),
                            (Sint16)mainui_preview_top(image->h, style), 0, 0};
    if (style && style->rounded &&
        draw_rounded(preview, theme, screen, image, video, destination, style)) {
        return;
    }
    SDL_BlitSurface(image, NULL, screen, &destination);
}
