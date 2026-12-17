/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_CATALOG_H
#define MAINUI_CATALOG_H
#include "cJSON.h"
#include "catalog/names.h"
#include "core/core.h"
#include "platform/files.h"
#define MAINUI_PATH_MAX 4096
#define MAINUI_SCAN_ENTRY_LIMIT 65536

/* Owned read-only directory model. Entries are invalidated on successful
 * navigation. Failed navigation retains the current screen and selection. */
typedef struct {
    char *label, *path, *extensions, *images;
    /* cache_key is the child ppath key for folders and the DB path for files;
     * artwork is a resolved host path.
     * Both are owned; scanned entries leave them NULL until artwork lookup exists.
     */
    char *cache_key, *artwork;
    /* Owned exact cache spelling; saved identity is independent of host paths. */
    char *stored_path, *stored_image;
    /* An app's description is followed, after its NUL, by its "labelshort"
     * (mainui_entry_label_short()), so a row stays the size it is. */
    char *icon, *icon_selected, *description, *launch;
    /* Raw config spelling is part of stock saved-record identity. */
    char *raw_rompath, *raw_imgpath;
    /* A console's config.json, then after its NUL "flatlist"
     * (mainui_entry_flat()). */
    char *config;
    /* The flags and the console order share one 32-bit word: every list row
     * is one, so this keeps a row the size of its pointers. */
    bool directory : 1, shortname : 1;
    /* hidebios in the console's config.json: its scanned ROM lists leave out
     * files whose names start with "[BIOS]", as stock does. */
    bool hide_bios : 1;
    /* A console whose ROM list is a database another program writes, in
     * Search's format: "externalcache": 1 in its config.json, or Search's own
     * App/Search/data. MainUI reads it and never builds, repairs, scans or
     * removes it. */
    bool external : 1;
    /* A console's "order" in its config.json, a whole number from 0 to
     * MAINUI_ORDER_MAX, plus one; 0 without one. With one, it comes before
     * consoles without, lowest first, ties and the rest by name. Only console
     * pages and Apps are sorted by it. */
    unsigned order : 28;
} MainUIEntry;

#define MAINUI_ORDER_MAX ((1u << 28) - 2)
/* Fifteen pointers and the word above: no bigger, on the device or a host. */
_Static_assert(sizeof(MainUIEntry) == 16 * sizeof(void *), "MainUIEntry grew");

typedef struct {
    MainUIEntry *entries;
    int count;                    /* Total rows, including rows not currently materialized. */
    int loaded, offset, capacity; /* Capacity is used only by directory scans. */
    int folder_count; /* Leading folder rows; excluded only from the displayed counter. */
    struct MainUICache *cache;
    bool cache_fallback;
    /* A console page scanned for this visit by recovery (see
     * mainui_catalog_scan_only()); session snapshots carry it, so folder
     * entry and other rebuilt catalogs in the same visit keep scanning. */
    bool scan_visit;
    char cache_file[MAINUI_PATH_MAX], cache_table[512];
    char title[256];
    char path[MAINUI_PATH_MAX], extensions[1024], images[MAINUI_PATH_MAX];
    bool hide_bios; /* the console's hidebios, for scans of this page */
    bool external;  /* the console's external database (see MainUIEntry) */
    /* A console's ROM list as one list: "flatlist": 1 in its config.json,
     * as read when the consoles were (mainui_entry_flat()), and its cache
     * readable. Every game of its
     * cache, in whichever folder, and no folder (MAINUI_CACHE_FLAT). */
    bool flat;
    MainUIViewport view;
} MainUICatalogPage;

typedef struct {
    MainUICatalogPage pages[MAINUI_STACK_MAX];
    int depth;
    bool case_sensitive;
    MainUINameLookup names;
    MainUICancel cancel;
    char sd[MAINUI_PATH_MAX];
    char error[256];
    /* Set by mainui_catalog_open() when Emu could not be enumerated (open, read
     * or stat failure, or the entry limit). The catalog is then a valid empty
     * Systems page; startup may continue with it. Not set for other failures. */
    bool unreadable;
} MainUICatalog;

/* The console a game belongs to: its label, ROM folder and image folder. */
typedef struct {
    char label[256], rom_root[MAINUI_PATH_MAX], images[MAINUI_PATH_MAX];
} MainUISource;

/* The console of a game by its launcher, as saved with a Favorite or Recent,
 * or as the open console's: one of the catalog's consoles with that launcher,
 * else the launcher's own config.json (an Expert console while Games is
 * open). The ROM must lie in that console's ROM folder. Without a usable
 * launcher, the first console whose ROM folder holds the ROM, as before. */
bool mainui_catalog_source(const MainUICatalog *catalog, const char *rom, const char *launch,
                           MainUISource *out);

/* Release all owned fields and clear the entry; entry must be non-NULL. */
void mainui_entry_close(MainUIEntry *entry);
/* Initialize a zeroed catalog from SD/Emu. Close even after failure. No ROM
 * content is opened and no caches/configs are written. Scan only one level;
 * cache rows load in windows when entering systems.
 */
bool mainui_catalog_open(MainUICatalog *catalog, const char *sd, bool case_sensitive);
/* Expert discovers both RApp ROM-list configs and standalone launchers.
 * An absent optional RApp directory is a successful empty catalog. */
bool mainui_catalog_expert(MainUICatalog *catalog, const char *sd, bool case_sensitive);
/* Discover app config.json entries, ordered as consoles are (see order);
 * launch paths are data, never executed. */
bool mainui_catalog_apps(MainUICatalog *catalog, const char *sd, bool case_sensitive);
/* "flatlist": 1 in a console's config.json, as read when it was found: a
 * byte after its config path's NUL, so that an entry keeps its size. */
bool mainui_entry_flat(const MainUIEntry *entry);
/* An app's "labelshort" in its config.json, for the Apps grid: NULL
 * without one with something besides spaces, tabs and line breaks. */
const char *mainui_entry_label_short(const MainUIEntry *entry);
/* Apps shown as the grid, set once at startup: they are then sorted by the
 * names the grid shows, an app's "labelshort" or else its label. */
void mainui_catalog_apps_shown(bool short_labels);
/* Create/rebuild one derived ROM cache transactionally from root XML when present,
 * otherwise from a filtered ROM-tree scan. Failed imports retain the old cache. */
bool mainui_catalog_build_cache(MainUICatalog *catalog, int system, bool replace);

/* A rebuild asked for from outside MainUI's screens (--rebuild-cache): its
 * outcome, the rows written on success, and why not otherwise. */
typedef enum {
    MAINUI_REBUILD_OK,
    MAINUI_REBUILD_BUSY,
    MAINUI_REBUILD_ERROR,
    MAINUI_REBUILD_CANCELLED
} MainUIRebuildStatus;

typedef struct {
    MainUIRebuildStatus status;
    long long rows;
    char error[256];
    bool unsynced; /* published, but its folder not flushed */
} MainUIRebuild;

/* Rebuild console system's cache (page 0) now, as Refresh roms does, with
 * the same writer, lock and publication, but strictly: busy when another
 * writer holds the lock; never with a pending deletion, which it leaves to
 * MainUI, nor over SQLite's files beside the cache; the new database checked
 * before it replaces the old, which any failure keeps. A missing ROM folder
 * fails; an empty one makes an empty cache. Never for a game collection,
 * Search or a standalone launcher. */
void mainui_catalog_rebuild(MainUICatalog *catalog, int system, MainUIRebuild *out);
/* Whether two consoles sharing a ROM folder would build the same cache:
 * folder, extensions, image folder, saved path prefixes, hidebios and
 * shortname. */
bool mainui_catalog_same_build(const MainUIEntry *a, const MainUIEntry *b);
/* Rebuild a damaged cache without being asked to: as replace, but an
 * unfinished ROM deletion is only recovered, never abandoned. */
bool mainui_catalog_repair_cache(MainUICatalog *catalog, int system);
/* The open console's cache has an unfinished ROM deletion (a journal). */
bool mainui_catalog_deletion_pending(const MainUICatalog *catalog);
/* Delete only one system's derived cache; ROMs and source XML are preserved. */
bool mainui_catalog_remove_cache(MainUICatalog *catalog, int system);
/* Enter a selected system/folder. Files are deliberately not executable here. */
bool mainui_catalog_enter(MainUICatalog *catalog, int index);
/* Browse the console whose ROM root is `root` by scanning its folder instead
 * of its cache on its next entry only (the visit that restores the list): the
 * last step of recovering a cache page that cannot be read. The entry after
 * that tries the cache again. False only when out of memory. */
bool mainui_catalog_scan_only(const char *root);
/* Remove an unconsumed scan-only marker after recovery fails or is cancelled. */
void mainui_catalog_cancel_scan_only(const char *root);
/* The same mark without a log line: a rebuilt catalog continuing a visit
 * that scans (a session snapshot with scan_visit) sets it before entering. */
bool mainui_catalog_keep_scanning(const char *root);
/* After the current page failed to load: true only if its cache content is
 * damaged (see mainui_cache_damaged()), which a rebuild can repair. */
bool mainui_catalog_page_damaged(const MainUICatalog *catalog);
/* The list shows Search's results: a virtual database that neither a rebuild
 * nor a folder scan can reproduce. */
bool mainui_catalog_search_results(const MainUICatalog *catalog);
/* The games in a console's ROM list cache (<console>_cache6.db), counted from
 * the cache as it is, folders and Onion's ~ entries (~Filter and the like)
 * not counted, or -1 when it has none or it cannot be read now. The cache is
 * only read. */
long long mainui_catalog_game_count(const MainUICatalog *catalog, int system);
/* The games in the folder at index on the current ROM list page and every
 * folder within it, from the page's open cache
 * (mainui_cache_folder_game_total()), or -1: on the
 * console page, for a game, a negative index (".."), a page read from the
 * folders, an external or Search database, or a count unavailable now. */
long long mainui_catalog_folder_game_count(MainUICatalog *catalog, int index);
/* The one test for Onion's Search: a console whose ROM root is the SD card's
 * App/Search/data, where Search writes its results database. Its label and
 * launcher are not used: a theme or a config can change those. */
bool mainui_search_root(const char *sd, const char *root);
/* Console `index` of the grid is the Search system (see mainui_search_root). */
bool mainui_catalog_search_system(const MainUICatalog *catalog, int index);
/* Console `index` lists an external database (see MainUIEntry.external),
 * Search's included. */
bool mainui_catalog_external_system(const MainUICatalog *catalog, int index);
/* The open list is such a database's, or a folder in it. */
bool mainui_catalog_external_results(const MainUICatalog *catalog);
/* Borrow one row by absolute index. A later accessor may replace the current
 * 64-row cache window; never retain its pointer across accessor/navigation calls.
 * NULL reports an invalid index; cache read failures also set catalog->error.
 */
MainUIEntry *mainui_catalog_entry(MainUICatalog *catalog, int index);
/* Whether the current page's row index is read already, so that
 * mainui_catalog_entry() reads no cache window for it. */
bool mainui_catalog_entry_loaded(const MainUICatalog *catalog, int index);
/* Owned portable saved-list record for a file/app, or NULL for a folder. */
cJSON *mainui_catalog_record(MainUICatalog *catalog, int index);
bool mainui_catalog_back(MainUICatalog *catalog);
void mainui_catalog_close(MainUICatalog *catalog);
/* Changes whenever any catalog's entries are freed, so a later catalog may
 * reuse their address: a view keyed by that address looks again. */
unsigned mainui_catalog_entries_generation(void);
/* Resolve device SD paths or paths relative to base into a bounded host path.
 * Lexically normalizes . and ..; does not resolve symlinks. */
bool mainui_catalog_path(char out[MAINUI_PATH_MAX], const char *sd, const char *base,
                         const char *value);
#endif
