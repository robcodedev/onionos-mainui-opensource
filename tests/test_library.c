/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/library.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    assert(argc == 3);
    MainUILibrary *library = calloc(1, sizeof *library);
    assert(library);
    bool recent = !strcmp(argv[2], "recent") || !strcmp(argv[2], "cap");
    assert(mainui_library_open(library, argv[1], recent));
    if (!strcmp(argv[2], "recent")) {
        assert(library->count == 50);
        assert(!strcmp(mainui_library_label(library, 0), "First saved name"));
        assert(!strcmp(library->items[0].rom, "/mnt/SDCARD/Roms/FC/one.nes"));
        assert(!strcmp(library->items[0].launch, "/mnt/SDCARD/Emu/FC/launch.sh"));
        assert(!strcmp(mainui_library_label(library, 49), "Game 49"));
    }
    else if (!strcmp(argv[2], "cap")) {
        assert(library->count == 0);
    }
    else if (!strcmp(argv[2], "folders")) {
        assert(library->count == 3 && library->visible_count == 2);
        assert(!strcmp(mainui_library_label(library, 0), "Collection"));
        assert(!strcmp(mainui_library_label(library, 1), "Root game"));
        assert(mainui_library_enter(library, 0));
        assert(library->visible_count == 3);
        assert(library->leading_folders == 2 && library->visible_games == 1);
        /* Collection's own game and Nested's: 2; Nested's alone: 1. */
        assert(library->folders[0].total_games == 2);
        assert(library->folders[1].total_games == 1);
        assert(!strcmp(mainui_library_label(library, 0), ".."));
        assert(!strcmp(mainui_library_label(library, 1), "Nested"));
        assert(!strcmp(mainui_library_label(library, 2), "Inside game"));
        assert(mainui_library_enter(library, 1));
        assert(library->visible_count == 2);
        assert(!strcmp(mainui_library_label(library, 1), "Deep game"));
        assert(mainui_library_enter(library, 0));
        assert(mainui_library_back(library));
        assert(!mainui_library_back(library));
    }
    else if (!strcmp(argv[2], "totals") || !strcmp(argv[2], "moved")) {
        /* Folders a > b > c, three levels; e empty; f holding only g; x and y
         * each other's parent, so repaired to the top. The counts take in
         * every folder within, apps too; the page's own counts do not. */
        static const char *ids[] = {"a", "b", "c", "e", "f", "g", "x", "y"};
        static const int totals[] = {5, 3, 2, 0, 1, 1, 1, 0};
        static const int moved[] = {3, 1, 0, 0, 2, 2, 1, 0};
        const int *expected = !strcmp(argv[2], "totals") ? totals : moved;
        bool wrong = false;
        for (int i = 0; i < 8; i++) {
            int found = -1;
            for (int j = 0; j < library->folder_count; j++) {
                found = !strcmp(library->folders[j].id, ids[i]) ? j : found;
            }
            assert(found >= 0);
            if (library->folders[found].total_games != expected[i]) {
                fprintf(stderr, "%s: %d, not %d\n", ids[i], library->folders[found].total_games,
                        expected[i]);
                wrong = true;
            }
        }
        assert(!wrong);
        assert(library->visible_games == 1);
        assert(mainui_library_enter(library, 0) && library->visible_games == 2);
    }
    else if (!strcmp(argv[2], "flat")) {
        assert(library->count == 3 && library->folder_count == 0);
    }
    else if (!strcmp(argv[2], "missing")) {
        assert(library->visible_count == 0);
    }
    else {
        assert(false);
    }
    mainui_library_close(library);
    free(library);
    puts("Saved-library scenario passed");
    return 0;
}
