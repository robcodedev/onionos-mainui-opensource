/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/cache.h"
#include "catalog/catalog.h"
#include "ui/preview.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The current page's row labelled label, or -1. */
static int row_of(MainUICatalog *c, const char *label)
{
    for (int i = 0; i < c->pages[c->depth].count; i++) {
        MainUIEntry *e = mainui_catalog_entry(c, i);
        if (e && !strcmp(e->label, label)) {
            return i;
        }
    }
    return -1;
}

static long long folder_games(MainUICatalog *c, const char *label)
{
    int index = row_of(c, label);
    assert(index >= 0);
    return mainui_catalog_folder_game_count(c, index);
}

static void copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    assert(in && out);
    char buffer[65536];
    size_t size;
    while ((size = fread(buffer, 1, sizeof buffer, in)) > 0) {
        assert(fwrite(buffer, 1, size, out) == size);
    }
    fclose(in);
    assert(!fclose(out));
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    if (!strcmp(argv[2], "bounded-reader")) {
        sqlite3 *db = NULL;
        int budget = 20000;
        assert(mainui_cache_readonly_open(&db, argv[1], &budget));
        sqlite3_stmt *stmt = NULL;
        assert(sqlite3_prepare_v2(db, "SELECT count(*) FROM endless", -1, &stmt, NULL) ==
               SQLITE_OK);
        assert(sqlite3_step(stmt) == SQLITE_INTERRUPT);
        sqlite3_finalize(stmt);
        sqlite3_close(db);
        return 0;
    }
    if (!strcmp(argv[2], "wal-reader")) {
        sqlite3 *db = NULL;
        int budget = 20000;
        assert(mainui_cache_is_wal(argv[1]));
        assert(!mainui_cache_readonly_open(&db, argv[1], &budget) && !db);
        return 0;
    }
    MainUICatalog *c = calloc(1, sizeof *c);
    assert(c && mainui_catalog_open(c, argv[1], false));
    if (!strcmp(argv[2], "rebuild")) {
        bool ok = c->pages[0].count == 1 && mainui_catalog_build_cache(c, 0, true);
        mainui_catalog_close(c);
        free(c);
        return ok ? 0 : 4;
    }
    assert(c->pages[0].count == 1 && mainui_catalog_enter(c, 0));
    MainUICatalogPage *p = &c->pages[1];
    if (!strcmp(argv[2], "fallback")) {
        assert(!p->cache && p->cache_fallback && p->count == 1);
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "fallback"));
        /* A page read from the folders counts no folder's games. */
        assert(mainui_catalog_folder_game_count(c, 0) == -1);
    }
    else if (!strcmp(argv[2], "repaired")) {
        assert(p->cache && !p->cache_fallback && p->count == 1);
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "fallback"));
        assert(mainui_catalog_back(c) && mainui_catalog_enter(c, 0));
        assert(c->pages[1].cache && !c->pages[1].cache_fallback);
    }
    else if (!strcmp(argv[2], "scan-once")) {
        assert(p->cache && !strcmp(mainui_catalog_entry(c, 0)->label, "Cached"));
        assert(mainui_catalog_back(c) && mainui_catalog_scan_only(c->pages[0].entries[0].path));
        /* A cancelled recovery must not force a later visit to scan. */
        mainui_catalog_cancel_scan_only(c->pages[0].entries[0].path);
        assert(mainui_catalog_enter(c, 0) && p->cache && !p->cache_fallback);
        assert(mainui_catalog_back(c) && mainui_catalog_scan_only(c->pages[0].entries[0].path));
        assert(mainui_catalog_enter(c, 0) && !p->cache && p->cache_fallback);
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "fallback"));
        assert(mainui_catalog_back(c) && mainui_catalog_enter(c, 0));
        assert(p->cache && !p->cache_fallback);
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "Cached"));
    }
    else if (!strcmp(argv[2], "empty")) {
        assert(p->cache && !p->count && !p->loaded);
        assert(!mainui_catalog_entry(c, 0));
    }
    else if (!strcmp(argv[2], "large")) {
        assert(p->cache && p->count == 13002 && p->loaded == 64);
        assert(p->folder_count == 2);
        int positions[] = {2, 63, 64, 127, 5000, 13001, 700, 0};
        for (unsigned i = 0; i < sizeof positions / sizeof *positions; i++) {
            int index = positions[i];
            MainUIEntry *e = mainui_catalog_entry(c, index);
            assert(e && p->loaded <= 64 && index >= p->offset && index < p->offset + p->loaded);
            char expected[64];
            if (index >= 2) {
                snprintf(expected, sizeof expected, "Game %05d", index - 2);
                assert(!strcmp(e->label, expected));
            }
        }
        p->view.selected = 5000;
        assert(mainui_catalog_enter(c, 0));
        assert(c->pages[2].cache && c->pages[2].count == 1);
        MainUIEntry *e = mainui_catalog_entry(c, 0);
        assert(!strcmp(e->label, "A proper cached title"));
        assert(strstr(e->path, "/Roms/Odd'System/Sets/O'Brien/raw.nes"));
        assert(strstr(e->artwork, "/Roms/Odd'System/Imgs/cover.png"));
        assert(!mainui_catalog_enter(c, 0));
        assert(mainui_catalog_back(c) && p->view.selected == 5000);
        assert(mainui_catalog_enter(c, 1) && !c->pages[2].count);
        assert(mainui_catalog_back(c));
        /* Quoted SQL identifiers and parent strings are data, not SQL syntax. */
        MainUICache *extra = NULL;
        int total = 0, loaded = 0;
        assert(mainui_cache_open(&extra, p->cache_file, "quoted\"table", ".", c->sd, p->path, 0,
                                 &total));
        MainUIEntry rows[MAINUI_CACHE_WINDOW];
        assert(total == 1 && mainui_cache_window(extra, 0, rows, &loaded) && loaded == 1);
        assert(!strcmp(rows[0].label, "Quoted identifier"));
        mainui_entry_close(&rows[0]);
        mainui_cache_close(extra);
    }
    else if (!strcmp(argv[2], "folder-counts")) {
        const char *quoted = "Q'uo \"te\" \xc3\x9cn\xc3\xaf";
        /* Nintendo: its three, Japan's two and RPG's one, no ~ entry, nor
         * the folders whose keys only start the same or differ in case. */
        assert(folder_games(c, "Nintendo") == 6);
        assert(folder_games(c, "Nintendo64") == 1 && folder_games(c, "Nintendo-Europe") == 1);
        assert(folder_games(c, "Nintendo0") == 1 && folder_games(c, "nintendo") == 1);
        assert(folder_games(c, "Only folders") == 1);
        assert(folder_games(c, "Empty") == 0);
        assert(folder_games(c, quoted) == 1);
        assert(folder_games(c, "W*l?d [x]") == 1);
        assert(folder_games(c, "Stock") == 3);
        assert(folder_games(c, "Root game") == -1);
        assert(mainui_catalog_folder_game_count(c, -1) == -1);
        assert(mainui_catalog_folder_game_count(c, p->count) == -1);
        /* The count is the games the folder's own page lists, two, and its
         * subfolder's one, by the stock relative key. */
        assert(mainui_catalog_enter(c, row_of(c, "Stock")) && c->pages[2].count == 3);
        assert(c->pages[2].folder_count == 1);
        assert(mainui_catalog_back(c));
        assert(mainui_catalog_enter(c, row_of(c, "Nintendo")));
        /* Inside: "Japan", and ".." (a negative index) shows nothing. */
        assert(folder_games(c, "Japan") == 3 && mainui_catalog_folder_game_count(c, -1) == -1);
        assert(mainui_catalog_back(c) && mainui_catalog_back(c));
        /* The console page counts no folders. */
        assert(!c->depth && mainui_catalog_folder_game_count(c, 0) == -1);
        assert(mainui_catalog_enter(c, 0));
        p = &c->pages[1];

        /* The reader keeps the last folder's count: asked again, it runs no
         * query, even after the file changed under it; another folder is
         * counted again and, as the file changed, unavailable, without marking
         * the cache damaged. Suspending forgets the count. */
        char copy[4096];
        snprintf(copy, sizeof copy, "%s.copy.db", argv[1]);
        copy_file(p->cache_file, copy);
        MainUICache *reader = NULL;
        int total = 0;
        assert(mainui_cache_open(&reader, copy, p->cache_table, ".", c->sd, p->path, 0, &total));
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 6);
        /* Kept by folder, 16 at most, the oldest given up: Nintendo, Japan
         * and Nintendo again, then 20 folders of none (0, kept as any count),
         * and each again, always right. */
        assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == 3);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 6);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == 3);
        for (int round = 0; round < 2; round++) {
            for (int i = 0; i < 20; i++) {
                char none[32];
                snprintf(none, sizeof none, "./None%d", i);
                assert(mainui_cache_folder_game_total(reader, none) == 0);
            }
            assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 6);
            assert(mainui_cache_folder_game_total(reader, "./Nintendo-x") == 0); /* a sibling */
            assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == 3);
        }
        mainui_cache_suspend(reader);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == -1);
        assert(mainui_cache_resume(reader));
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 6);
        /* Current before the change below, as under a deletion's lock. */
        mainui_cache_expect_change(reader);
        sqlite3 *writer = NULL;
        assert(sqlite3_open(copy, &writer) == SQLITE_OK);
        char *sql = sqlite3_mprintf("DELETE FROM \"%w\" WHERE ppath='./Nintendo'", p->cache_table);
        assert(sql && sqlite3_exec(writer, sql, NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_free(sql);
        sqlite3_close(writer);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 6);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == -1);
        assert(!mainui_cache_damaged(reader));
        /* Taking the file as it is now, after that change: counted again,
         * Nintendo's own games gone, Japan's and RPG's there, in both. Once
         * only: another change,
         * noted while the reader is already changed, is not taken. */
        assert(mainui_cache_adopt(reader) && !mainui_cache_changed(reader));
        assert(!mainui_cache_adopt(reader));
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 3);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == 3);
        /* Adopting drops the counts kept, also when no count saw the change
         * first: Nintendo kept at 3, one of Japan's games deleted, adopted,
         * and counted again: 2. */
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 3);
        mainui_cache_expect_change(reader);
        assert(sqlite3_open(copy, &writer) == SQLITE_OK);
        sql = sqlite3_mprintf("DELETE FROM \"%w\" WHERE ppath='./Nintendo/Japan' AND "
                              "rowid=(SELECT min(rowid) FROM \"%w\" WHERE "
                              "ppath='./Nintendo/Japan')",
                              p->cache_table, p->cache_table);
        assert(sql && sqlite3_exec(writer, sql, NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_free(sql);
        sqlite3_close(writer);
        assert(mainui_cache_adopt(reader));
        assert(mainui_cache_folder_game_total(reader, "./Nintendo") == 2);
        assert(mainui_cache_folder_game_total(reader, "./Nintendo/Japan") == 2);
        assert(sqlite3_open(copy, &writer) == SQLITE_OK);
        sql = sqlite3_mprintf("DELETE FROM \"%w\" WHERE ppath='./Nintendo/Japan'", p->cache_table);
        assert(sql && sqlite3_exec(writer, sql, NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_free(sql);
        sqlite3_close(writer);
        mainui_cache_expect_change(reader);
        assert(!mainui_cache_adopt(reader) && mainui_cache_changed(reader));
        mainui_cache_close(reader);
        /* External and Search databases are not counted. */
        unsigned flags[] = {MAINUI_CACHE_EXTERNAL, MAINUI_CACHE_SEARCH};
        for (int i = 0; i < 2; i++) {
            assert(mainui_cache_open(&reader, p->cache_file, p->cache_table, ".", c->sd, p->path,
                                     flags[i], &total));
            assert(mainui_cache_folder_game_total(reader, "./Nintendo") == -1);
            mainui_cache_close(reader);
        }
        remove(copy);
    }
    else if (!strcmp(argv[2], "bad-later")) {
        assert(p->cache && p->count == 70);
        /* Covers read ahead, as live: from the first game, round the top,
         * the last two rows are not read (another window); from the 63rd,
         * the next two are in the unreadable window, which leaves no error,
         * so A still launches the selected game; nor does it replace one
         * there already. */
        MainUIPreview *preview = calloc(1, sizeof *preview);
        assert(preview);
        static const int from[] = {0, 62, 62};
        for (int i = 0; i < 3; i++) {
            if (i == 2) {
                strcpy(c->error, "earlier");
            }
            for (int tries = 0; tries < 3000; tries++) {
                mainui_preview_request(preview, c, NULL, from[i], false);
                if (!preview->thread && preview->prefetch_next == 4) {
                    break;
                }
                SDL_Delay(1);
            }
            assert(!preview->thread && preview->prefetch_next == 4);
            assert(p->offset == 0 && p->loaded == 64);
            assert(i == 2 ? !strcmp(c->error, "earlier") : !*c->error);
            mainui_preview_close(preview);
        }
        free(preview);
        c->error[0] = 0;
        /* Visiting the unreadable page still reports it. */
        assert(!mainui_catalog_entry(c, 69));
        assert(*c->error && p->loaded == 64 && p->offset == 0);
        assert(mainui_catalog_entry(c, 0));
    }
    else {
        assert(!strcmp(argv[2], "sort") && p->cache && p->count == 4);
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "alpha"));
        assert(!strcmp(mainui_catalog_entry(c, 1)->label, "ALPHA"));
        assert(!strcmp(mainui_catalog_entry(c, 2)->label, "beta"));
        assert(!strcmp(mainui_catalog_entry(c, 3)->label, "Zebra"));
        mainui_catalog_close(c);
        memset(c, 0, sizeof *c);
        assert(mainui_catalog_open(c, argv[1], true) && mainui_catalog_enter(c, 0));
        assert(!strcmp(mainui_catalog_entry(c, 0)->label, "ALPHA"));
        assert(!strcmp(mainui_catalog_entry(c, 1)->label, "Zebra"));
    }
    mainui_catalog_close(c);
    free(c);
    puts("Cache scenario passed");
    return 0;
}
