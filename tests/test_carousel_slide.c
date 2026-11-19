/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/catalog.h"
#include "core/core.h"
#include "menus/console_view.h"
#include "support.h"
#include "ui/menu_view.h"
#include "ui/theme.h"
#include <SDL/SDL_ttf.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    CONSOLES = 8,
    HELD_MS = 300
};

static char fifo[4096];
static atomic_bool released, stop;

/* The SD card's first read of a game count, held back: a reader of the
 * FIFO blocks in open until a writer comes, here only after HELD_MS. Each
 * later open is let through at once; the read then fails, so no count. */
static void *writer(void *unused)
{
    (void)unused;
    SDL_Delay(HELD_MS);
    atomic_store(&released, true);
    while (!atomic_load(&stop)) {
        int fd = open(fifo, O_WRONLY | O_NONBLOCK);
        if (fd >= 0) {
            close(fd);
        }
        SDL_Delay(1);
    }
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: fixture-carousel_slide <onion-builtin-theme-dir> <work-dir>\n");
        return 2;
    }
    assert(SDL_Init(0) == 0 && TTF_Init() == 0);
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    static MainUITheme theme;
    assert(mainui_theme_open(&theme, argv[1], argv[1], &config));
    assert(theme.grid_font && !theme.hide_grid_text);

    /* Only the selected console's count is read: after Right, console 1's
     * is the slow read. The others have no cache: no count, at once. */
    static char icon[4096];
    TEST_PATH(icon, "%s/icon.png", argv[2]);
    SDL_Surface *square = SDL_CreateRGBSurface(SDL_SWSURFACE, 8, 8, 32, 0xff0000, 0xff00, 0xff, 0);
    assert(square && !SDL_SaveBMP(square, icon));
    SDL_FreeSurface(square);
    static MainUIEntry consoles[CONSOLES];
    static char paths[CONSOLES][4096];
    for (int i = 0; i < CONSOLES; i++) {
        TEST_PATH(paths[i], "%s/C%d", argv[2], i);
        assert(!mkdir(paths[i], 0755) || errno == EEXIST);
        consoles[i] = (MainUIEntry){.label = "Console", .path = paths[i], .icon = icon};
    }
    TEST_PATH(fifo, "%s/C1_cache6.db", paths[1]);
    unlink(fifo);
    assert(!mkfifo(fifo, 0644));
    MainUICatalog *catalog = calloc(1, sizeof *catalog);
    assert(catalog);
    catalog->pages[0].entries = consoles;
    catalog->pages[0].count = catalog->pages[0].loaded = CONSOLES;
    snprintf(catalog->pages[0].title, sizeof catalog->pages[0].title, "Games");
    MainUIViewport page = {.total = CONSOLES, .selected = 0, .start = 0, .end = CONSOLES - 1};
    MainUIConsoleView console;
    mainui_console_view_defaults(&console);
    assert(console.slide && console.duration_ms == 180 && !console.hide_count);
    static MainUIMenuView view;
    mainui_menu_view_open(&view, &theme);
    /* No worker: the consoles are drawn on the first frame. */
    view.carousel_worker.refuse = true;
    SDL_Surface *canvas =
        SDL_CreateRGBSurface(SDL_SWSURFACE, 640, 480, 32, 0xff0000, 0xff00, 0xff, 0);
    assert(canvas);
    mainui_menu_draw_carousel(&view, canvas, catalog, &page, &console, SDL_GetTicks(), -1);
    assert(view.carousel_revealed && !atomic_load(&released));

    pthread_t thread;
    assert(!pthread_create(&thread, NULL, writer, NULL));
    page.selected = 1;
    view.carousel_direction = 1;
    Uint32 pressed = SDL_GetTicks();
    mainui_menu_draw_carousel(&view, canvas, catalog, &page, &console, pressed, -1);
    Uint32 ready = SDL_GetTicks();
    assert(atomic_load(&released) && ready - pressed >= HELD_MS);
    /* The slide starts once the count is read, and gets all its 180 ms:
     * the next frame is at its beginning, not past its end. */
    assert(mainui_menu_carousel_sliding(&view));
    mainui_menu_draw_carousel(&view, canvas, catalog, &page, &console, SDL_GetTicks(), -1);
    assert(mainui_menu_carousel_sliding(&view));
    mainui_menu_draw_carousel(&view, canvas, catalog, &page, &console,
                              ready + (Uint32)console.duration_ms + 1, -1);
    assert(!mainui_menu_carousel_sliding(&view));

    atomic_store(&stop, true);
    assert(!pthread_join(thread, NULL));
    unlink(fifo);
    SDL_FreeSurface(canvas);
    mainui_menu_view_close(&view);
    mainui_theme_close(&theme);
    free(catalog);
    TTF_Quit();
    SDL_Quit();
    puts("A slow first game count no longer uses up the carousel's slide");
    return 0;
}
