/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/catalog.h"
#include "platform/launch.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int find(MainUICatalogPage *p, const char *name)
{
    for (int i = 0; i < p->count; i++) {
        if (!strcmp(p->entries[i].label, name)) {
            return i;
        }
    }
    return -1;
}

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    const char *sd = argv[1];
    char path[MAINUI_PATH_MAX];
    assert(mainui_catalog_path(path, "X:/SD", "X:/SD/Emu/FC", "../../Roms/FC"));
    assert(!strcmp(path, "X:/SD/Roms/FC"));
    assert(mainui_catalog_path(path, "X:/SD", "ignored", "/mnt/SDCARD/Roms/FC"));
    assert(!strcmp(path, "X:/SD/Roms/FC"));
    assert(mainui_catalog_path(path, ".", "a/b", "../../../c"));
    assert(!strcmp(path, "../c"));
    MainUICatalog *c = calloc(1, sizeof *c);
    if (argc == 3 && !strcmp(argv[2], "order")) {
        /* The consoles of Games, then Expert, then the apps, as listed: one
         * label a line. */
        MainUICatalog *expert = calloc(1, sizeof *expert);
        assert(c && expert && mainui_catalog_open(c, sd, false) &&
               mainui_catalog_expert(expert, sd, false));
        for (int i = 0; i < c->pages[0].count; i++) {
            printf("games:%s\n", c->pages[0].entries[i].label);
        }
        for (int i = 0; i < expert->pages[0].count; i++) {
            printf("expert:%s\n", expert->pages[0].entries[i].label);
        }
        MainUICatalog *apps = calloc(1, sizeof *apps);
        assert(apps && mainui_catalog_apps(apps, sd, false));
        for (int i = 0; i < apps->pages[0].count; i++) {
            printf("apps:%s\n", apps->pages[0].entries[i].label);
        }
        mainui_catalog_close(apps);
        free(apps);
        mainui_catalog_close(c);
        mainui_catalog_close(expert);
        free(c);
        free(expert);
        return 0;
    }
    assert(c && mainui_catalog_open(c, sd, false));
    if (argc == 3 && !strncmp(argv[2], "rows:", 5)) {
        /* The rows of the console labelled after "rows:" as it opens, one a
         * line: "d" or "g", the label and the path; then its count. */
        int console = find(&c->pages[0], argv[2] + 5);
        assert(console >= 0 && mainui_catalog_enter(c, console));
        MainUICatalogPage *page = &c->pages[c->depth];
        for (int i = 0; i < page->count; i++) {
            MainUIEntry *entry = mainui_catalog_entry(c, i);
            assert(entry);
            printf("%c\t%s\t%s\n", entry->directory ? 'd' : 'g', entry->label, entry->path);
        }
        printf("count %d folders %d flat %d\n", page->count, page->folder_count, page->flat);
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    if (argc == 3 && !strncmp(argv[2], "external", 8)) {
        /* "externalcache": 1 makes a console list an external database in
         * Search's format: its games run with their own consoles' launchers,
         * and MainUI never builds, repairs, removes or scans it. */
        int all = find(&c->pages[0], "All games");
        assert(all >= 0 && mainui_catalog_external_system(c, all) &&
               !mainui_catalog_search_system(c, all));
        const char *ordinary[] = {"Game Boy Advance", "SNES", "Zero", "Text"};
        for (size_t i = 0; i < sizeof ordinary / sizeof *ordinary; i++) {
            int other = find(&c->pages[0], ordinary[i]);
            assert(other >= 0 && !mainui_catalog_external_system(c, other));
        }
        c->pages[0].view.selected = all;
        if (!strcmp(argv[2], "external-missing") || !strcmp(argv[2], "external-corrupt")) {
            assert(!mainui_catalog_enter(c, all) && c->depth == 0);
            assert(!strcmp(c->error, !strcmp(argv[2], "external-missing")
                                         ? "Game collection unavailable."
                                         : "Cannot read game collection. Refresh it externally."));
            assert(mainui_catalog_build_cache(c, all, true) ==
                   !strcmp(argv[2], "external-corrupt"));
            assert(mainui_catalog_remove_cache(c, all));
            mainui_catalog_close(c);
            free(c);
            return 0;
        }
        assert(mainui_catalog_scan_only(c->pages[0].entries[all].path));
        assert(mainui_catalog_enter(c, all) && mainui_catalog_external_results(c));
        MainUICatalogPage *games = &c->pages[c->depth];
        assert(games->count == 6);
        const char *labels[] = {"Alpha", "Beta", "Gamma", "Gamma", "Lost", "search"};
        for (int i = 0; i < 6; i++) {
            assert(!strcmp(games->entries[i].label, labels[i]));
        }
        char want[MAINUI_PATH_MAX];
        /* Each game's own console: launcher, ROM and artwork folders. */
        snprintf(want, sizeof want, "%s/Emu/GBA/launch.sh", sd);
        assert(!strcmp(games->entries[0].launch, want));
        snprintf(want, sizeof want, "%s/Roms/GBA/Alpha.gba", sd);
        assert(!strcmp(games->entries[0].path, want));
        snprintf(want, sizeof want, "%s/Roms/GBA/Imgs", sd);
        assert(!strcmp(games->entries[0].images, want));
        snprintf(want, sizeof want, "%s/Emu/SFC/launch.sh", sd);
        assert(!strcmp(games->entries[1].launch, want));
        snprintf(want, sizeof want, "%s/Roms/SFC/Beta.sfc", sd);
        assert(!strcmp(games->entries[1].path, want));
        snprintf(want, sizeof want, "%s/Roms/SFC/Imgs", sd);
        assert(!strcmp(games->entries[1].images, want));
        /* The same ROM under two consoles keeps each one's launcher. */
        assert(!strcmp(games->entries[2].path, games->entries[3].path) &&
               strcmp(games->entries[2].launch, games->entries[3].launch));
        cJSON *record = mainui_catalog_record(c, 0);
        assert(record);
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "launch")->valuestring,
                       "/mnt/SDCARD/Emu/GBA/launch.sh"));
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "rompath")->valuestring,
                       "/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Alpha.gba"));
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "imgpath")->valuestring,
                       "/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Imgs/Alpha.png"));
        cJSON_Delete(record);
        record = mainui_catalog_record(c, 3);
        assert(record && !strcmp(cJSON_GetObjectItemCaseSensitive(record, "launch")->valuestring,
                                 "/mnt/SDCARD/Emu/GBA2/launch.sh"));
        cJSON_Delete(record);
        /* A row without its own launcher, or a Search action, runs nothing:
         * never with the collection's launcher. */
        assert(!mainui_catalog_record(c, 4) && !mainui_catalog_record(c, 5));
        assert(mainui_catalog_back(c) && c->depth == 0);
        /* Refreshing or removing it leaves the database as it is. */
        assert(mainui_catalog_build_cache(c, all, true));
        assert(mainui_catalog_repair_cache(c, all));
        assert(mainui_catalog_remove_cache(c, all));
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[2], "search-owned")) {
        /* Search's database is Search's own: a deletion journal beside it is
         * left alone, and a scan-only mark does not make MainUI list its data
         * folder's files instead of its results. */
        int search = find(&c->pages[0], "Search");
        assert(search >= 0);
        char journal[MAINUI_PATH_MAX];
        snprintf(journal, sizeof journal, "%s/App/Search/data/data_cache6.db.delete.json", sd);
        assert(mainui_catalog_scan_only(c->pages[0].entries[search].path));
        assert(mainui_catalog_enter(c, search));
        MainUICatalogPage *results = &c->pages[c->depth];
        assert(results->count == 1 && !strcmp(results->entries[0].label, "Result"));
        FILE *kept = fopen(journal, "r");
        assert(kept);
        fclose(kept);
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    if (argc == 3 && (!strcmp(argv[2], "search-corrupt") || !strcmp(argv[2], "search-missing"))) {
        /* Search's own messages, though entering clears the page's path. */
        int search = find(&c->pages[0], "Search");
        assert(search >= 0);
        c->pages[0].view.selected = search;
        assert(!mainui_catalog_enter(c, search) && c->depth == 0);
        assert(!strcmp(c->error,
                       !strcmp(argv[2], "search-missing")
                           ? "No Search results to show. Run Search again."
                           : "Cannot read Search database; results preserved. Run Search again."));
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[2], "count")) {
        /* Onion's ~ entries are listed and open as before, and are no games
         * in the console's count. */
        assert(c->pages[0].count == 1 && mainui_catalog_game_count(c, 0) == -1);
        assert(mainui_catalog_enter(c, 0));
        MainUICatalogPage *listed = &c->pages[c->depth];
        assert(listed->count == 5 && find(listed, "~Filter") >= 0 &&
               find(listed, "~Refresh roms") >= 0 && find(listed, "~Import games") >= 0);
        assert(mainui_catalog_game_count(c, 0) == 2);
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    if (argc == 3) {
        assert(c->pages[0].count == 1 && mainui_catalog_enter(c, 0));
        cJSON *xml_record = mainui_catalog_record(c, 0);
        assert(xml_record);
        bool xml = !strcmp(argv[2], "xml");
        bool absolute_rom = !strcmp(argv[2], "absolute-rom") || !strcmp(argv[2], "absolute-both");
        bool absolute_image =
            !strcmp(argv[2], "absolute-image") || !strcmp(argv[2], "absolute-both");
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(xml_record, "rompath")->valuestring,
                       xml            ? "/mnt/SDCARD/Emu/FC/../../Roms/FC/./Actual.nes"
                       : absolute_rom ? "/mnt/SDCARD/Roms/FC/Actual.nes"
                                      : "/mnt/SDCARD/Emu/FC/../../Roms/FC/Actual.nes"));
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(xml_record, "imgpath")->valuestring,
                       xml              ? "/mnt/SDCARD/Emu/FC/../../Roms/FC/./Other/cover.png"
                       : absolute_image ? "/mnt/SDCARD/Roms/FC/Imgs/Actual.png"
                                        : "/mnt/SDCARD/Emu/FC/../../Roms/FC/Imgs/Actual.png"));
        assert(!strcmp(cJSON_GetObjectItemCaseSensitive(xml_record, "launch")->valuestring,
                       "/mnt/SDCARD/Emu/FC/launch.sh"));
        char error[256];
        char *command = mainui_launch_command(xml_record, error);
        assert(
            command &&
            strstr(command, cJSON_GetObjectItemCaseSensitive(xml_record, "rompath")->valuestring));
        free(command);
        cJSON_Delete(xml_record);
        mainui_catalog_close(c);
        free(c);
        return 0;
    }
    assert(c->pages[0].count == 3);
    assert(!strcmp(c->pages[0].entries[0].label, "Game Boy"));
    int nes = find(&c->pages[0], "NES");
    c->pages[0].view.selected = nes;
    assert(nes >= 0 && mainui_catalog_enter(c, nes));
    MainUICatalogPage *p = &c->pages[c->depth];
    assert(p->count == 5); /* Two folders holding ROMs, three supported games; no art,
                              * hidden files, empty or data folders. */
    assert(p->entries[0].directory && !strcmp(p->entries[0].label, "Collections"));
    assert(!strcmp(p->entries[2].label, "Adventure"));
    assert(!strcmp(p->entries[3].label, "alpha"));
    assert(!strcmp(p->entries[4].label, "Zebra"));
    cJSON *record = mainui_catalog_record(c, 2);
    assert(record);
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "rompath")->valuestring,
                   "/mnt/SDCARD/Emu/FC/../../Roms/FC/Adventure.nes"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "imgpath")->valuestring,
                   "/mnt/SDCARD/Emu/FC/../../Roms/FC/Imgs/Adventure.png"));
    cJSON_Delete(record);
    /* Search rows carry their launcher and retain the existing record form. */
    MainUIEntry *search = &p->entries[2];
    char *original_path = search->path;
    search->path = "/mnt/SDCARD/Emu/FC/launch.sh:/mnt/SDCARD/Roms/FC/Adventure.nes";
    search->launch = "/mnt/SDCARD/Emu/FC/launch.sh";
    record = mainui_catalog_record(c, 2);
    assert(record &&
           !strcmp(cJSON_GetObjectItemCaseSensitive(record, "rompath")->valuestring, search->path));
    cJSON_Delete(record);
    search->path = original_path;
    search->launch = NULL;
    assert(!mainui_catalog_enter(c, 2) && c->depth == 1);
    p->view.selected = 4;
    assert(mainui_catalog_enter(c, 0));
    assert(c->pages[2].count == 2);
    assert(mainui_catalog_enter(c, 0));
    assert(c->depth == 3 && c->pages[3].count == 1);
    assert(!strcmp(c->pages[3].entries[0].label, "Deep"));
    record = mainui_catalog_record(c, 0);
    assert(record);
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "rompath")->valuestring,
                   "/mnt/SDCARD/Emu/FC/../../Roms/FC/Collections/More/Deep.nes"));
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(record, "imgpath")->valuestring,
                   "/mnt/SDCARD/Emu/FC/../../Roms/FC/Imgs/Deep.png"));
    cJSON_Delete(record);
    assert(mainui_catalog_back(c) && mainui_catalog_back(c));
    assert(c->pages[1].view.selected == 4);
    assert(find(&c->pages[1], "Empty") < 0 && find(&c->pages[1], "Data") < 0);
    assert(mainui_catalog_enter(c, find(&c->pages[1], "Sets")));
    assert(c->pages[2].count == 1 && c->pages[2].entries[0].directory &&
           !strcmp(c->pages[2].entries[0].label, "Inner"));
    assert(mainui_catalog_back(c));
    /* Failed scans retain the parent and don't publish a partial child page. */
    char *saved = c->pages[1].entries[0].path;
    char *saved_key = c->pages[1].entries[0].cache_key;
    c->pages[1].entries[0].cache_key = NULL;
    c->pages[1].entries[0].path = "tests/fixtures/no-such-folder";
    assert(!mainui_catalog_enter(c, 0) && c->depth == 1 && c->pages[2].count == 0);
    c->pages[1].entries[0].path = saved;
    c->pages[1].entries[0].cache_key = saved_key;
    assert(mainui_catalog_back(c) && !mainui_catalog_back(c));
    mainui_catalog_close(c);
    memset(c, 0, sizeof *c);
    assert(mainui_catalog_open(c, sd, true));
    assert(mainui_catalog_enter(c, find(&c->pages[0], "NES")));
    assert(!strcmp(c->pages[1].entries[3].label, "Zebra"));
    mainui_catalog_close(c);
    free(c);
    puts("Catalog tests passed: discovery, filtering, sorting, paths, nested/empty folders, "
         "failure recovery");
    return 0;
}
