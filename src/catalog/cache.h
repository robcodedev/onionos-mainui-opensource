/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_CACHE_H
#define MAINUI_CACHE_H
#include "catalog/catalog.h"
#include "sqlite3.h"
#define MAINUI_CACHE_WINDOW 64
/* Reject WAL before SQLite opens the file; a read-only WAL open can still
 * create a -shm sidecar on the SD card. */
bool mainui_cache_is_wal(const char *file);
/* Standalone bounded read-only queries (such as Carousel game counts).
 * The budget must live until all statements are finalized and DB is closed. */
bool mainui_cache_readonly_open(sqlite3 **out, const char *file, int *budget);
/* One read-only connection and prepared query per open folder. No user/cache
 * writes, extension loading or schema repair. Close after releasing row data. */
typedef struct MainUICache MainUICache;

/* All arguments must be non-NULL NUL-terminated strings or output pointers.
 * parent is the unmodified cache key (root is "."). Success transfers ownership
 * of *out and sets *total. Failure sets *out=NULL and leaves *total unchanged.
 */
/* How a database's rows are read (flags): an external one's games carry
 * their own console's launcher, "<launcher>launch.sh:<ROM>"; Search's also
 * hold virtual folders and its actions (search, clear, setstate:); names
 * sort by case when the card's file system does. Flat reads every game of
 * the table, in whichever folder, by name, and no folder; parent is then
 * unused. */
enum {
    MAINUI_CACHE_EXTERNAL = 1,
    MAINUI_CACHE_SEARCH = 2,
    MAINUI_CACHE_CASE_SENSITIVE = 4,
    MAINUI_CACHE_FLAT = 8
};

bool mainui_cache_open(MainUICache **out, const char *file, const char *table, const char *parent,
                       const char *sd, const char *romroot, unsigned flags, int *total);
/* Returns owned rows on success; on failure out stays zeroed and *loaded=0.
 * Rows own exact stored ROM/image strings plus resolved host paths; folder
 * query keys are derived relative to the ROM root for stock absolute rows.
 * Offset refers to the full ordered list. At most 64 rows are materialized. */
bool mainui_cache_window(MainUICache *cache, int offset, MainUIEntry out[MAINUI_CACHE_WINDOW],
                         int *loaded);
/* After a failed window: true only for damaged content (a row the reader
 * rejects, or SQLite corruption). Busy, I/O, memory, interrupted or changed-
 * cache failures are false: replacing the cache would not be justified. */
bool mainui_cache_damaged(const MainUICache *cache);
/* Finalize queries and close the connection; NULL is allowed. */
void mainui_cache_close(MainUICache *cache);
/* Temporarily release file handles while retaining query identity and row counts.
 * Caller must prevent paging until resume. Resume refuses changed files so stale
 * counts cannot be combined with a newly published cache; reopen the catalog then.
 * NULL is accepted. Objects remain owned by the caller throughout. */
void mainui_cache_suspend(MainUICache *cache);
bool mainui_cache_resume(MainUICache *cache);
/* Before MainUI's own change to the file that leaves this reader's rows as
 * they were (a game deleted in a folder below), made under its write lock:
 * notes whether the reader is current now, holding no other change. */
void mainui_cache_expect_change(MainUICache *cache);
/* After that change: if the reader was current, takes the file as it is now,
 * reopening it with the file's stamp and data version and forgetting the
 * folder count kept. False, changing nothing, if it was not, so the change
 * found before is still found by mainui_cache_changed(); false, leaving it
 * suspended, if it cannot reopen. */
bool mainui_cache_adopt(MainUICache *cache);
/* Count from the same parent query as pagination; no extra I/O during drawing. */
int mainui_cache_folder_count(const MainUICache *cache);
bool mainui_cache_changed(MainUICache *cache);
/* The games in the folder whose key is parent (an entry's unchanged
 * cache_key) and every folder within it, whose keys start with "<parent>/",
 * each row once, as mainui_catalog_game_count() counts them: not folders, nor
 * names starting with ~. -1 when unavailable: no connection, an external or
 * Search database, a changed file, or a failed or interrupted query, within
 * the reader's query budget. The last folder's result is kept, so asking
 * again for it runs no query, not even to see whether the file changed;
 * another folder is looked for among the last 16 counted successfully on
 * this connection, once the file is seen unchanged, and else counted with
 * the connection's one count statement. Closing or suspending forgets them
 * all. A failure never marks the cache damaged, and is not kept but as the
 * last folder's. */
long long mainui_cache_folder_game_total(MainUICache *cache, const char *parent);
#endif
