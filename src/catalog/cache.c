/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/cache.h"
#include "platform/files.h"
#include "platform/timing.h"
#include "sqlite3.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A query may execute at most 20 million SQLite VM instructions. This bounds
 * CPU work for malformed/unindexed inputs, not wall time on slow storage.
 * The initial budget is a host guardrail, not a measured device performance gate.
 */
#define CACHE_QUERY_BUDGET 20000
/* Folder counts kept a connection (mainui_cache_folder_game_total()). */
#define CACHE_COUNTS 16
#define CACHE_PROGRESS_INTERVAL 1000
#define CACHE_MAX_VALUE_BYTES 65536

/* An external database's source console, by launcher directory: its ROM and
 * artwork folders, read from its config.json. */
struct CacheSource {
    char launcher[MAINUI_PATH_MAX], rom_root[MAINUI_PATH_MAX], images[MAINUI_PATH_MAX];
};

struct MainUICache {
    sqlite3 *database;
    sqlite3_stmt *rows;
    char sd_root[MAINUI_PATH_MAX];
    char rom_root[MAINUI_PATH_MAX];
    int total, folders;
    char table[512], parent[MAINUI_PATH_MAX];
    bool sensitive, external, search;
    /* MAINUI_CACHE_FLAT: every game of the table, no folder. */
    bool flat;

    /* An external database's source consoles (see cache_source()),
     * allocated on the first such row. */
    struct CacheSource *sources;
    int source_count, source_next;
    char file[4096];
    MainUIFileStamp stamp;
    int data_version;
    int remaining_query_budget;
    /* Why the last window failed: damaged content (a row the reader rejects,
     * or SQLite corruption), not a busy, I/O, memory or changed-cache error. */
    bool row_rejected, damaged;
    /* The last folder counted (mainui_cache_folder_game_total()): its key, and
     * its games, -1 when unavailable. Kept until another folder is counted or
     * the connection is closed or suspended. */
    char *counted_parent;
    long long counted_games;

    /* Folders counted before on this connection, successfully: by key, the
     * least recently used given up first; and the count's statement, made
     * on the first count. Both go with the connection. */
    struct {
        char *key;
        long long games;
        unsigned used;
    } counts[CACHE_COUNTS];

    unsigned count_clock;
    sqlite3_stmt *count_statement;
    /* Current before MainUI's own change (mainui_cache_expect_change()), so
     * mainui_cache_adopt() may take the file after it. */
    bool expecting;
};

/* The folder counts kept and their statement, as the connection goes. */
static void forget_counts(MainUICache *cache)
{
    free(cache->counted_parent);
    cache->counted_parent = NULL;
    for (int i = 0; i < CACHE_COUNTS; i++) {
        free(cache->counts[i].key);
        cache->counts[i].key = NULL;
    }
    sqlite3_finalize(cache->count_statement);
    cache->count_statement = NULL;
}

static char *duplicate_text(const char *text)
{
    size_t size = strlen(text) + 1;
    char *result = malloc(size);
    if (result) {
        memcpy(result, text, size);
    }
    return result;
}

static int query_budget_exhausted(void *context)
{
    int *budget = context;
    return --*budget <= 0;
}

void mainui_cache_close(MainUICache *cache)
{
    if (!cache) {
        return;
    }
    forget_counts(cache);
    sqlite3_finalize(cache->rows);
    sqlite3_close(cache->database);
    free(cache->sources);
    free(cache);
}

static bool configure_database(sqlite3 *database, int *budget)
{
    sqlite3_limit(database, SQLITE_LIMIT_LENGTH, CACHE_MAX_VALUE_BYTES);
    sqlite3_limit(database, SQLITE_LIMIT_SQL_LENGTH, 16384);
    /* Firmware can resolve an older libsqlite3.so.0 than the build-time SDK.
     * Unsupported optional db_config operations must not reject every cache.
     * The connection remains read-only on every supported runtime. */
#ifdef SQLITE_DBCONFIG_DEFENSIVE
    if (sqlite3_libversion_number() >= 3026000 &&
        sqlite3_db_config(database, SQLITE_DBCONFIG_DEFENSIVE, 1, NULL) != SQLITE_OK) {
        return false;
    }
#endif
#ifdef SQLITE_DBCONFIG_TRUSTED_SCHEMA
    if (sqlite3_libversion_number() >= 3031000 &&
        sqlite3_db_config(database, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, NULL) != SQLITE_OK) {
        return false;
    }
#endif
    if (sqlite3_busy_timeout(database, 100) != SQLITE_OK) {
        return false;
    }

    sqlite3_progress_handler(database, CACHE_PROGRESS_INTERVAL, query_budget_exhausted, budget);
    return sqlite3_exec(database,
                        "PRAGMA query_only=ON; PRAGMA cache_size=-256; PRAGMA temp_store=MEMORY",
                        NULL, NULL, NULL) == SQLITE_OK;
}

static bool configure_reader(MainUICache *cache)
{
    cache->remaining_query_budget = CACHE_QUERY_BUDGET;
    return configure_database(cache->database, &cache->remaining_query_budget);
}

static bool count_rows(MainUICache *cache, const char *table, const char *parent)
{
    sqlite3_stmt *statement = NULL;
    /* %w escapes a double-quoted identifier. Folder keys are bound values, so
     * quotes in system names and folder paths never become executable SQL.
     * Flat: the games in every folder, and no folder. */
    char *sql = cache->flat ? sqlite3_mprintf("SELECT count(*),0 FROM \"%w\" WHERE type=0", table)
                            : sqlite3_mprintf("SELECT count(*),coalesce(sum(type>0),0) FROM "
                                              "\"%w\" WHERE ppath=?1",
                                              table);
    int result =
        sql ? sqlite3_prepare_v2(cache->database, sql, -1, &statement, NULL) : SQLITE_NOMEM;
    sqlite3_free(sql);
    if (result == SQLITE_OK && !cache->flat) {
        result = sqlite3_bind_text(statement, 1, parent, -1, SQLITE_TRANSIENT);
    }
    if (result == SQLITE_OK) {
        result = sqlite3_step(statement);
    }

    sqlite3_int64 count = result == SQLITE_ROW ? sqlite3_column_int64(statement, 0) : -1;
    int folders = result == SQLITE_ROW ? sqlite3_column_int(statement, 1) : 0;
    sqlite3_finalize(statement);
    /* Leave one logical slot for a controller-owned parent row. */
    if (count < 0 || count >= INT_MAX) {
        return false;
    }
    cache->total = (int)count;
    cache->folders = folders;
    return true;
}

static bool prepare_rows(MainUICache *cache, const char *table, const char *parent,
                         bool case_sensitive)
{
    /* disp is authoritative for the displayed name, so it is used unchanged.
     * Do not derive names from filenames on this path. Ordering is by type then
     * name; id stabilizes exact name ties so paging is deterministic. */
    /* Flat: the games of every folder by the same order, ?1 unused. */
    char *sql = sqlite3_mprintf("SELECT disp,path,imgpath,type FROM \"%w\" WHERE %s "
                                "ORDER BY type DESC,disp COLLATE %s,id LIMIT %d OFFSET ?2",
                                table, cache->flat ? "type=0 AND ?1 IS NOT NULL" : "ppath=?1",
                                case_sensitive ? "BINARY" : "NOCASE", MAINUI_CACHE_WINDOW);
    int result =
        sql ? sqlite3_prepare_v2(cache->database, sql, -1, &cache->rows, NULL) : SQLITE_NOMEM;
    sqlite3_free(sql);
    return result == SQLITE_OK &&
           sqlite3_bind_text(cache->rows, 1, parent, -1, SQLITE_TRANSIENT) == SQLITE_OK;
}

/* Refuse WAL databases before SQLite sees them. A WAL reader creates the -shm
 * companion file even on a read-only open, which would write to the user's card;
 * the caller falls back to a directory scan instead. Reading journal mode from
 * the header keeps this behaviour identical whether the linked SQLite was built
 * with WAL support or with SQLITE_OMIT_WAL. Bytes 18 and 19 hold the
 * read/write version; 2 means WAL. A file too short or unreadable here is left
 * for sqlite3_open_v2 to reject. */
bool mainui_cache_is_wal(const char *file)
{
    FILE *input = fopen(file, "rb");
    if (!input) {
        return false;
    }
    unsigned char header[20];
    size_t size = fread(header, 1, sizeof header, input);
    bool failed = ferror(input) != 0;
    fclose(input);
    return !failed && size == sizeof header && !memcmp(header, "SQLite format 3", 16) &&
           (header[18] == 2 || header[19] == 2);
}

bool mainui_cache_readonly_open(sqlite3 **out, const char *file, int *budget)
{
    if (!out || !file || !budget) {
        return false;
    }
    *out = NULL;
    if (mainui_cache_is_wal(file) ||
        sqlite3_open_v2(file, out, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK ||
        !configure_database(*out, budget)) {
        sqlite3_close(*out);
        *out = NULL;
        return false;
    }
    return true;
}

bool mainui_cache_open(MainUICache **out, const char *file, const char *table, const char *parent,
                       const char *sd_root, const char *rom_root, unsigned flags, int *total)
{
    bool case_sensitive = flags & MAINUI_CACHE_CASE_SENSITIVE;
    *out = NULL;
    MainUICache *cache = calloc(1, sizeof *cache);
    if (!cache) {
        return false;
    }
    if (strlen(sd_root) >= sizeof cache->sd_root || strlen(rom_root) >= sizeof cache->rom_root) {
        goto fail;
    }
    if (strlen(table) >= sizeof cache->table || strlen(parent) >= sizeof cache->parent) {
        goto fail;
    }
    strcpy(cache->table, table);
    strcpy(cache->parent, parent);
    cache->sensitive = case_sensitive;
    snprintf(cache->file, sizeof cache->file, "%s", file);
    cache->stamp = mainui_file_stamp(file);
    strcpy(cache->sd_root, sd_root);
    strcpy(cache->rom_root, rom_root);
    cache->external = flags & (MAINUI_CACHE_EXTERNAL | MAINUI_CACHE_SEARCH);
    cache->search = flags & MAINUI_CACHE_SEARCH;
    /* An external database keeps its own folders. */
    cache->flat = (flags & MAINUI_CACHE_FLAT) && !cache->external;

    /* Read-only mode also prevents creation of a missing database. Connections,
     * statements and progress callbacks have one owner; worker handoff follows a join.
     */
    if (mainui_cache_is_wal(file)) {
        goto fail;
    }
    if (sqlite3_open_v2(file, &cache->database, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) !=
        SQLITE_OK) {
        goto fail;
    }
    if (!configure_reader(cache) || !count_rows(cache, table, parent) ||
        !prepare_rows(cache, table, parent, case_sensitive)) {
        goto fail;
    }

    if (mainui_cache_changed(cache)) {
        goto fail;
    }
    *total = cache->total;
    *out = cache;
    return true;

fail:
    fprintf(stderr, "Cache open failed: %s table=%s parent=%s SQLite=%s: %s\n", file, table, parent,
            sqlite3_libversion(),
            cache->database ? sqlite3_errmsg(cache->database) : "allocation/open failure");
    mainui_cache_close(cache);
    return false;
}

void mainui_cache_suspend(MainUICache *cache)
{
    if (cache) {
        forget_counts(cache);
        sqlite3_finalize(cache->rows);
        cache->rows = NULL;
        sqlite3_close(cache->database);
        cache->database = NULL;
    }
}

bool mainui_cache_resume(MainUICache *cache)
{
    if (!cache || cache->database) {
        return true;
    }
    if (!mainui_file_stamp_equal(cache->stamp, mainui_file_stamp(cache->file))) {
        return false;
    }
    bool ok = sqlite3_open_v2(cache->file, &cache->database,
                              SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) == SQLITE_OK &&
              configure_reader(cache) &&
              prepare_rows(cache, cache->table, cache->parent, cache->sensitive);
    cache->data_version = 0;
    if (!ok) {
        mainui_cache_suspend(cache);
    }
    return ok;
}

void mainui_cache_expect_change(MainUICache *cache)
{
    if (cache) {
        cache->expecting = !mainui_cache_changed(cache);
    }
}

bool mainui_cache_adopt(MainUICache *cache)
{
    if (!cache || !cache->expecting) {
        return false;
    }
    cache->expecting = false;
    mainui_cache_suspend(cache);
    cache->stamp = mainui_file_stamp(cache->file);
    return mainui_cache_resume(cache);
}

static const char *text_column(sqlite3_stmt *row, int column)
{
    if (sqlite3_column_type(row, column) != SQLITE_TEXT) {
        return NULL;
    }
    const char *text = (const char *)sqlite3_column_text(row, column);
    int size = sqlite3_column_bytes(row, column);
    /* Reject embedded NULs and overlong values instead of truncating identity. */
    return text && size < MAINUI_PATH_MAX && strlen(text) == (size_t)size ? text : NULL;
}

enum {
    CACHE_SOURCES = 8
};

/* The source console of an external row by its launcher directory: its ROM
 * folder ("" when its config.json has no usable rompath: absolute ROM paths
 * need none) and artwork folder. Read once while among the last
 * CACHE_SOURCES consoles used; NULL when its config.json is unusable. */
static const struct CacheSource *cache_source(MainUICache *cache, const char *directory)
{
    for (int i = 0; i < cache->source_count; i++) {
        if (!strcmp(cache->sources[i].launcher, directory)) {
            return &cache->sources[i];
        }
    }
    if (!cache->sources) {
        cache->sources = calloc(CACHE_SOURCES, sizeof *cache->sources);
        if (!cache->sources) {
            return NULL;
        }
    }
    struct CacheSource *source = &cache->sources[cache->source_next];
    char config[MAINUI_PATH_MAX];
    if (!mainui_catalog_path(config, cache->sd_root, directory, "config.json")) {
        return NULL;
    }
    char *text = mainui_read_text(config, 1024 * 1024);
    cJSON *json = text ? cJSON_Parse(text) : NULL;
    const cJSON *root = cJSON_GetObjectItemCaseSensitive(json, "rompath");
    const cJSON *images = cJSON_GetObjectItemCaseSensitive(json, "imgpath");
    bool ok = mainui_catalog_path(source->images, cache->sd_root, directory,
                                  cJSON_IsString(images) ? images->valuestring : "Imgs");
    if (!cJSON_IsString(root) ||
        !mainui_catalog_path(source->rom_root, cache->sd_root, directory, root->valuestring)) {
        source->rom_root[0] = 0; /* Absolute ROM paths do not need rompath. */
    }
    cJSON_Delete(json);
    free(text);
    if (!ok) {
        source->launcher[0] = 0;
        return NULL;
    }
    snprintf(source->launcher, sizeof source->launcher, "%s", directory);
    cache->source_next = (cache->source_next + 1) % CACHE_SOURCES;
    if (cache->source_count < CACHE_SOURCES) {
        cache->source_count++;
    }
    return source;
}

static bool decode_row(MainUICache *cache, MainUIEntry *entry)
{
    const char *label = text_column(cache->rows, 0);
    const char *path = text_column(cache->rows, 1);
    const char *artwork = text_column(cache->rows, 2);
    int type = sqlite3_column_int(cache->rows, 3);
    char host_path[MAINUI_PATH_MAX];
    char image_path[MAINUI_PATH_MAX] = "";

    /* Stock cache rows use 0 for games and 1 for folders. The patcher's parent
     * row uses 2 but is synthesized by its query, never stored in the cache.
     */
    if (!label || !path || (!*path && !(cache->search && type == 1)) || !artwork ||
        sqlite3_column_type(cache->rows, 3) != SQLITE_INTEGER || (type != 0 && type != 1) ||
        !mainui_catalog_path(host_path, cache->sd_root, cache->rom_root, path) ||
        (*artwork && !mainui_catalog_path(image_path, cache->sd_root, cache->rom_root, artwork))) {
        cache->row_rejected = true;
        return false;
    }

    const char *search_images = "";
    if (cache->external && type == 0) {
        const char *separator = strstr(path, "launch.sh:");
        if (separator) {
            /* The launcher's spelling is copied to the heap: this
             * function's stack is already large. */
            char directory[MAINUI_PATH_MAX];
            size_t length = (size_t)(separator - path) + strlen("launch.sh");
            char *launch = length < MAINUI_PATH_MAX ? malloc(length + 1) : NULL;
            if (!launch) {
                return false;
            }
            memcpy(launch, path, length);
            launch[length] = 0;
            bool resolved = mainui_catalog_path(directory, cache->sd_root, cache->sd_root, launch);
            free(launch);
            if (!resolved) {
                return false;
            }
            entry->launch = duplicate_text(directory);
            char *slash = strrchr(directory, '/');
            if (!entry->launch || !slash) {
                return false;
            }
            *slash = 0;
            const char *rom = path + length + 1;
            const struct CacheSource *source = cache_source(cache, directory);
            if (!source) {
                return false;
            }
            if (*rom == '/') {
                if (!mainui_catalog_path(host_path, cache->sd_root, directory, rom)) {
                    return false;
                }
            }
            else if (!*source->rom_root ||
                     !mainui_catalog_path(host_path, cache->sd_root, source->rom_root, rom)) {
                return false;
            }
            search_images = source->images;
        }
    }
    /* Search owns virtual folders (empty filesystem path, display-label key)
     * and action arguments. Keep action tokens intact for its launch script. */
    if (cache->search && type == 0 &&
        (!strcmp(path, "search") || !strcmp(path, "clear") || !strncmp(path, "setstate:", 9))) {
        snprintf(host_path, sizeof host_path, "%s", path);
    }
    entry->label = duplicate_text(label);
    entry->path = duplicate_text(host_path);
    const char *key = cache->search && type == 1 ? label : path;
    if (!cache->search && type == 1 && path[0] == '/') {
        size_t root = strlen(cache->rom_root);
        if (strncmp(host_path, cache->rom_root, root) || host_path[root] != '/') {
            /* A folder outside the console's ROM folder: damaged content. */
            cache->row_rejected = true;
            return false;
        }
        key = host_path + root + 1;
    }
    entry->cache_key = duplicate_text(key);
    entry->stored_path = duplicate_text(path);
    entry->stored_image = duplicate_text(artwork);
    entry->artwork = duplicate_text(image_path);
    entry->extensions = duplicate_text("");
    entry->images = duplicate_text(search_images);
    entry->directory = type == 1;
    return entry->label && entry->path && entry->cache_key && entry->artwork && entry->extensions &&
           entry->images && entry->stored_path && entry->stored_image;
}

bool mainui_cache_window(MainUICache *cache, int offset, MainUIEntry out[MAINUI_CACHE_WINDOW],
                         int *loaded)
{
    mainui_count_add("cache-windows", 1);
    memset(out, 0, MAINUI_CACHE_WINDOW * sizeof *out);
    *loaded = 0;
    cache->row_rejected = cache->damaged = false;
    if (mainui_cache_changed(cache) || offset < 0 || offset > cache->total) {
        return false;
    }
    cache->remaining_query_budget = CACHE_QUERY_BUDGET;
    sqlite3_reset(cache->rows);
    if (sqlite3_bind_int(cache->rows, 2, offset) != SQLITE_OK) {
        return false;
    }

    int count = 0;
    int result;
    while ((result = sqlite3_step(cache->rows)) == SQLITE_ROW) {
        if (count >= MAINUI_CACHE_WINDOW) {
            goto fail;
        }
        /* Count the row before decoding so partial allocations are owned by
         * this cleanup path even if a later field allocation fails.
         */
        if (!decode_row(cache, &out[count++])) {
            fprintf(
                stderr, "Cache row rejected: %s table=%s row=%d type=%d column-types=%d,%d,%d,%d\n",
                cache->file, cache->table, offset + count - 1, sqlite3_column_int(cache->rows, 3),
                sqlite3_column_type(cache->rows, 0), sqlite3_column_type(cache->rows, 1),
                sqlite3_column_type(cache->rows, 2), sqlite3_column_type(cache->rows, 3));
            cache->damaged = cache->row_rejected;
            goto fail;
        }
    }
    sqlite3_reset(cache->rows);
    int expected = cache->total - offset;
    if (expected > MAINUI_CACHE_WINDOW) {
        expected = MAINUI_CACHE_WINDOW;
    }
    /* Count/query calls don't hold a long read transaction. Detect a shortened
     * result rather than publishing a partial window after an external edit.
     * Same-size external edits require reopening the system for a fresh view.
     */
    if (result != SQLITE_DONE || count != expected) {
        fprintf(stderr, "Cache window failed: %s table=%s result=%d count=%d expected=%d: %s\n",
                cache->file, cache->table, result, count, expected,
                sqlite3_errmsg(cache->database));
        cache->damaged = (result & 0xff) == SQLITE_CORRUPT || (result & 0xff) == SQLITE_NOTADB;
        goto fail;
    }
    *loaded = count;
    return true;

fail:
    sqlite3_reset(cache->rows);
    for (int i = 0; i < count; i++) {
        mainui_entry_close(&out[i]);
    }
    return false;
}

bool mainui_cache_damaged(const MainUICache *cache)
{
    return cache && cache->damaged;
}

int mainui_cache_folder_count(const MainUICache *cache)
{
    return cache->folders;
}

bool mainui_cache_changed(MainUICache *cache)
{
    if (!cache || !cache->database ||
        !mainui_file_stamp_equal(cache->stamp, mainui_file_stamp(cache->file))) {
        return cache != NULL;
    }
    sqlite3_stmt *statement = NULL;
    int version = 0;
    bool ok = sqlite3_prepare_v2(cache->database, "PRAGMA data_version", -1, &statement, NULL) ==
                  SQLITE_OK &&
              sqlite3_step(statement) == SQLITE_ROW;
    if (ok) {
        version = sqlite3_column_int(statement, 0);
    }
    sqlite3_finalize(statement);
    if (!ok) {
        return true;
    }
    if (!cache->data_version) {
        cache->data_version = version;
    }
    return cache->data_version != version;
}

/* A folder's games, by one query of the connection's count statement,
 * reset after it so that no read stays open; -1 when it fails, and then the
 * statement is made again next time. */
static long long count_games(MainUICache *cache, const char *parent)
{
    mainui_count_add("folder-count-queries", 1);
    /* The folder's key, and its descendants' bounds: every key starting
     * with "<key>/" lies from "<key>/" up to "<key>0", '0' following '/'. */
    size_t length = strlen(parent);
    char *below = malloc(length + 2), *beyond = malloc(length + 2);
    if (!below || !beyond) {
        free(below);
        free(beyond);
        return -1;
    }
    memcpy(below, parent, length);
    memcpy(beyond, parent, length);
    below[length] = '/', beyond[length] = '0';
    below[length + 1] = beyond[length + 1] = 0;
    if (!cache->count_statement) {
        /* As mainui_catalog_game_count(): games, not folders, and not Onion's
         * own entries starting with ~, in the folder and every folder within
         * it, each row once. One range of ppath, from the key to its bound,
         * with the keys before "<key>/" in it, such as "<key>-x", left out:
         * the browse index's ppath, type and disp answer it without the rows,
         * and a cache without that index is read through once. */
        char *sql = sqlite3_mprintf("SELECT count(*) FROM \"%w\" WHERE ppath>=?1 AND ppath<?3 AND "
                                    "(ppath=?1 OR ppath>=?2) AND type=0 AND disp NOT GLOB '~*'",
                                    cache->table);
        /* prepare_v2: firmware may have an older SQLite than the SDK. */
        mainui_count_add("folder-count-prepares", 1);
        if (!sql || sqlite3_prepare_v2(cache->database, sql, -1, &cache->count_statement, NULL) !=
                        SQLITE_OK) {
            sqlite3_finalize(cache->count_statement);
            cache->count_statement = NULL;
        }
        sqlite3_free(sql);
    }
    sqlite3_stmt *statement = cache->count_statement;
    long long count = -1;
    cache->remaining_query_budget = CACHE_QUERY_BUDGET;
    if (statement && sqlite3_bind_text(statement, 1, parent, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 2, below, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 3, beyond, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_step(statement) == SQLITE_ROW) {
        count = sqlite3_column_int64(statement, 0);
    }
    if (statement) {
        bool usable = sqlite3_reset(statement) == SQLITE_OK && count >= 0;
        sqlite3_clear_bindings(statement);
        if (!usable) {
            sqlite3_finalize(statement);
            cache->count_statement = NULL;
        }
    }
    free(below);
    free(beyond);
    return count;
}

long long mainui_cache_folder_game_total(MainUICache *cache, const char *parent)
{
    /* External databases and Search's hold other consoles' games, virtual
     * folders and actions: not counted. */
    if (!cache || !parent || !cache->database || cache->external || cache->search) {
        return -1;
    }
    /* The folder still selected: no I/O at all, failed or not. */
    if (cache->counted_parent && !strcmp(cache->counted_parent, parent)) {
        return cache->counted_games;
    }
    long long count = -1;
    /* A changed file is left to the next window to notice; the count is only
     * not given, and none kept is trusted. Nothing here marks the cache
     * damaged or starts a repair. */
    if (mainui_cache_changed(cache)) {
        for (int i = 0; i < CACHE_COUNTS; i++) {
            free(cache->counts[i].key);
            cache->counts[i].key = NULL;
        }
    }
    else {
        int found = -1, free_slot = -1, oldest = 0;
        for (int i = 0; i < CACHE_COUNTS; i++) {
            if (!cache->counts[i].key) {
                free_slot = free_slot < 0 ? i : free_slot;
            }
            else if (!strcmp(cache->counts[i].key, parent)) {
                found = i;
            }
            else if (cache->counts[i].used < cache->counts[oldest].used ||
                     !cache->counts[oldest].key) {
                oldest = i;
            }
        }
        if (found >= 0) {
            count = cache->counts[found].games;
            cache->counts[found].used = ++cache->count_clock;
        }
        else if ((count = count_games(cache, parent)) >= 0) {
            /* Kept only when it worked: a failure is tried again later. */
            int slot = free_slot >= 0 ? free_slot : oldest;
            char *key = duplicate_text(parent);
            if (key) {
                free(cache->counts[slot].key);
                cache->counts[slot].key = key;
                cache->counts[slot].games = count;
                cache->counts[slot].used = ++cache->count_clock;
            }
        }
    }
    /* Kept failed too, so idle frames do not query again; without memory
     * for the key, the next frame tries again. */
    char *key = duplicate_text(parent);
    if (key) {
        free(cache->counted_parent);
        cache->counted_parent = key;
        cache->counted_games = count;
    }
    return count;
}
