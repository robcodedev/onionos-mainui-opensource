/* SPDX-License-Identifier: GPL-3.0-only */
/* A console list's row pictures ("list": {"row_icon": "console"}): the
 * theme's and the thumbs folder's small pictures as they are, on the
 * carousel's worker or at once for snapshots, kept by console and not by
 * row. */
#include "catalog/catalog.h"
#include "core/core.h"
#include "menus/console_view.h"
#include "support.h"
#include "ui/menu_view.h"
#include "ui/theme.h"
#include <SDL/SDL_ttf.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    CONSOLES = 40
};

static char work[4096];
static char configs[CONSOLES][4096];
static char thumbs[4096];
static const char *thumbs_folder = thumbs;
static MainUIEntry entries[CONSOLES], renamed[CONSOLES];

static void folder(const char *name)
{
    char path[4096];
    TEST_PATH(path, "%s/%s", work, name);
    assert(!mkdir(path, 0755) || errno == EEXIST);
}

/* A solid picture; BMP content under any name, as artwork is read by
 * content. */
static void picture(const char *name, int width, int height, Uint32 colour)
{
    char path[4096];
    TEST_PATH(path, "%s/%s", work, name);
    SDL_Surface *image =
        SDL_CreateRGBSurface(SDL_SWSURFACE, width, height, 32, 0xff0000, 0xff00, 0xff, 0);
    assert(image && !SDL_FillRect(image, NULL, colour) && !SDL_SaveBMP(image, path));
    SDL_FreeSurface(image);
}

static void garbage(const char *name)
{
    char path[4096];
    TEST_PATH(path, "%s/%s", work, name);
    FILE *file = fopen(path, "w");
    assert(file && fputs("not a picture", file) >= 0 && !fclose(file));
}

static void removed(const char *name)
{
    char path[4096];
    TEST_PATH(path, "%s/%s", work, name);
    assert(!unlink(path) || errno == ENOENT);
}

static Uint32 middle(SDL_Surface *image)
{
    assert(image && !SDL_LockSurface(image));
    Uint8 *pixel = (Uint8 *)image->pixels + image->h / 2 * image->pitch +
                   image->w / 2 * image->format->BytesPerPixel;
    Uint32 value = 0;
    memcpy(&value, pixel, image->format->BytesPerPixel > 4 ? 4 : image->format->BytesPerPixel);
    SDL_UnlockSurface(image);
    Uint8 r, g, b;
    SDL_GetRGB(value, image->format, &r, &g, &b);
    return (Uint32)r << 16 | (Uint32)g << 8 | b;
}

static void shows(const MainUIMenuView *view, int row, Uint32 colour, int width, int height)
{
    SDL_Surface *image = mainui_menu_miniature(view, row);
    if (!image || middle(image) != colour || image->w != width || image->h != height) {
        fprintf(stderr, "row %d: %06x %dx%d, not %06x %dx%d\n", row, image ? middle(image) : 0,
                image ? image->w : 0, image ? image->h : 0, colour, width, height);
        abort();
    }
}

static int pictures(const MainUIMenuView *view)
{
    int count = 0;
    for (int i = 0; view->miniatures && i < MAINUI_MINIATURES; i++) {
        count += view->miniatures->cache[i].picture != NULL;
    }
    return count;
}

/* Finish the worker's job and hand it over, as MainUI's loop does. */
static bool served(MainUIMenuView *view)
{
    for (int i = 0; i < 5000 && !atomic_load(&view->carousel_worker.done); i++) {
        SDL_Delay(1);
    }
    bool handled = false;
    bool visible = mainui_menu_carousel_service(view, NULL, NULL, NULL, &handled);
    assert(handled);
    return visible;
}

enum {
    RED = 0xdc2828,
    GREEN = 0x28c828,
    BLUE = 0x2828dc,
    YELLOW = 0xdcc81e,
    WHITE = 0xf0f0f0,
    GREY = 0x808080
};

static void prepare(MainUIMenuView *view, MainUICatalog *catalog, int start, int selected, int rows,
                    bool synchronous)
{
    MainUIViewport page = {
        .total = CONSOLES, .start = start, .end = start + rows - 1, .selected = selected};
    mainui_menu_miniatures_prepare(view, catalog, &page, thumbs_folder, rows, synchronous);
}

/* The catalog row the worker reads now. */
static int reading(const MainUIMenuView *view)
{
    char name[64];
    const char *path = view->carousel_worker.job.thumbs[0];
    const char *slash = strrchr(path, '/');
    assert(view->carousel_worker.thread && view->carousel_worker.job.miniature && slash);
    for (int i = 0; i < CONSOLES; i++) {
        snprintf(name, sizeof name, "/c%d.png", i);
        if (!strcmp(slash, name)) {
            return i;
        }
    }
    abort();
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: fixture-console_pictures <onion-builtin-theme-dir> <work-dir>\n");
        return 2;
    }
    TEST_PATH(work, "%s", argv[2]);
    assert(SDL_Init(0) == 0 && TTF_Init() == 0);
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    static MainUITheme theme;
    assert(mainui_theme_open(&theme, argv[1], argv[1], &config));
    folder("consoles");
    folder("consoles/small");
    folder("thumbs");
    TEST_PATH(theme.consoles, "%s/consoles", work);
    TEST_PATH(thumbs, "%s/thumbs", work);
    for (int i = 0; i < CONSOLES; i++) {
        TEST_PATH(configs[i], "%s/Emu/C%d/config.json", work, i);
        entries[i] = (MainUIEntry){.label = "Console", .config = configs[i]};
        char name[64];
        snprintf(name, sizeof name, "consoles/small/c%d.png", i);
        if (i >= 6) {
            picture(name, 48, 48, GREY);
        }
    }
    /* C0 and C1 as they are, whatever their size: never scaled. C2 has
     * none, C3 a broken one; C4 only the large carousel pictures and a
     * thumbs one, which a row never reads; C5 one too large to open. */
    picture("consoles/small/c0.png", 40, 30, RED);
    picture("consoles/small/c1.png", 30, 80, GREEN);
    garbage("consoles/small/c3.png");
    picture("consoles/c4.png", 120, 90, YELLOW);
    picture("thumbs/c4.png", 120, 90, YELLOW);
    picture("consoles/small/c5.png", 2100, 10, RED);
    MainUICatalog *catalog = calloc(1, sizeof *catalog);
    assert(catalog);
    catalog->pages[0].entries = entries;
    catalog->pages[0].count = catalog->pages[0].loaded = CONSOLES;
    snprintf(catalog->pages[0].title, sizeof catalog->pages[0].title, "Games");
    static MainUIMenuView view;

    /* Snapshots: the page at once, without the worker. */
    mainui_menu_view_open(&view, &theme);
    view.carousel_worker.refuse = true;
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, RED, 40, 30);
    shows(&view, 1, GREEN, 30, 80);
    for (int row = 2; row < 7; row++) {
        assert(!mainui_menu_miniature(&view, row)); /* the folder icon; 6: past the rows */
    }
    assert(pictures(&view) == 2 && !mainui_menu_miniatures_waiting(&view, SDL_GetTicks()));
    mainui_menu_view_close(&view);

    /* With a console's games open above them (read ahead for the way
     * back): still the consoles' pictures, from the console page itself. */
    static MainUIEntry games[3];
    static char game_configs[3][4096];
    for (int i = 0; i < 3; i++) {
        TEST_PATH(game_configs[i], "%s/Emu/C%d/config.json", work, 5 - i);
        games[i] = (MainUIEntry){.label = "Game", .config = game_configs[i]};
    }
    catalog->pages[1].entries = games;
    catalog->pages[1].count = catalog->pages[1].loaded = 3;
    catalog->depth = 1;
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, RED, 40, 30);
    shows(&view, 1, GREEN, 30, 80);
    assert(!mainui_menu_miniature(&view, 5));
    mainui_menu_view_close(&view);
    catalog->depth = 0;
    catalog->pages[1] = (MainUICatalogPage){0};

    /* The theme's small _default.png for those without their own. */
    picture("consoles/small/_default.png", 20, 20, BLUE);
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, RED, 40, 30);
    for (int row = 2; row < 6; row++) {
        shows(&view, row, BLUE, 20, 20);
    }
    mainui_menu_view_close(&view);
    removed("consoles/small/_default.png");

    /* The thumbs folder's small pictures, in the carousel's order: the
     * theme's own, the thumbs folder's own, the theme's _default.png, the
     * thumbs folder's. Its large ones (thumbs/c4.png) are never read. */
    folder("thumbs/small");
    picture("thumbs/small/c0.png", 10, 10, BLUE);
    picture("thumbs/small/c2.png", 16, 16, YELLOW);
    picture("consoles/small/_default.png", 20, 20, WHITE);
    picture("thumbs/small/_default.png", 22, 22, BLUE);
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, RED, 40, 30);
    shows(&view, 2, YELLOW, 16, 16);
    shows(&view, 3, WHITE, 20, 20);
    shows(&view, 4, WHITE, 20, 20);
    mainui_menu_view_close(&view);
    removed("consoles/small/_default.png");
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 4, BLUE, 22, 22);
    mainui_menu_view_close(&view);
    /* No thumbs folder: the theme's alone. */
    thumbs_folder = "";
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, RED, 40, 30);
    assert(!mainui_menu_miniature(&view, 2) && !mainui_menu_miniature(&view, 4));
    mainui_menu_view_close(&view);
    /* A theme without a consoles folder (RedOnion's, with its pictures in
     * thumbs): the thumbs folder's alone; with neither, nothing is read. */
    char consoles[sizeof theme.consoles];
    memcpy(consoles, theme.consoles, sizeof consoles);
    theme.consoles[0] = 0;
    thumbs_folder = thumbs;
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, true);
    shows(&view, 0, BLUE, 10, 10);
    shows(&view, 2, YELLOW, 16, 16);
    shows(&view, 4, BLUE, 22, 22);
    mainui_menu_view_close(&view);
    thumbs_folder = "";
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 0, 0, 6, false);
    assert(!view.carousel_worker.thread && !mainui_menu_miniature(&view, 0));
    mainui_menu_view_close(&view);
    memcpy(theme.consoles, consoles, sizeof consoles);
    thumbs_folder = thumbs;
    for (int i = 0; i < 4; i++) {
        static const char *const made[] = {"thumbs/small/c0.png", "thumbs/small/c2.png",
                                           "thumbs/small/_default.png",
                                           "consoles/small/_default.png"};
        removed(made[i]);
    }

    /* No thread: the folder icons stay, and nothing is tried again. */
    mainui_menu_view_open(&view, &theme);
    view.carousel_worker.refuse = true;
    for (int i = 0; i < 2; i++) {
        prepare(&view, catalog, 0, 0, 6, false);
        assert(!view.carousel_worker.thread && !pictures(&view) &&
               !mainui_menu_miniature(&view, 0));
    }
    assert(!mainui_menu_miniatures_waiting(&view, SDL_GetTicks()));
    mainui_menu_view_close(&view);

    /* The worker: the selected row first, the others outward from it, then
     * past the page, above and below, while the page and those fit in the
     * cache; one at a time. The page waits to be drawn until all of its
     * pictures are in, or for at most MAINUI_MINIATURE_WAIT_MS. */
    mainui_menu_view_open(&view, &theme);
    prepare(&view, catalog, 10, 12, 6, false);
    Uint32 asked = view.miniatures->asked_at;
    assert(mainui_menu_miniatures_waiting(&view, asked));
    assert(!mainui_menu_miniatures_waiting(&view, asked + MAINUI_MINIATURE_WAIT_MS));
    assert(mainui_menu_miniatures_pending(&view));
    assert(mainui_menu_miniatures_due(&view) == asked + MAINUI_MINIATURE_WAIT_MS);
    static const int order[] = {12, 13, 11, 14, 10, 15, 16, 9, 17, 8, 18, 7, 19, 6, 20};
    for (size_t i = 0; i < sizeof order / sizeof *order; i++) {
        if (i) {
            prepare(&view, catalog, 10, 12, 6, false);
        }
        assert(reading(&view) == order[i]);
        bool visible = served(&view);
        assert(visible == (order[i] >= 10 && order[i] < 16));
        assert(mainui_menu_miniatures_waiting(&view, asked) == (i < 5));
        assert(mainui_menu_miniatures_pending(&view) == (i < 5));
    }
    shows(&view, 2, GREY, 48, 48);
    /* All read: 6 on the page and the other 34 around it, round the ends,
     * all forty within the 64 kept; C2 to C5 have none. */
    for (int i = 0; i < 40; i++) {
        prepare(&view, catalog, 10, 12, 6, false);
        if (!view.carousel_worker.thread) {
            break;
        }
        served(&view);
    }
    assert(!view.carousel_worker.thread && view.miniatures->settled);
    int tried = 0;
    for (int i = 0; i < MAINUI_MINIATURES; i++) {
        tried += view.miniatures->cache[i].attempted;
    }
    assert(tried == CONSOLES && pictures(&view) == tried - 4);
    assert(mainui_menu_view_bytes(&view) <= (size_t)MAINUI_MINIATURES * 48 * 48 * 4);

    /* On the last page, past it is the top of the list, as Down wraps there:
     * read ahead below round the end, 0, 1, ..., and above, 33, 32, ..., in
     * turn, so the first page is read before wrapping to it. */
    mainui_menu_view_close(&view);
    mainui_menu_view_open(&view, &theme);
    static const int wrapped[] = {39, 38, 37, 36, 35, 34, 0, 33, 1, 32, 2, 31, 3, 30, 4, 29, 5};
    for (size_t i = 0; i < sizeof wrapped / sizeof *wrapped; i++) {
        prepare(&view, catalog, 34, 39, 6, false);
        assert(reading(&view) == wrapped[i]);
        served(&view);
    }
    /* And on the first page, the last ones, as Up wraps. */
    mainui_menu_view_close(&view);
    mainui_menu_view_open(&view, &theme);
    static const int first[] = {0, 1, 2, 3, 4, 5, 6, 39, 7, 38};
    for (size_t i = 0; i < sizeof first / sizeof *first; i++) {
        prepare(&view, catalog, 0, 0, 6, false);
        assert(reading(&view) == first[i]);
        served(&view);
    }

    /* A picture finished after its row scrolled away is kept but does not
     * draw the page again: the worker held until the page has moved. */
    view.carousel_worker.gate = SDL_CreateMutex();
    assert(view.carousel_worker.gate && !SDL_mutexP(view.carousel_worker.gate));
    prepare(&view, catalog, 34, 34, 6, false);
    assert(reading(&view) == 34);
    prepare(&view, catalog, 0, 0, 6, false);
    assert(!atomic_load(&view.carousel_worker.done) && view.carousel_worker.thread);
    assert(!SDL_mutexV(view.carousel_worker.gate));
    assert(!served(&view));
    SDL_DestroyMutex(view.carousel_worker.gate);
    view.carousel_worker.gate = NULL;

    /* A snapshot does not wait for the worker: the picture it reads is read
     * here too, and the worker's copy dropped. */
    view.carousel_worker.gate = SDL_CreateMutex();
    assert(view.carousel_worker.gate && !SDL_mutexP(view.carousel_worker.gate));
    prepare(&view, catalog, 36, 36, 1, false);
    assert(reading(&view) == 36 && !mainui_menu_miniature(&view, 0));
    prepare(&view, catalog, 36, 36, 1, true);
    shows(&view, 0, GREY, 48, 48);
    assert(!SDL_mutexV(view.carousel_worker.gate));
    assert(served(&view));
    shows(&view, 0, GREY, 48, 48);
    SDL_DestroyMutex(view.carousel_worker.gate);
    view.carousel_worker.gate = NULL;

    /* Leaving while one is read: joined, its picture freed. */
    prepare(&view, catalog, 34, 34, 6, false);
    assert(view.carousel_worker.thread);
    mainui_menu_view_close(&view);
    assert(!view.carousel_worker.thread && !view.miniatures);

    /* Forty consoles, twenty rows: never more than 64 pictures, the shown
     * ones kept; back at the top, the first twenty shown again. */
    mainui_menu_view_open(&view, &theme);
    for (int start = 0; start <= 20; start += 10) {
        prepare(&view, catalog, start, start, 20, true);
        assert(pictures(&view) <= MAINUI_MINIATURES);
        for (int row = 0; row < 20; row++) {
            if (start + row >= 6) {
                shows(&view, row, GREY, 48, 48);
            }
        }
    }
    prepare(&view, catalog, 0, 0, 20, true);
    shows(&view, 0, RED, 40, 30);
    shows(&view, 19, GREY, 48, 48);

    /* A rebuilt catalog at the old one's address, same window, two consoles
     * swapped: the pictures follow them, not the rows. Its entries' release
     * (here a closed catalog) is what says the address may be reused. */
    MainUIEntry swap = entries[0];
    entries[0] = entries[1];
    entries[1] = swap;
    static MainUICatalog old;
    mainui_catalog_close(&old);
    prepare(&view, catalog, 0, 0, 20, true);
    shows(&view, 0, GREEN, 30, 80);
    shows(&view, 1, RED, 40, 30);
    entries[1] = entries[0];
    entries[0] = swap;
    mainui_catalog_close(&old);
    prepare(&view, catalog, 0, 0, 20, true);
    shows(&view, 0, RED, 40, 30);

    /* Renamed and reordered (a rebuilt catalog): each picture stays with its
     * console, from the cache, as its files are gone now. */
    removed("consoles/small/c0.png");
    removed("consoles/small/c1.png");
    for (int i = 0; i < CONSOLES; i++) {
        renamed[i] = entries[CONSOLES - 1 - i];
        renamed[i].label = "Renamed";
    }
    catalog->pages[0].entries = renamed;
    prepare(&view, catalog, 34, 39, 6, true);
    shows(&view, 5, RED, 40, 30);
    shows(&view, 4, GREEN, 30, 80);
    assert(!mainui_menu_miniature(&view, 3));
    mainui_menu_view_close(&view);

    free(catalog);
    mainui_theme_close(&theme);
    TTF_Quit();
    SDL_Quit();
    puts("console list pictures: the theme's and the thumbs folder's small ones as they are, "
         "kept by console, read in the background");
    return 0;
}
