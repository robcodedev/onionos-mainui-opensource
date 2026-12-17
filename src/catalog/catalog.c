/* SPDX-License-Identifier: GPL-3.0-only */
#include "catalog/catalog.h"
#include "cJSON.h"
#include "catalog/cache.h"
#include "catalog/delete.h"
#include "catalog/gamelist.h"
#include "catalog/pinyin.h"
#include "platform/timing.h"
#include "sqlite3.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static bool search_database(const MainUICatalog *, const char *);

static char *duplicate_text(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) {
        memcpy(p, s, n);
    }
    return p;
}

static int compare_text(const char *a, const char *b, bool sensitive)
{
    if (sensitive) {
        return strcmp(a, b);
    }
    while (*a && *b) {
        int x = tolower((unsigned char)*a++), y = tolower((unsigned char)*b++);
        if (x != y) {
            return x - y;
        }
    }
    return (unsigned char)*a - (unsigned char)*b;
}

bool mainui_catalog_path(char out[MAINUI_PATH_MAX], const char *sd, const char *base,
                         const char *value)
{
    char raw[MAINUI_PATH_MAX];
    int n;
    if (!strncmp(value, "/mnt/SDCARD/", 12)) {
        n = snprintf(raw, sizeof raw, "%s/%s", sd, value + 12);
    }
    else if (!strcmp(value, "/mnt/SDCARD")) {
        n = snprintf(raw, sizeof raw, "%s", sd);
    }
    else if (*value == '/' || *value == '\\' || (strlen(value) > 1 && value[1] == ':')) {
        n = snprintf(raw, sizeof raw, "%s", value);
    }
    else {
        n = snprintf(raw, sizeof raw, "%s/%s", base, value);
    }
    if (n < 0 || n >= (int)sizeof raw) {
        return false;
    }
    for (char *p = raw; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    /* Reject paths whose meaning depends on process state. */
    if (strlen(raw) > 1 && raw[1] == ':' && raw[2] != '/') {
        return false;
    }
    /* Preserve absolute roots and unresolved leading .. for relative paths. */
    size_t length = 0, count = 0;
    /* Every offset fits within the bounded 4096-byte normalized path. */
    uint16_t starts[MAINUI_PATH_MAX / 2];
    bool absolute = raw[0] == '/' || (strlen(raw) > 2 && raw[1] == ':');
    char *p = raw;
    if (raw[0] == '/') {
        out[length++] = *p++;
    }
    else if (strlen(raw) > 2 && raw[1] == ':') {
        out[length++] = *p++;
        out[length++] = *p++;
        out[length++] = '/';
        if (*p == '/') {
            p++;
        }
    }
    while (*p) {
        while (*p == '/') {
            p++;
        }
        char *part = p;
        while (*p && *p != '/') {
            p++;
        }
        size_t size = (size_t)(p - part);
        if (!size || (size == 1 && part[0] == '.')) {
            continue;
        }
        if (size == 2 && !strncmp(part, "..", 2)) {
            if (count && strcmp(out + starts[count - 1], "..")) {
                length = starts[--count];
                if (length && out[length - 1] == '/' &&
                    length > (absolute ? (raw[1] == ':' ? 3u : 1u) : 0u)) {
                    length--;
                }
                out[length] = 0;
                continue;
            }
            if (absolute) {
                continue;
            }
        }
        if (length && out[length - 1] != '/') {
            out[length++] = '/';
        }
        starts[count++] = length;
        memcpy(out + length, part, size);
        length += size;
        out[length] = 0;
    }
    if (!length) {
        out[length++] = '.';
    }
    out[length] = 0;
    return true;
}

/* Entry fields always use the default C allocator, regardless of their source. */
void mainui_entry_close(MainUIEntry *entry)
{
    free(entry->raw_rompath);
    free(entry->raw_imgpath);
    free(entry->config);
    free(entry->label);
    free(entry->path);
    free(entry->extensions);
    free(entry->images);
    free(entry->stored_path);
    free(entry->stored_image);
    free(entry->cache_key);
    free(entry->artwork);
    free(entry->icon);
    free(entry->icon_selected);
    free(entry->description);
    free(entry->launch);
    *entry = (MainUIEntry){0};
}

/* Counts every release of a page's entries, on any thread. */
static atomic_uint entries_freed;

unsigned mainui_catalog_entries_generation(void)
{
    return atomic_load(&entries_freed);
}

static void close_page(MainUICatalogPage *page)
{
    for (int i = 0; i < page->loaded; i++) {
        mainui_entry_close(&page->entries[i]);
    }
    mainui_cache_close(page->cache);
    free(page->entries);
    atomic_fetch_add(&entries_freed, 1);
    *page = (MainUICatalogPage){0};
}

void mainui_catalog_close(MainUICatalog *catalog)
{
    mainui_names_close(&catalog->names);
    for (int i = 0; i < MAINUI_STACK_MAX; i++) {
        close_page(&catalog->pages[i]);
    }
}

static bool add(MainUICatalogPage *page, const char *label, const char *path, bool directory,
                const char *extensions, const char *images)
{
    if (page->count >= MAINUI_SCAN_ENTRY_LIMIT) {
        return false;
    }
    MainUIEntry e = {.label = duplicate_text(label),
                     .path = duplicate_text(path),
                     .extensions = duplicate_text(extensions),
                     .images = duplicate_text(images),
                     .directory = directory};
    if (!e.label || !e.path || !e.extensions || !e.images) {
        mainui_entry_close(&e);
        return false;
    }
    if (page->count == page->capacity) {
        int capacity = page->capacity ? page->capacity * 2 : 32;
        if (capacity > MAINUI_SCAN_ENTRY_LIMIT) {
            capacity = MAINUI_SCAN_ENTRY_LIMIT;
        }
        MainUIEntry *entries = realloc(page->entries, (size_t)capacity * sizeof e);
        if (!entries) {
            mainui_entry_close(&e);
            return false;
        }
        page->entries = entries;
        page->capacity = capacity;
    }
    page->entries[page->count++] = e;
    if (directory) {
        page->folder_count++;
    }
    page->loaded = page->count;
    return true;
}

static const char *string(const cJSON *o, const char *key, const char *fallback)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) ? v->valuestring : fallback;
}

static cJSON *read_config(const char *path, bool *read_failed)
{
    errno = 0;
    char *data = mainui_read_text(path, 1024 * 1024);
    /* Only resource exhaustion fails the whole scan, so the previous screen
     * stays. A single unreadable config (EIO, EACCES, EISDIR, ...) just hides
     * its console; at startup there is no previous screen to keep. */
    int error = errno;
    *read_failed = !data && (error == ENOMEM || error == EMFILE || error == ENFILE);
    if (!data && !*read_failed && error != ENOENT) {
        fprintf(stderr, "Skipping console with unreadable %s: %s\n", path, strerror(error));
    }
    errno = 0;
    cJSON *json = data ? cJSON_ParseWithOpts(data, NULL, true) : NULL;
    if (data && !json && errno == ENOMEM) {
        *read_failed = true;
    }
    free(data);
    return json;
}

/* True when name contains part, ignoring case. */
static bool contains_text(const char *name, const char *part)
{
    size_t n = strlen(part);
    for (; *name; name++) {
        size_t i = 0;
        while (i < n && name[i] &&
               tolower((unsigned char)name[i]) == tolower((unsigned char)part[i])) {
            i++;
        }
        if (i == n) {
            return true;
        }
    }
    return false;
}

/* An empty extlist lists every file with an extension, as in stock, except
 * the files MainUI and Onion keep beside the ROMs: the game lists, the ROM
 * list caches with their build, journal and deletion files, and the copy of
 * a ROM held while it is deleted. */
/* Neo Geo's BIOS, which stock always leaves out of a ROM list: neogeo.zip,
 * in any case. The first letter is checked first, so other names cost one
 * comparison. */
static bool neogeo_bios(const char *name)
{
    return (name[0] == 'n' || name[0] == 'N') && !strcasecmp(name, "neogeo.zip");
}

static bool allowed(const char *name, const char *extensions)
{
    const char *ext = strrchr(name, '.');
    if (!*extensions) {
        return ext && compare_text(name, "miyoogamelist.xml", false) &&
               compare_text(name, "gamelist.xml", false) &&
               !(contains_text(name, "_cache") && contains_text(name, ".db")) &&
               !contains_text(name, ".mainui-delete");
    }
    if (!ext) {
        return false;
    }
    ext++;
    while (*extensions) {
        const char *end = strchr(extensions, '|');
        size_t n = end ? (size_t)(end - extensions) : strlen(extensions);
        if (n == strlen(ext)) {
            size_t i = 0;
            while (i < n &&
                   tolower((unsigned char)ext[i]) == tolower((unsigned char)extensions[i])) {
                i++;
            }
            if (i == n) {
                return true;
            }
        }
        if (!end) {
            break;
        }
        extensions = end + 1;
    }
    return false;
}

/* As stock: a ROM ending in .bin is hidden when the .cue of the same name is
 * beside it, as the cue is what starts the game. Spelled as stock checks it,
 * with a lowercase .bin and .cue. Unlike stock, only when the extlist lists
 * that .cue: with extlist "bin" stock hides the .bin and lists no .cue, so
 * the game disappears. Only a regular file counts, as the scan lists only
 * those: a folder or link named X.cue would hide the .bin and list nothing.
 * `cue` receives the cue's path. */
static bool cue_beside(const char *path, const char *extensions, char cue[MAINUI_PATH_MAX])
{
    size_t length = strlen(path);
    if (length < 4 || length >= MAINUI_PATH_MAX || strcmp(path + length - 4, ".bin") ||
        !allowed("game.cue", extensions)) {
        return false;
    }
    memcpy(cue, path, length - 4);
    memcpy(cue + length - 4, ".cue", 5);
    struct stat info;
    return lstat(cue, &info) == 0 && S_ISREG(info.st_mode);
}

typedef struct {
    char path[MAINUI_PATH_MAX], config[MAINUI_PATH_MAX], roms[MAINUI_PATH_MAX];
    char images[MAINUI_PATH_MAX], launch[MAINUI_PATH_MAX], resolved[MAINUI_PATH_MAX];
    char label[MAINUI_PATH_MAX];
} ScanScratch;

/* A single entry that cannot be represented is skipped, never the whole scan:
 * one bad console, app or file name must not hide everything else. Only
 * resource failures (allocation, entry limit) still fail the scan. */
static bool skip_entry(const char *where, const char *name, const char *reason)
{
    fprintf(stderr, "Skipping %.200s/%.200s: %s\n", where, name, reason);
    return true;
}

static bool visit(MainUICatalogPage *page, const char *sd, const char *name, bool directory,
                  int mode, ScanScratch *scratch)
{
    if (*name == '.') {
        return true;
    }
    /* Backslash is a path separator in configs; a name containing one would
     * resolve elsewhere. FAT forbids it, so this only happens on host disks. */
    if (strchr(name, '\\')) {
        return skip_entry(page->path, name, "name contains a backslash");
    }
    if (!mainui_catalog_path(scratch->path, sd, page->path, name)) {
        return skip_entry(page->path, name, "path too long");
    }
    if (mode) {
        if (!directory) {
            return true;
        }
        if (!mainui_catalog_path(scratch->config, sd, scratch->path, "config.json")) {
            return skip_entry(page->path, name, "path too long");
        }
        bool read_failed;
        cJSON *json = read_config(scratch->config, &read_failed);
        if (read_failed) {
            return false;
        }
        const char *rompath = string(json, "rompath", "");
        /* Expert also contains standalone launchers: those without a rompath.
         * An empty extlist is a ROM list of every file, as in Games. */
        bool direct = mode == 2 || (mode == 3 && !*rompath);
        const cJSON *hidden = cJSON_GetObjectItemCaseSensitive(json, "hide");
        if (!cJSON_IsObject(json) || !(direct ? *string(json, "launch", "") : *rompath) ||
            cJSON_IsTrue(hidden) || (cJSON_IsNumber(hidden) && hidden->valueint)) {
            cJSON_Delete(json);
            return true;
        }
        const char *icon = string(json, "icon", "");
        const char *selected = string(json, "iconsel", icon);
        /* Validate every configured path before adding the row. */
        const char *invalid = NULL;
        if (!mainui_catalog_path(scratch->roms, sd, scratch->path,
                                 direct ? string(json, "launch", "") : rompath) ||
            !mainui_catalog_path(scratch->images, sd, scratch->path,
                                 string(json, "imgpath", "Imgs")) ||
            !mainui_catalog_path(scratch->launch, sd, scratch->path,
                                 string(json, "launch", "launch.sh"))) {
            invalid = "unusable rompath, launch or imgpath";
        }
        else if ((*icon && !mainui_catalog_path(scratch->resolved, sd, scratch->path, icon)) ||
                 (*selected &&
                  !mainui_catalog_path(scratch->resolved, sd, scratch->path, selected))) {
            invalid = "unusable icon or iconsel";
        }
        else if (strlen(string(json, "extlist", "")) >= sizeof page->extensions) {
            invalid = "extlist too long";
        }
        if (invalid) {
            cJSON_Delete(json);
            return skip_entry(page->path, name, invalid);
        }
        if (!direct && !mainui_path_within(scratch->roms, sd)) {
            cJSON_Delete(json);
            return true; /* Ignore configs that escape the SD card. */
        }
        bool ok = add(page, string(json, "label", name), scratch->roms, !direct,
                      string(json, "extlist", ""), scratch->images);
        if (ok) {
            MainUIEntry *entry = &page->entries[page->count - 1];
            const cJSON *shortname = cJSON_GetObjectItemCaseSensitive(json, "shortname");
            entry->raw_rompath = duplicate_text(rompath);
            entry->raw_imgpath = duplicate_text(string(json, "imgpath", "Imgs"));
            /* The config path, then after its NUL a byte for "flatlist":
             * exactly 1, as "externalcache" (mainui_entry_flat()), so a
             * console's entry keeps its size. */
            const cJSON *flat = cJSON_GetObjectItemCaseSensitive(json, "flatlist");
            size_t config_length = strlen(scratch->config) + 1;
            entry->config = malloc(config_length + 1);
            if (entry->config) {
                memcpy(entry->config, scratch->config, config_length);
                entry->config[config_length] = cJSON_IsNumber(flat) && flat->valuedouble == 1;
            }
            entry->shortname = cJSON_IsNumber(shortname) && shortname->valueint != 0;
            const cJSON *hidebios = cJSON_GetObjectItemCaseSensitive(json, "hidebios");
            entry->hide_bios = cJSON_IsNumber(hidebios) && hidebios->valueint != 0;
            /* A whole number from 0 to MAINUI_ORDER_MAX; anything else is
             * no order. */
            const cJSON *order = cJSON_GetObjectItemCaseSensitive(json, "order");
            entry->order = cJSON_IsNumber(order) && order->valuedouble >= 0 &&
                                   order->valuedouble <= MAINUI_ORDER_MAX &&
                                   order->valuedouble == (double)(unsigned)order->valuedouble
                               ? (unsigned)order->valuedouble + 1
                               : 0;
            /* Exactly 1; anything else is an ordinary console. Search's own
             * folder needs no setting, as before. */
            const cJSON *external = cJSON_GetObjectItemCaseSensitive(json, "externalcache");
            entry->external = (cJSON_IsNumber(external) && external->valuedouble == 1) ||
                              mainui_search_root(sd, entry->path);
            entry->launch = duplicate_text(scratch->launch);
            if (!entry->config || !entry->raw_rompath || !entry->raw_imgpath || !entry->launch) {
                ok = false;
            }
            if (direct) {
                /* The description, then "labelshort" after its NUL: a
                 * string with something besides spaces, tabs and line
                 * breaks, else nothing, and the label stands for it. */
                const char *text = string(json, "description", "");
                const char *brief = string(json, "labelshort", "");
                brief = brief[strspn(brief, " \t\r\n")] ? brief : "";
                size_t length = strlen(text) + 1, more = strlen(brief) + 1;
                entry->description = malloc(length + more);
                if (entry->description) {
                    memcpy(entry->description, text, length);
                    memcpy(entry->description + length, brief, more);
                }
                else {
                    ok = false;
                }
            }
            if (*icon && mainui_catalog_path(scratch->resolved, sd, scratch->path, icon)) {
                entry->icon = duplicate_text(scratch->resolved);
            }
            if (*selected && mainui_catalog_path(scratch->resolved, sd, scratch->path, selected)) {
                entry->icon_selected = duplicate_text(scratch->resolved);
            }
            if ((*icon && !entry->icon) || (*selected && !entry->icon_selected)) {
                ok = false;
            }
        }
        cJSON_Delete(json);
        return ok;
    }
    /* Box art, manuals and Game Info's media (covers, 3D boxes, screenshots
     * and videos) live beside the ROMs; none of these folders is a ROM folder.
     * Names are matched without regard to case. */
    if (directory && (!compare_text(name, "Imgs", false) || !compare_text(name, "Manuals", false) ||
                      !compare_text(name, "media", false) ||
                      !compare_text(scratch->path, page->images, false))) {
        return true;
    }
    /* As stock: with hidebios, a file whose name starts with "[BIOS]" (as
     * spelled, in any extension) is no game, nor neogeo.zip ever. */
    if (!directory &&
        ((page->hide_bios && !strncmp(name, "[BIOS]", 6)) || !allowed(name, page->extensions) ||
         neogeo_bios(name) || cue_beside(scratch->path, page->extensions, scratch->resolved))) {
        return true;
    }
    snprintf(scratch->label, sizeof scratch->label, "%s", name);
    if (!directory) {
        char *dot = strrchr(scratch->label, '.');
        if (dot) {
            *dot = 0;
        }
    }
    return add(page, scratch->label, scratch->path, directory, page->extensions, page->images);
}

static int order(const void *a, const void *b, bool sensitive)
{
    const MainUIEntry *x = a, *y = b;
    if (x->directory != y->directory) {
        return x->directory ? -1 : 1;
    }
    int n = compare_text(x->label, y->label, sensitive);
    return n ? n : strcmp(x->path, y->path);
}

static int order_nocase(const void *a, const void *b)
{
    return order(a, b, false);
}

/* Games' and Expert's consoles, and Apps: those with an "order" first,
 * lowest first, then as any list, by name; in the Apps grid by the name it
 * shows (shown). ROM lists never use this. */
static int console_order(const void *a, const void *b, bool sensitive, bool shown)
{
    const MainUIEntry *x = a, *y = b;
    if (!x->order != !y->order) {
        return x->order ? -1 : 1;
    }
    if (x->order != y->order) {
        return x->order < y->order ? -1 : 1;
    }
    if (shown) {
        const char *p = mainui_entry_label_short(x), *q = mainui_entry_label_short(y);
        int n = compare_text(p ? p : x->label, q ? q : y->label, sensitive);
        if (n) {
            return n;
        }
    }
    return order(a, b, sensitive);
}

static int shown_nocase(const void *a, const void *b)
{
    return console_order(a, b, false, true);
}

static int shown_case(const void *a, const void *b)
{
    return console_order(a, b, true, true);
}

static int console_nocase(const void *a, const void *b)
{
    return console_order(a, b, false, false);
}

static int console_case(const void *a, const void *b)
{
    return console_order(a, b, true, false);
}

bool mainui_entry_flat(const MainUIEntry *entry)
{
    return entry && entry->config && entry->config[strlen(entry->config) + 1] == 1;
}

const char *mainui_entry_label_short(const MainUIEntry *entry)
{
    if (!entry || !entry->description) {
        return NULL;
    }
    const char *brief = entry->description + strlen(entry->description) + 1;
    return *brief ? brief : NULL;
}

/* Apps sorted by the names the grid shows; set once, before any is read. */
static bool apps_by_short_label;

void mainui_catalog_apps_shown(bool short_labels)
{
    apps_by_short_label = short_labels;
}

static int order_case(const void *a, const void *b)
{
    return order(a, b, true);
}

/* Why a scan stopped. Only filesystem enumeration failures and the entry limit
 * are classified; allocation, path and cancel failures stay SCAN_OTHER. */
typedef enum {
    SCAN_OTHER,
    SCAN_OPEN,
    SCAN_READ,
    SCAN_STAT,
    SCAN_LIMIT,
    SCAN_LINK
} ScanFailure;

typedef struct {
    ScanFailure kind;
    int error;
    char name[256];
} ScanResult;

static bool scan_directory(MainUICatalogPage *page, const char *sd, int mode, bool sensitive,
                           MainUICancel cancel, ScanResult *result)
{
    *result = (ScanResult){SCAN_OTHER, 0, ""};
    ScanScratch *scratch = malloc(sizeof *scratch);
    if (!scratch) {
        free(scratch);
        return false;
    }
    bool ok = true;
    /* The scanned folder itself must not be a link either (Emu, App, RApp;
     * ROM roots are checked separately with their ancestors). */
    struct stat self;
    if (lstat(page->path, &self) == 0 && S_ISLNK(self.st_mode)) {
        *result = (ScanResult){SCAN_LINK, 0, ""};
        free(scratch);
        return false;
    }
    DIR *dir = opendir(page->path);
    if (!dir) {
        *result = (ScanResult){SCAN_OPEN, errno, ""};
        free(scratch);
        return false;
    }
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) {
            ok = errno == 0;
            if (!ok) {
                *result = (ScanResult){SCAN_READ, errno, ""};
            }
            break;
        }
        if (mainui_cancelled(cancel)) {
            ok = false;
            break;
        }
        bool directory;
        if (entry->d_type == DT_DIR || entry->d_type == DT_REG) {
            directory = entry->d_type == DT_DIR;
        }
        else if (entry->d_type != DT_UNKNOWN) {
            /* Symlinks, FIFOs and devices are never listed. Following a link
             * could leave the ROM tree; FAT has none of these anyway. */
            continue;
        }
        else {
            /* Classify without following links. */
            char path[MAINUI_PATH_MAX];
            struct stat info;
            if (!mainui_catalog_path(path, sd, page->path, entry->d_name)) {
                ok = false;
                break;
            }
            if (lstat(path, &info)) {
                if (errno == ENOENT) {
                    continue; /* Removed while scanning. */
                }
                *result = (ScanResult){SCAN_STAT, errno, ""};
                snprintf(result->name, sizeof result->name, "%s", entry->d_name);
                ok = false;
                break;
            }
            if (!S_ISDIR(info.st_mode) && !S_ISREG(info.st_mode)) {
                continue;
            }
            directory = S_ISDIR(info.st_mode);
        }
        if (!visit(page, sd, entry->d_name, directory, mode, scratch)) {
            if (page->count >= MAINUI_SCAN_ENTRY_LIMIT) {
                result->kind = SCAN_LIMIT;
            }
            ok = false;
            break;
        }
    }
    closedir(dir);
    /* Consoles and apps by their "order", then by name; ROM folders by
     * name. */
    if (ok && page->count > 1) {
        qsort(page->entries, (size_t)page->count, sizeof *page->entries,
              mode == 2 && apps_by_short_label ? (sensitive ? shown_case : shown_nocase)
              : mode                           ? (sensitive ? console_case : console_nocase)
                                               : (sensitive ? order_case : order_nocase));
    }
    free(scratch);
    return ok;
}

static bool scan_result(MainUICatalogPage *page, const char *sd, int mode, bool sensitive,
                        MainUICancel cancel, ScanResult *result)
{
    struct timespec start = mainui_timing_start();
    bool ok = scan_directory(page, sd, mode, sensitive, cancel, result);
    mainui_timing_finish("scan-ms", start);
    return ok;
}

static bool scan(MainUICatalogPage *page, const char *sd, int mode, bool sensitive,
                 MainUICancel cancel)
{
    ScanResult result;
    return scan_result(page, sd, mode, sensitive, cancel, &result);
}

static bool open_systems(MainUICatalog *catalog, const char *sd, bool sensitive)
{
    catalog->case_sensitive = sensitive;
    if (!mainui_catalog_path(catalog->sd, sd, sd, ".")) {
        return false;
    }
    MainUICatalogPage *page = &catalog->pages[0];
    strcpy(page->title, "Systems");
    if (!mainui_catalog_path(page->path, sd, sd, "Emu")) {
        return false;
    }
    struct stat info;
    /* lstat: a dangling symlink is not "absent"; the scan rejects links. */
    if (lstat(page->path, &info) && errno == ENOENT) {
        return true;
    }
    ScanResult result;
    if (!scan_result(page, catalog->sd, true, sensitive, catalog->cancel, &result)) {
        switch (result.kind) {
        case SCAN_OPEN:
        case SCAN_READ:
            snprintf(catalog->error, sizeof catalog->error, "Cannot %s systems folder Emu: %s",
                     result.kind == SCAN_OPEN ? "open" : "read", strerror(result.error));
            break;
        case SCAN_STAT:
            snprintf(catalog->error, sizeof catalog->error, "Cannot stat Emu/%.100s: %s",
                     result.name, strerror(result.error));
            break;
        case SCAN_LIMIT:
            snprintf(catalog->error, sizeof catalog->error,
                     "Systems folder Emu has more than %d entries", MAINUI_SCAN_ENTRY_LIMIT);
            break;
        case SCAN_LINK:
            snprintf(catalog->error, sizeof catalog->error,
                     "Systems folder Emu is a symlink, which is not followed");
            break;
        default:
            snprintf(catalog->error, sizeof catalog->error, "Cannot read systems (Emu)");
            break;
        }
        if (result.kind != SCAN_OTHER) {
            /* Unusable Emu: leave an empty Systems page so startup can continue;
             * opening Games again reads it again. */
            catalog->unreadable = true;
            char title[sizeof page->title], path[sizeof page->path];
            memcpy(title, page->title, sizeof title);
            memcpy(path, page->path, sizeof path);
            close_page(page);
            memcpy(page->title, title, sizeof title);
            memcpy(page->path, path, sizeof path);
        }
        return false;
    }
    return true;
}

bool mainui_catalog_open(MainUICatalog *catalog, const char *sd, bool sensitive)
{
    struct timespec start = mainui_timing_start();
    bool ok = open_systems(catalog, sd, sensitive);
    mainui_timing_finish("discover-ms", start);
    return ok;
}

static bool optional_unmeasured(MainUICatalog *catalog, const char *sd, bool sensitive,
                                const char *directory, const char *title, int mode)
{
    catalog->case_sensitive = sensitive;
    if (!mainui_catalog_path(catalog->sd, sd, sd, ".")) {
        return false;
    }
    MainUICatalogPage *page = &catalog->pages[0];
    snprintf(page->title, sizeof page->title, "%s", title);
    if (!mainui_catalog_path(page->path, sd, sd, directory)) {
        return false;
    }
    struct stat info;
    /* lstat: a dangling symlink is not "absent"; the scan rejects links. */
    if (lstat(page->path, &info) && errno == ENOENT) {
        return true;
    }
    ScanResult result;
    if (!scan_result(page, catalog->sd, mode, sensitive, catalog->cancel, &result)) {
        snprintf(catalog->error, sizeof catalog->error,
                 result.kind == SCAN_LINK ? "%s is a symlink, which is not followed"
                                          : "Cannot read %s directory",
                 directory);
        return false;
    }
    return true;
}

/* Apps or Expert: list the folder and read each config, timed together. */
static bool optional_catalog(MainUICatalog *catalog, const char *sd, bool sensitive,
                             const char *directory, const char *title, int mode)
{
    struct timespec start = mainui_timing_start();
    bool ok = optional_unmeasured(catalog, sd, sensitive, directory, title, mode);
    mainui_timing_finish("discover-ms", start);
    return ok;
}

/* Apps are ordered as consoles are: those with an "order" first, lowest
 * first, then by name. */
bool mainui_catalog_apps(MainUICatalog *catalog, const char *sd, bool sensitive)
{
    return optional_catalog(catalog, sd, sensitive, "App", "Apps", 2);
}

bool mainui_catalog_expert(MainUICatalog *catalog, const char *sd, bool sensitive)
{
    return optional_catalog(catalog, sd, sensitive, "RApp", "Expert", 3);
}

MainUIEntry *mainui_catalog_entry(MainUICatalog *catalog, int index)
{
    MainUICatalogPage *page = &catalog->pages[catalog->depth];
    if (index < 0 || index >= page->count) {
        return NULL;
    }
    if (page->cache && (index < page->offset || index >= page->offset + page->loaded)) {
        MainUIEntry rows[MAINUI_CACHE_WINDOW];
        int loaded = 0, offset = (index / MAINUI_CACHE_WINDOW) * MAINUI_CACHE_WINDOW;
        if (!mainui_cache_window(page->cache, offset, rows, &loaded)) {
            strcpy(catalog->error,
                   "Cannot read cache page; return to Systems and reopen to refresh");
            return NULL;
        }
        MainUIEntry *entries = malloc(sizeof rows);
        if (!entries) {
            for (int i = 0; i < loaded; i++) {
                mainui_entry_close(&rows[i]);
            }
            strcpy(catalog->error, "Cannot allocate cache window");
            return NULL;
        }
        /* Publish only a completely decoded replacement. Until this point the
         * previous window remains usable on I/O or allocation failure.
         */
        memcpy(entries, rows, sizeof rows);
        for (int i = 0; i < page->loaded; i++) {
            mainui_entry_close(&page->entries[i]);
        }
        free(page->entries);
        atomic_fetch_add(&entries_freed, 1);
        page->entries = entries;
        page->loaded = loaded;
        page->offset = offset;
    }
    return &page->entries[index - page->offset];
}

bool mainui_catalog_entry_loaded(const MainUICatalog *catalog, int index)
{
    const MainUICatalogPage *page = &catalog->pages[catalog->depth];
    return index >= 0 && index < page->count &&
           (!page->cache || (index >= page->offset && index < page->offset + page->loaded));
}

static bool path_exists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

static const char *portable_path(char out[MAINUI_PATH_MAX], const char *sd, const char *host);

/* Build a persistent prefix without normalizing the config's spelling. */
static bool saved_prefix(char out[MAINUI_PATH_MAX], const MainUICatalog *catalog,
                         const MainUIEntry *system, const char *raw)
{
    if (!raw || !system->config) {
        return false;
    }
    char directory[MAINUI_PATH_MAX], portable[MAINUI_PATH_MAX];
    snprintf(directory, sizeof directory, "%s", system->config);
    char *slash = strrchr(directory, '/');
    if (!slash) {
        return false;
    }
    *slash = 0;
    const char *base = portable_path(portable, catalog->sd, directory);
    if (!*base && *raw != '/') {
        return false;
    }
    int n = snprintf(out, MAINUI_PATH_MAX, "%s%s%s", *raw == '/' ? "" : base,
                     *raw == '/' ? "" : "/", raw);
    return n >= 0 && n < MAINUI_PATH_MAX;
}

/* Cache rows carry stock saved identities. Recursion is bounded and each folder
 * releases its decoded entries before returning. ROM files are never opened.
 * A folder gets a row only when a ROM matching the console's extlist (any
 * file when it is empty) lies somewhere below it, so game data folders (a ScummVM game's AUDIO or
 * DRIVERS, a port's data) and empty folders are not listed; *found counts
 * the ROMs added below path. Its row is added after its subtree. */
static bool cache_scan(sqlite3_stmt *insert, MainUICatalog *catalog, const char *root,
                       const char *path, const char *extensions, const char *images, bool hide_bios,
                       int depth, int *count, int *found, bool shortname, const char *rom_prefix,
                       const char *image_prefix, char scratch[4][MAINUI_PATH_MAX])
{
    if (depth >= MAINUI_STACK_MAX || mainui_cancelled(catalog->cancel)) {
        return false;
    }
    MainUICatalogPage *page = calloc(1, sizeof *page);
    if (!page) {
        return false;
    }
    snprintf(page->path, sizeof page->path, "%s", path);
    snprintf(page->extensions, sizeof page->extensions, "%s", extensions);
    snprintf(page->images, sizeof page->images, "%s", images);
    page->hide_bios = hide_bios;
    bool ok = scan(page, catalog->sd, 0, catalog->case_sensitive, catalog->cancel);
    mainui_count_add("scan-entries", page->count);
    char *parent = scratch[0], *relative = scratch[1], *pinyin = scratch[2], *image = scratch[3];
    for (int i = 0; ok && i < page->count; i++) {
        if (mainui_cancelled(catalog->cancel)) {
            ok = false;
            break;
        }
        MainUIEntry *entry = &page->entries[i];
        if (entry->directory) {
            int below = 0;
            ok = cache_scan(insert, catalog, root, entry->path, extensions, images, hide_bios,
                            depth + 1, count, &below, shortname, rom_prefix, image_prefix, scratch);
            if (!ok || !below) {
                continue;
            }
            *found += below;
        }
        else {
            ++*found;
        }
        /* Nested ppath follows the verified one-level stock convention;
         * deeper folder layouts have not been verified against stock. */
        snprintf(parent, MAINUI_PATH_MAX, "%s",
                 !strcmp(path, root) ? "." : path + strlen(root) + 1);
        int length = snprintf(relative, MAINUI_PATH_MAX, "%s/%s", rom_prefix,
                              entry->path + strlen(root) + 1);
        if (length < 0 || length >= MAINUI_PATH_MAX || ++*count > 1000000) {
            ok = false;
            break;
        }
        const char *label =
            shortname && !entry->directory
                ? mainui_name_lookup(&catalog->names, catalog->sd, entry->label, entry->label)
                : entry->label;
        if (strlen(label) >= MAINUI_PATH_MAX) {
            ok = false;
            break;
        }
        const char *file = strrchr(entry->path, '/') + 1;
        const char *dot = strrchr(file, '.');
        int image_length = 0;
        if (!entry->directory) {
            image_length = snprintf(image, MAINUI_PATH_MAX, "%s/%.*s.png", image_prefix,
                                    (int)(dot ? (size_t)(dot - file) : strlen(file)), file);
        }
        if (image_length < 0 || image_length >= MAINUI_PATH_MAX) {
            ok = false;
            break;
        }
        pinyin[0] = 0;
        if (!entry->directory) {
            mainui_pinyin(catalog->sd, label, pinyin, MAINUI_PATH_MAX);
        }
        sqlite3_reset(insert);
        sqlite3_clear_bindings(insert);
        ok = sqlite3_bind_text(insert, 1, label, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_text(insert, 2, relative, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_text(insert, 3, entry->directory ? relative : image, -1,
                               SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_int(insert, 4, entry->directory ? 1 : 0) == SQLITE_OK &&
             sqlite3_bind_text(insert, 5, parent, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_text(insert, 6, pinyin, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_text(insert, 7, pinyin, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_step(insert) == SQLITE_DONE;
    }
    close_page(page);
    free(page);
    return ok;
}

static int cancel_sql(void *context)
{
    return mainui_cancelled(((MainUICatalog *)context)->cancel);
}

/* Caller holds the cache writer lock: no live builder can own these files.
 * Match this cache's unique build prefix, including SQLite sidecars. */
static bool cleanup_cache_builds(const char *root, const char *file, MainUICancel cancel)
{
    const char *name = strrchr(file, '/');
    name = name ? name + 1 : file;
    char prefix[512]; /* a file name, its tag: shorter than a name may be */
    int length = snprintf(prefix, sizeof prefix, "%s.building.", name);
    if (length < 0 || length >= (int)sizeof prefix) {
        return false;
    }
    DIR *dir = opendir(root);
    if (!dir) {
        return false;
    }
    bool ok = true, removed = false;
    for (;;) {
        if (mainui_cancelled(cancel)) {
            ok = false;
            break;
        }
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        if (strncmp(entry->d_name, prefix, (size_t)length)) {
            continue;
        }
        char stale[MAINUI_PATH_MAX];
        int size = snprintf(stale, sizeof stale, "%s/%s", root, entry->d_name);
        /* unlink never follows symlinks or removes directories. */
        if (size < 0 || size >= (int)sizeof stale || unlink(stale)) {
            ok = false;
            break;
        }
        removed = true;
    }
    if (closedir(dir)) {
        ok = false;
    }
    if (removed && !mainui_sync_parent(file)) {
        /* The stale files are gone either way; only the flush is in doubt. */
        fprintf(stderr, "Removed stale build files for %s, but flushing the folder failed: %s\n",
                file, strerror(errno));
    }
    return ok;
}

static bool rom_root_ready(MainUICatalog *catalog, const char *root)
{
    errno = 0;
    if (mainui_directory_within(root, catalog->sd)) {
        return true;
    }
    snprintf(catalog->error, sizeof catalog->error, "%s",
             errno == ENOENT ? "ROM folder is missing"
                             : "ROM folder must be a real directory within the SD card");
    return false;
}

/* What a build did, for its log line. strict, set by the caller: a build
 * asked for from outside MainUI's screens (mainui_catalog_rebuild()), which
 * never recovers or drops a deletion journal, refuses SQLite's files beside
 * the cache, and checks the new database before publishing it. unsynced:
 * published, but its folder not flushed. */
typedef struct {
    bool built, from_xml, strict, unsynced;
    long long rows;
} BuildResult;

/* SQLite's own files beside a cache, left by a reader or writer that did
 * not finish: a strict build does not publish over them. */
static __attribute__((noinline)) bool cache_sidecars(const char *file)
{
    static const char *suffixes[] = {"-wal", "-shm", "-journal"};
    for (int i = 0; i < 3; i++) {
        char path[MAINUI_PATH_MAX + 16];
        struct stat info;
        int n = snprintf(path, sizeof path, "%s%s", file, suffixes[i]);
        if (n < 0 || n >= (int)sizeof path || lstat(path, &info) == 0 || errno != ENOENT) {
            return true;
        }
    }
    return false;
}

/* A strict build's check of its database before publishing: SQLite's quick
 * check, and the rows it wrote all there. */
static __attribute__((noinline)) bool build_valid(const char *temporary, const char *table,
                                                  long long rows)
{
    sqlite3 *database = NULL;
    sqlite3_stmt *statement = NULL;
    bool ok =
        sqlite3_open_v2(temporary, &database, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK &&
        sqlite3_prepare_v2(database, "PRAGMA quick_check", -1, &statement, NULL) == SQLITE_OK &&
        sqlite3_step(statement) == SQLITE_ROW;
    /* NULL when SQLite runs out of memory: not "ok". */
    const unsigned char *check = ok ? sqlite3_column_text(statement, 0) : NULL;
    ok = check && !strcmp((const char *)check, "ok");
    sqlite3_finalize(statement);
    statement = NULL;
    char *sql = sqlite3_mprintf("SELECT count(*) FROM \"%w\"", table);
    ok = ok && sql && sqlite3_prepare_v2(database, sql, -1, &statement, NULL) == SQLITE_OK &&
         sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int64(statement, 0) == rows;
    sqlite3_free(sql);
    sqlite3_finalize(statement);
    sqlite3_close(database);
    return ok;
}

/* build_cache_locked()'s work, with its four paths (paths[4]) kept off the
 * stack, which its two callers could not both hold. */
static bool build_cache_paths(MainUICatalog *catalog, int system, bool replace, bool abandon,
                              BuildResult *result, char (*paths)[MAINUI_PATH_MAX])
{
    if (mainui_cancelled(catalog->cancel) || system < 0 || system >= catalog->pages[0].count) {
        return false;
    }
    MainUIEntry *entry = &catalog->pages[0].entries[system];
    if (!rom_root_ready(catalog, entry->path)) {
        return false;
    }
    const char *name = strrchr(entry->path, '/');
    name = name ? name + 1 : entry->path;
    char *file = paths[0], *temporary = paths[1];
    int length = snprintf(file, MAINUI_PATH_MAX, "%s/%s_cache6.db", entry->path, name);
    if (length < 0 || length >= MAINUI_PATH_MAX) {
        return false;
    }
    char table[512];
    length = snprintf(table, sizeof table, "%s_roms", name);
    if (length < 0 || length >= (int)sizeof table) {
        return false;
    }
    bool strict = result->strict;
    /* Strict: a pending deletion and SQLite's files beside the cache are
     * left as they are, for MainUI or their own writer to finish. */
    if (strict && mainui_delete_journal_present(file)) {
        snprintf(catalog->error, sizeof catalog->error, "Pending ROM deletion requires recovery");
        return false;
    }
    if (strict && cache_sidecars(file)) {
        snprintf(catalog->error, sizeof catalog->error,
                 "SQLite files beside the cache are unresolved; close its readers first");
        return false;
    }
    /* A refused recovery never blocks Refresh roms (abandon): drop only the
     * journal and rebuild from the files as they are. Both ROM copies stay.
     * Automatic builds and repairs never run while a journal exists. */
    bool recovered = strict || (mainui_delete_recover(file, table, entry->path, catalog->sd) &&
                                !mainui_delete_journal_present(file));
    if (!recovered && (!abandon || !mainui_delete_abandon(file, catalog->sd))) {
        snprintf(catalog->error, sizeof catalog->error, "Pending ROM deletion requires recovery");
        return false;
    }
    if (!cleanup_cache_builds(entry->path, file, catalog->cancel)) {
        snprintf(catalog->error, sizeof catalog->error, "Cannot clean interrupted cache builds");
        return false;
    }
    if (!replace && path_exists(file)) {
        return true;
    }
    MainUIFileStamp previous = mainui_file_stamp(file);
    if (!mainui_temporary_path(temporary, file, "building")) {
        snprintf(catalog->error, sizeof catalog->error,
                 "Cache build already in progress or temporary path unavailable");
        return false;
    }
    /* Reserve our temporary path exclusively. Never reuse a stale build file. */
    FILE *reservation = fopen(temporary, "wx");
    if (!reservation) {
        return false;
    }
    fclose(reservation);
    sqlite3 *database = NULL;
    sqlite3_stmt *insert = NULL;
    bool ok = sqlite3_open_v2(temporary, &database, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_progress_handler(database, 1000, cancel_sql, catalog);
        /* This private build is discarded on failure; it needs no rollback journal.
         * The 8 MiB page-cache target applies only to this build connection. */
        ok = sqlite3_exec(database,
                          "PRAGMA journal_mode=OFF; PRAGMA synchronous=FULL; "
                          "PRAGMA cache_size=-8192; BEGIN IMMEDIATE",
                          NULL, NULL, NULL) == SQLITE_OK;
    }
    char *sql =
        sqlite3_mprintf("CREATE TABLE \"%w_roms\" (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT "
                        "NOT NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT "
                        "0,ppath TEXT NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)",
                        name);
    if (ok) {
        ok = sql && sqlite3_exec(database, sql, NULL, NULL, NULL) == SQLITE_OK;
    }
    sqlite3_free(sql);
    sql = sqlite3_mprintf("INSERT INTO \"%w_roms\" (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                          "VALUES (?1,?2,?3,?4,?5,?6,?7)",
                          name);
    if (ok) {
        ok = sql && sqlite3_prepare_v2(database, sql, -1, &insert, NULL) == SQLITE_OK;
    }
    sqlite3_free(sql);
    int count = 0;
    bool imported = false;
    char *rom_prefix = paths[2], *image_prefix = paths[3];
    ok = ok && saved_prefix(rom_prefix, catalog, entry, entry->raw_rompath) &&
         saved_prefix(image_prefix, catalog, entry, entry->raw_imgpath);
    if (ok) {
        /* An unusable gamelist is not imported: its ROM files are listed. */
        ok = mainui_gamelist_import_control(database, insert, catalog->sd, entry->path, rom_prefix,
                                            &imported, catalog->cancel);
    }
    if (ok && !imported) {
        char(*scratch)[MAINUI_PATH_MAX] = malloc(4 * sizeof *scratch);
        int found = 0;
        ok = scratch && cache_scan(insert, catalog, entry->path, entry->path, entry->extensions,
                                   entry->images, entry->hide_bios, 0, &count, &found,
                                   entry->shortname, rom_prefix, image_prefix, scratch);
        free(scratch);
    }
    sqlite3_finalize(insert);
    /* Ids count up from 1 in a new table: the last one is the row count. */
    long long rows = ok ? sqlite3_last_insert_rowid(database) : 0;
#ifdef MAINUI_TEST_FAULTS
    if (ok) {
        mainui_test_fault("cache-populated");
    }
#endif
    sql = sqlite3_mprintf("CREATE INDEX mainui_rom_browse ON \"%w_roms\" (ppath,type DESC,disp%s)",
                          name, catalog->case_sensitive ? "" : " COLLATE NOCASE");
    if (ok) {
        ok = sql && sqlite3_exec(database, sql, NULL, NULL, NULL) == SQLITE_OK;
    }
    sqlite3_free(sql);
    /* A console listed flat reads its games by name across folders: without
     * this, every window of 64 sorts them all. Built only for such a
     * console; a cache built before "flatlist" was set gets it with Refresh
     * roms, and works without it, more slowly. */
    if (ok && mainui_entry_flat(entry)) {
        sql = sqlite3_mprintf("CREATE INDEX mainui_rom_flat ON \"%w_roms\" (type DESC,disp%s)",
                              name, catalog->case_sensitive ? "" : " COLLATE NOCASE");
        ok = sql && sqlite3_exec(database, sql, NULL, NULL, NULL) == SQLITE_OK;
        sqlite3_free(sql);
    }
    ok = ok && !mainui_cancelled(catalog->cancel);
    if (ok) {
        ok = sqlite3_exec(database, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
    }

    if (database && sqlite3_close(database) != SQLITE_OK) {
        ok = false;
    }
    if (ok) {
        /* Explicitly flush the complete database before publishing it, without
         * relying on SQLite's journal-OFF commit sync behavior. */
        int descriptor = open(temporary, O_RDWR | O_CLOEXEC);
        ok = descriptor >= 0 && fsync(descriptor) == 0;
        if (descriptor >= 0 && close(descriptor) != 0) {
            ok = false;
        }
    }
#ifdef MAINUI_TEST_FAULTS
    if (ok) {
        mainui_test_fault("cache-prepared");
    }
#endif
    ok = ok && (!strict || build_valid(temporary, table, rows));
    ok = ok && !mainui_cancelled(catalog->cancel) &&
         mainui_file_stamp_equal(previous, mainui_file_stamp(file));
    bool unsynced = false;
    if (ok) {
        ok = rename(temporary, file) == 0;
        /* Installed from here on: a failed folder flush must not report the
         * previous database as retained. */
        if (ok && !mainui_sync_parent(file)) {
            unsynced = true;
            fprintf(stderr, "Published %s, but flushing its folder failed: %s\n", file,
                    strerror(errno));
        }
    }
    if (!ok) {
        mainui_remove_file(temporary);
    }
    if (!ok) {
        snprintf(catalog->error, sizeof catalog->error, "%s",
                 "ROM cache build failed; previous database retained");
    }
    else {
        *result = (BuildResult){true, imported, strict, unsynced, rows};
    }
    return ok;
}

static bool build_cache_locked(MainUICatalog *catalog, int system, bool replace, bool abandon,
                               BuildResult *result)
{
    char(*paths)[MAINUI_PATH_MAX] = malloc(4 * sizeof *paths);
    bool ok = paths && build_cache_paths(catalog, system, replace, abandon, result, paths);
    free(paths);
    return ok;
}

static bool build_cache_unlogged(MainUICatalog *catalog, int system, bool replace, bool abandon,
                                 BuildResult *result)
{
    if (!catalog || system < 0 || system >= catalog->pages[0].count) {
        return false;
    }
    const char *path = catalog->pages[0].entries[system].path;
    if (!rom_root_ready(catalog, path)) {
        return false;
    }
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    char file[4096];
    int n = snprintf(file, sizeof file, "%s/%s_cache6.db", path, name);
    if (n < 0 || n >= (int)sizeof file) {
        return false;
    }
    if (catalog->pages[0].entries[system].external) {
        /* Another program writes it: MainUI only uses it as it is. */
        bool exists = mainui_file_stamp(file).exists;
        if (!exists) {
            snprintf(catalog->error, sizeof catalog->error, "%s",
                     search_database(catalog, path) ? "Run Search to create its results database."
                                                    : "Game collection unavailable.");
        }
        return exists;
    }
    MainUIFileLock *lock = mainui_file_lock(file);
    if (!lock) {
        snprintf(catalog->error, sizeof catalog->error, "Another catalog writer is active");
        return false;
    }
    struct timespec start = mainui_timing_start();
    bool ok = build_cache_locked(catalog, system, replace, abandon, result);
    mainui_timing_finish("cache-build-ms", start);
    mainui_file_unlock(lock);
    return ok;
}

/* One log line per build that ran or failed, with why it was asked for:
 * the cache was missing, it was damaged, or Refresh roms. A cache that was
 * already there when only a missing one was to be built logs nothing. */
static bool build_cache(MainUICatalog *catalog, int system, bool replace, bool abandon)
{
    if (!catalog || system < 0 || system >= catalog->pages[0].count) {
        return false;
    }
    const char *reason = !replace ? "missing" : abandon ? "Refresh roms" : "damaged";
    char previous[sizeof catalog->error];
    strcpy(previous, catalog->error);
    catalog->error[0] = 0;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    BuildResult result = {0};
    bool ok = build_cache_unlogged(catalog, system, replace, abandon, &result);
    clock_gettime(CLOCK_MONOTONIC, &end);
    long long ms =
        (long long)(end.tv_sec - start.tv_sec) * 1000 + (end.tv_nsec - start.tv_nsec) / 1000000;
    const char *path = catalog->pages[0].entries[system].path;
    if (!ok) {
        fprintf(stderr, "[cache] %s: build failed (%s), reason %s\n", path,
                mainui_cancelled(catalog->cancel) ? "cancelled"
                : *catalog->error                 ? catalog->error
                                                  : "no detail",
                reason);
    }
    else if (result.built) {
        fprintf(stderr, "[cache] %s: built from %s (%lld rows, %lld ms), reason %s\n", path,
                result.from_xml ? "miyoogamelist.xml" : "the ROM files", result.rows, ms, reason);
    }
    if (!*catalog->error) {
        strcpy(catalog->error, previous);
    }
    return ok;
}

bool mainui_catalog_build_cache(MainUICatalog *catalog, int system, bool replace)
{
    return build_cache(catalog, system, replace, replace);
}

void mainui_catalog_rebuild(MainUICatalog *catalog, int system, MainUIRebuild *out)
{
    *out = (MainUIRebuild){MAINUI_REBUILD_ERROR, 0, "", false};
    if (!catalog || system < 0 || system >= catalog->pages[0].count) {
        snprintf(out->error, sizeof out->error, "No such console");
        return;
    }
    const MainUIEntry *entry = &catalog->pages[0].entries[system];
    catalog->error[0] = 0;
    if (entry->external || entry->description) {
        snprintf(out->error, sizeof out->error, "Not a console MainUI builds a ROM list for");
        return;
    }
    if (!rom_root_ready(catalog, entry->path)) {
        snprintf(out->error, sizeof out->error, "%s", catalog->error);
        return;
    }
    const char *name = strrchr(entry->path, '/');
    name = name ? name + 1 : entry->path;
    char file[MAINUI_PATH_MAX];
    int n = snprintf(file, sizeof file, "%s/%s_cache6.db", entry->path, name);
    if (n < 0 || n >= (int)sizeof file) {
        snprintf(out->error, sizeof out->error, "Path too long");
        return;
    }
    bool busy = false;
    MainUIFileLock *lock = mainui_file_lock_try(file, &busy);
    if (!lock) {
        out->status = busy ? MAINUI_REBUILD_BUSY : MAINUI_REBUILD_ERROR;
        snprintf(out->error, sizeof out->error, "%s",
                 busy ? "Another catalog writer is active" : "Cannot take the cache's lock");
        return;
    }
    BuildResult result = {.strict = true};
    bool ok = build_cache_locked(catalog, system, true, false, &result);
    mainui_file_unlock(lock);
    if (ok) {
        out->status = MAINUI_REBUILD_OK;
        out->rows = result.rows;
        out->unsynced = result.unsynced;
    }
    else if (mainui_cancelled(catalog->cancel)) {
        out->status = MAINUI_REBUILD_CANCELLED;
        snprintf(out->error, sizeof out->error, "Cancelled; previous database retained");
    }
    else {
        snprintf(out->error, sizeof out->error, "%s",
                 *catalog->error ? catalog->error
                                 : "ROM cache build failed; previous database retained");
    }
}

bool mainui_catalog_same_build(const MainUIEntry *a, const MainUIEntry *b)
{
    /* What a cache's rows and paths are made from; the label, launcher and
     * icons are not in it. */
    const char *x[] = {a->path, a->extensions, a->images, a->raw_rompath, a->raw_imgpath};
    const char *y[] = {b->path, b->extensions, b->images, b->raw_rompath, b->raw_imgpath};
    for (int i = 0; i < 5; i++) {
        if (strcmp(x[i] ? x[i] : "", y[i] ? y[i] : "")) {
            return false;
        }
    }
    return a->hide_bios == b->hide_bios && a->shortname == b->shortname;
}

bool mainui_catalog_repair_cache(MainUICatalog *catalog, int system)
{
    return build_cache(catalog, system, true, false);
}

bool mainui_catalog_deletion_pending(const MainUICatalog *catalog)
{
    const MainUICatalogPage *page = &catalog->pages[catalog->depth ? 1 : 0];
    return catalog->depth && *page->cache_file && mainui_delete_journal_present(page->cache_file);
}

bool mainui_catalog_remove_cache(MainUICatalog *catalog, int system)
{
    if (!catalog || system < 0 || system >= catalog->pages[0].count) {
        return false;
    }
    if (!catalog->pages[0].entries[system].directory) {
        return true; /* A standalone Expert launcher has no ROM cache. */
    }
    if (catalog->pages[0].entries[system].external) {
        return true; /* Search or another program owns this database. */
    }
    const char *root = catalog->pages[0].entries[system].path;
    errno = 0;
    if (!mainui_directory_within(root, catalog->sd)) {
        /* A console whose ROM folder does not exist has no cache to remove:
         * Refresh all roms goes on with the others, as in stock. */
        if (errno == ENOENT) {
            return true;
        }
        return rom_root_ready(catalog, root);
    }
    const char *name = strrchr(root, '/');
    name = name ? name + 1 : root;
    char file[4096], recovery[4096];
    int n = snprintf(file, sizeof file, "%s/%s_cache6.db", root, name);
    int r = snprintf(recovery, sizeof recovery, "%s.delete.json", file);
    if (n <= 0 || n >= (int)sizeof file || r <= 0 || r >= (int)sizeof recovery) {
        return false;
    }
    if (!mainui_file_stamp(file).exists && !mainui_delete_journal_present(file)) {
        return true;
    }
    MainUIFileLock *lock = mainui_file_lock(file);
    bool ok = lock != NULL;
    if (ok && mainui_delete_journal_present(file)) {
        /* Refresh roms: recover if possible, otherwise drop only the journal
         * and leave both ROM files, as the in-list refresh does. */
        char table[512];
        int length = snprintf(table, sizeof table, "%s_roms", name);
        ok = length > 0 && length < (int)sizeof table &&
             ((mainui_delete_recover(file, table, root, catalog->sd) &&
               !mainui_delete_journal_present(file)) ||
              mainui_delete_abandon(file, catalog->sd));
    }
    /* These are SQLite's derived sidecars, not ROM metadata or media files. */
    const char *suffixes[] = {"-wal", "-shm", "-journal", ""};
    for (int i = 0; ok && i < 4; ++i) {
        char target[4096];
        n = snprintf(target, sizeof target, "%s%s", file, suffixes[i]);
        ok = n > 0 && n < (int)sizeof target;
        bool removed = false;
        if (ok && mainui_remove_file_status(target, &removed) != 0) {
            if (removed) {
                /* Gone either way; only the folder flush is in doubt. */
                fprintf(stderr, "Removed %s, but flushing its folder failed: %s\n", target,
                        strerror(errno));
            }
            else if (errno != ENOENT) {
                ok = false;
            }
        }
    }
    mainui_file_unlock(lock);
    if (!ok) {
        snprintf(catalog->error, sizeof catalog->error, "Could not remove ROM cache: %.190s", file);
        fprintf(stderr, "[cache] %s: removal failed, reason Refresh roms\n", root);
    }
    else {
        fprintf(stderr, "[cache] %s: removed, reason Refresh roms\n", root);
    }
    return ok;
}

/* Unsupported WAL, permissions and busy readers are not evidence of corruption. */
static bool cache_needs_repair(const char *file, const char *table)
{
    /* OMIT_WAL reports a WAL database as NOTADB too. Check its format bytes
     * before interpreting that error as damage; never replace unsupported WAL. */
    FILE *input = fopen(file, "rb");
    if (!input) {
        return false;
    }
    unsigned char header[20];
    size_t size = fread(header, 1, sizeof header, input);
    bool failed = ferror(input) != 0;
    fclose(input);
    if (failed || (size == sizeof header && !memcmp(header, "SQLite format 3", 16) &&
                   (header[18] == 2 || header[19] == 2))) {
        return false;
    }
    sqlite3 *db = NULL;
    sqlite3_stmt *statement = NULL;
    int result = sqlite3_open_v2(file, &db, SQLITE_OPEN_READONLY, NULL);
    bool missing = false;
    if (result == SQLITE_OK) {
        result = sqlite3_prepare_v2(
            db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?1", -1, &statement, NULL);
        if (result == SQLITE_OK) {
            result = sqlite3_bind_text(statement, 1, table, -1, SQLITE_TRANSIENT);
            if (result == SQLITE_OK) {
                result = sqlite3_step(statement);
                missing = result == SQLITE_DONE;
            }
        }
    }
    sqlite3_finalize(statement);
    sqlite3_close(db);
    return missing || (result & 255) == SQLITE_CORRUPT || (result & 255) == SQLITE_NOTADB;
}

long long mainui_catalog_game_count(const MainUICatalog *catalog, int system)
{
    if (!catalog || system < 0 || system >= catalog->pages[0].count) {
        return -1;
    }
    const MainUIEntry *entry = &catalog->pages[0].entries[system];
    const char *name = strrchr(entry->path, '/');
    name = name ? name + 1 : entry->path;
    char file[MAINUI_PATH_MAX];
    int length = snprintf(file, sizeof file, "%s/%s_cache6.db", entry->path, name);
    if (length < 0 || length >= (int)sizeof file) {
        return -1;
    }
    sqlite3 *db = NULL;
    sqlite3_stmt *statement = NULL;
    long long count = -1;
    /* This count runs on the UI thread: reject WAL and cap untrusted views
     * with the same read-only SQLite VM budget as normal cache browsing. */
    int budget = 20000;
    /* Onion's own entries in a list, ~Filter, ~Refresh roms and ~Import
     * games, are files there too, and no games: every name starting with ~
     * is left out. disp is in the browse index, so the rows are not read. */
    char *sql = sqlite3_mprintf(
        "SELECT count(*) FROM \"%w_roms\" WHERE type = 0 AND disp NOT GLOB '~*'", name);
    if (sql && mainui_cache_readonly_open(&db, file, &budget) &&
        sqlite3_prepare_v2(db, sql, -1, &statement, NULL) == SQLITE_OK &&
        sqlite3_step(statement) == SQLITE_ROW) {
        count = sqlite3_column_int64(statement, 0);
    }
    sqlite3_free(sql);
    sqlite3_finalize(statement);
    sqlite3_close(db);
    return count;
}

long long mainui_catalog_folder_game_count(MainUICatalog *catalog, int index)
{
    if (!catalog || catalog->depth < 1 || index < 0) {
        return -1;
    }
    const MainUICatalogPage *page = &catalog->pages[catalog->depth];
    if (!page->cache || page->external) {
        return -1;
    }
    /* The key as read, not rebuilt from the host path: the one the folder's
     * own page is opened with (stock absolute folders get a relative one). */
    const MainUIEntry *entry = mainui_catalog_entry(catalog, index);
    return entry && entry->directory && entry->cache_key
               ? mainui_cache_folder_game_total(page->cache, entry->cache_key)
               : -1;
}

bool mainui_search_root(const char *sd, const char *root)
{
    char path[MAINUI_PATH_MAX];
    return root && mainui_catalog_path(path, sd, sd, "App/Search/data") && !strcmp(path, root);
}

static bool search_database(const MainUICatalog *catalog, const char *root)
{
    return mainui_search_root(catalog->sd, root);
}

/* How mainui_cache_open() reads page `next`'s database. Kept out of line:
 * mainui_catalog_enter()'s stack is already large. */
static __attribute__((noinline)) unsigned cache_flags(const MainUICatalog *catalog,
                                                      const MainUICatalogPage *next)
{
    unsigned flags = catalog->case_sensitive ? MAINUI_CACHE_CASE_SENSITIVE : 0;
    if (next->flat) {
        flags |= MAINUI_CACHE_FLAT;
    }
    if (next->external) {
        flags |= search_database(catalog, catalog->depth ? catalog->pages[1].path : next->path)
                     ? MAINUI_CACHE_EXTERNAL | MAINUI_CACHE_SEARCH
                     : MAINUI_CACHE_EXTERNAL;
    }
    return flags;
}

bool mainui_catalog_external_system(const MainUICatalog *catalog, int index)
{
    return index >= 0 && index < catalog->pages[0].count &&
           catalog->pages[0].entries[index].external;
}

bool mainui_catalog_external_results(const MainUICatalog *catalog)
{
    return catalog->depth > 0 && catalog->pages[1].external;
}

bool mainui_catalog_search_system(const MainUICatalog *catalog, int index)
{
    return index >= 0 && index < catalog->pages[0].count &&
           mainui_search_root(catalog->sd, catalog->pages[0].entries[index].path);
}

/* Console roots to browse by scanning on their next entry only: each mark is
 * taken by that entry, so the entry after it tries the cache again and one
 * transient failure never turns the cache off for the session. Marked on the
 * UI thread, taken by the worker that restores the list; the lock keeps the
 * two apart. */
static pthread_mutex_t scan_lock = PTHREAD_MUTEX_INITIALIZER;
static char **scan_roots;
static int scan_root_count;

static int scan_mark(const char *root)
{
    for (int i = 0; i < scan_root_count; i++) {
        if (!strcmp(scan_roots[i], root)) {
            return i;
        }
    }
    return -1;
}

/* True if root was marked; the mark is removed. */
static bool take_scan_only(const char *root)
{
    pthread_mutex_lock(&scan_lock);
    int i = scan_mark(root);
    if (i >= 0) {
        free(scan_roots[i]);
        scan_roots[i] = scan_roots[--scan_root_count];
    }
    pthread_mutex_unlock(&scan_lock);
    return i >= 0;
}

void mainui_catalog_cancel_scan_only(const char *root)
{
    if (root && *root) {
        (void)take_scan_only(root);
    }
}

bool mainui_catalog_keep_scanning(const char *root)
{
    pthread_mutex_lock(&scan_lock);
    bool ok = scan_mark(root) >= 0;
    if (!ok) {
        char **grown = realloc(scan_roots, (size_t)(scan_root_count + 1) * sizeof *grown);
        if (grown) {
            scan_roots = grown;
            ok = (scan_roots[scan_root_count] = strdup(root)) != NULL;
            scan_root_count += ok;
        }
    }
    pthread_mutex_unlock(&scan_lock);
    return ok;
}

bool mainui_catalog_scan_only(const char *root)
{
    bool ok = mainui_catalog_keep_scanning(root);
    if (ok) {
        fprintf(stderr,
                "[scan] %s: its cache is still unreadable after a rebuild; scanning its folder "
                "for this visit\n",
                root);
    }
    return ok;
}

bool mainui_catalog_search_results(const MainUICatalog *catalog)
{
    return catalog->depth > 0 && search_database(catalog, catalog->pages[1].path);
}

bool mainui_catalog_page_damaged(const MainUICatalog *catalog)
{
    return mainui_cache_damaged(catalog->pages[catalog->depth].cache);
}

bool mainui_catalog_enter(MainUICatalog *catalog, int index)
{
    catalog->error[0] = 0;
    MainUICatalogPage *page = &catalog->pages[catalog->depth];
    MainUIEntry *e = mainui_catalog_entry(catalog, index);
    if (!e || !e->directory) {
        return false;
    }
    if (!rom_root_ready(catalog, catalog->depth ? catalog->pages[1].path : e->path)) {
        return false;
    }
    if (catalog->depth + 1 >= MAINUI_STACK_MAX) {
        strcpy(catalog->error, "Folder depth limit reached");
        return false;
    }
    MainUICatalogPage *next = &catalog->pages[catalog->depth + 1];
    snprintf(next->title, sizeof next->title, "%s", e->label);
    snprintf(next->path, sizeof next->path, "%s", e->path);
    snprintf(next->extensions, sizeof next->extensions, "%s",
             catalog->depth ? page->extensions : e->extensions);
    snprintf(next->images, sizeof next->images, "%s", catalog->depth ? page->images : e->images);
    next->hide_bios = catalog->depth ? page->hide_bios : e->hide_bios;
    next->external = catalog->depth ? page->external : e->external;
    /* A console's root only; never an external database, as Search's. */
    next->flat = !catalog->depth && !next->external && mainui_entry_flat(e);
    /* Onion src/randomGamePicker/randomGamePicker.c derives both names from
     * the ROM root basename, which can differ from the emulator label.
     */
    if (!catalog->depth) {
        const char *name = strrchr(next->path, '/');
        name = name ? name + 1 : next->path;
        char filename[MAINUI_PATH_MAX];
        int n = snprintf(filename, sizeof filename, "%s_cache6.db", name);
        int t = snprintf(next->cache_table, sizeof next->cache_table, "%s_roms", name);
        if (n < 0 || n >= (int)sizeof filename || t < 0 || t >= (int)sizeof next->cache_table ||
            !mainui_catalog_path(next->cache_file, catalog->sd, next->path, filename)) {
            close_page(next);
            strcpy(catalog->error, "Cache path exceeds supported length");
            return false;
        }
    }
    else {
        strcpy(next->cache_file, page->cache_file);
        strcpy(next->cache_table, page->cache_table);
    }
    /* An external database, such as Search's, is its writer's own: MainUI
     * neither recovers a ROM deletion into it nor scans its folder instead. */
    bool owned_elsewhere = next->external;
    char journal[4096];
    int journal_length = snprintf(journal, sizeof journal, "%s.delete.json", next->cache_file);
    bool pending_delete = !owned_elsewhere && journal_length > 0 &&
                          journal_length < (int)sizeof journal &&
                          mainui_delete_journal_present(next->cache_file);
    if (pending_delete && !catalog->depth) {
        MainUIFileLock *lock = mainui_file_lock(next->cache_file);
        /* Busy or refused recovery never blocks browsing. Keep the journal and
         * retry on the next console entry; mutations still require successful recovery. */
        if (lock) {
            mainui_delete_recover(next->cache_file, next->cache_table, next->path, catalog->sd);
            mainui_file_unlock(lock);
            pending_delete = mainui_delete_journal_present(next->cache_file);
        }
    }
    /* Its cache could not be read even after a rebuild: scan the folder for
     * this visit. A scanned page's children are scanned too, so this covers
     * the console until it is left; the next entry tries the cache again. */
    bool forced_scan = !catalog->depth && take_scan_only(next->path) && !owned_elsewhere;
    if (forced_scan) {
        next->cache_fallback = next->scan_visit = true;
    }
    if (!forced_scan && !pending_delete && !catalog->depth && !path_exists(next->cache_file) &&
        !owned_elsewhere) {
        if (!mainui_catalog_build_cache(catalog, index, false)) {
            char xml[4096];
            struct stat info;
            int n = snprintf(xml, sizeof xml, "%s/miyoogamelist.xml", next->path);
            int j = snprintf(journal, sizeof journal, "%s.delete.json", next->cache_file);
            /* A read-only/full card can still be browsed. Do not bypass an
             * authoritative gamelist, pending recovery, or cancellation. */
            bool fallback = !mainui_cancelled(catalog->cancel) && n > 0 && n < (int)sizeof xml &&
                            j > 0 && j < (int)sizeof journal && stat(next->path, &info) == 0 &&
                            S_ISDIR(info.st_mode) && lstat(xml, &info) != 0 && errno == ENOENT &&
                            lstat(journal, &info) != 0 && errno == ENOENT;
            if (!fallback) {
                close_page(next);
                return false;
            }
            fprintf(stderr, "[scan] %s: listed by scanning its folder (cache not built: %s)\n",
                    next->path, catalog->error);
            next->cache_fallback = true;
        }
    }
    const char *root = catalog->depth ? catalog->pages[1].path : next->path;
    /* A scanned child has no verified database key; retain scan semantics. */
    if (!forced_scan && (!catalog->depth || e->cache_key) && path_exists(next->cache_file)) {
        bool rebuilt = false;
    retry_cache:
        if (mainui_cache_open(&next->cache, next->cache_file, next->cache_table,
                              catalog->depth ? e->cache_key : ".", catalog->sd, root,
                              cache_flags(catalog, next), &next->count)) {
            next->folder_count = mainui_cache_folder_count(next->cache);
            next->entries = calloc(MAINUI_CACHE_WINDOW, sizeof *next->entries);
            if (next->entries &&
                mainui_cache_window(next->cache, 0, next->entries, &next->loaded)) {
                mainui_cache_changed(next->cache);
                mainui_count("cache", 1);
                mainui_count_add("cache-hits", 1);
                mainui_count("roms", next->count - next->folder_count);
                catalog->depth++;
                return true;
            }
            /* The database opened but its first page did not load. Only
             * damaged content (a row the reader rejects, or SQLite corruption)
             * is repaired, as when it does not open; a busy, I/O or memory
             * failure never replaces the cache. */
            bool damaged = next->entries && mainui_cache_damaged(next->cache);
            free(next->entries);
            atomic_fetch_add(&entries_freed, 1);
            next->entries = NULL;
            mainui_cache_close(next->cache);
            next->cache = NULL;
            if (damaged && !pending_delete && !catalog->depth && !rebuilt && !owned_elsewhere &&
                !mainui_cancelled(catalog->cancel)) {
                rebuilt = true;
                if (mainui_catalog_repair_cache(catalog, index)) {
                    goto retry_cache;
                }
            }
        }
        else if (!pending_delete && !catalog->depth && !rebuilt && !owned_elsewhere &&
                 !mainui_cancelled(catalog->cancel) &&
                 cache_needs_repair(next->cache_file, next->cache_table)) {
            rebuilt = true;
            if (mainui_catalog_repair_cache(catalog, index)) {
                goto retry_cache;
            }
        }
        if (owned_elsewhere) {
            /* Before close_page(), which clears `root` at the console list. */
            strcpy(catalog->error,
                   search_database(catalog, root)
                       ? "Cannot read Search database; results preserved. Run Search again."
                       : "Cannot read game collection. Refresh it externally.");
            close_page(next);
            return false;
        }
        next->count = next->loaded = next->folder_count = 0;
        next->cache_fallback = true;
        fprintf(stderr, "[scan] %s: listed by scanning its folder (cache unreadable)\n",
                next->path);
    }
    /* Search's results are its database, which only Search writes: without
     * one, scanning its data folder would list no results or unrelated
     * folders as if they were. */
    if (owned_elsewhere) {
        strcpy(catalog->error, search_database(catalog, root)
                                   ? "No Search results to show. Run Search again."
                                   : "Game collection unavailable.");
        close_page(next);
        return false;
    }
    /* A scan lists folders: a flat list needs the cache, next time. */
    if (next->flat) {
        next->flat = false;
        fprintf(stderr, "[flatlist] %s: listed with its folders (no readable cache)\n", next->path);
    }
    if (!scan(next, catalog->sd, false, catalog->case_sensitive, catalog->cancel)) {
        close_page(next);
        snprintf(catalog->error, sizeof catalog->error,
                 "Cannot read ROM folder, or more than %d entries", MAINUI_SCAN_ENTRY_LIMIT);
        return false;
    }
    mainui_count("cache", 0);
    mainui_count_add("cache-scans", 1);
    mainui_count_add("scan-entries", next->count);
    mainui_count("roms", next->count - next->folder_count);
    catalog->error[0] = 0;
    catalog->depth++;
    return true;
}

bool mainui_catalog_back(MainUICatalog *catalog)
{
    if (!catalog->depth) {
        return false;
    }
    close_page(&catalog->pages[catalog->depth--]);
    catalog->error[0] = 0;
    return true;
}

static const char *portable_path(char out[MAINUI_PATH_MAX], const char *sd, const char *host)
{
    if (!host) {
        return "";
    }
    size_t length = strlen(sd);
    if (!strncmp(host, sd, length) && host[length] == '/') {
        int n = snprintf(out, MAINUI_PATH_MAX, "/mnt/SDCARD%s", host + length);
        return n > 0 && n < MAINUI_PATH_MAX ? out : "";
    }
    return host;
}

cJSON *mainui_catalog_record(MainUICatalog *catalog, int index)
{
    MainUIEntry *entry = mainui_catalog_entry(catalog, index);
    if (!entry || entry->directory) {
        return NULL;
    }
    bool app = catalog->depth == 0;
    const char *launch = entry->launch;
    bool external = !app && catalog->pages[1].external;
    if (external && !launch && !search_database(catalog, catalog->pages[1].path)) {
        /* An external collection's game runs with its own console's
         * launcher, never the collection's; a row without one runs nothing.
         * Only Search's own actions run with Search's launcher. */
        return NULL;
    }
    if (!app && !launch) {
        int system = catalog->pages[0].view.selected;
        if (mainui_cancelled(catalog->cancel) || system < 0 || system >= catalog->pages[0].count) {
            return NULL;
        }
        launch = catalog->pages[0].entries[system].launch;
    }
    char path[MAINUI_PATH_MAX], launcher[MAINUI_PATH_MAX], image[MAINUI_PATH_MAX];
    const char *rom = portable_path(path, catalog->sd, entry->path);
    const char *art = portable_path(image, catalog->sd, entry->artwork);
    if (!app && !entry->launch && entry->stored_path && !external) {
        /* The row is the identity, including XML ./ and missing image strings. */
        rom = entry->stored_path;
        art = entry->stored_image;
    }
    else if (!app && entry->launch && entry->stored_path) {
        /* A Search result, "<launcher>launch.sh:<ROM>": keep the ROM as Search
         * spelled it, /mnt/SDCARD/Emu/GBC/../../Roms/..., the spelling ROM
         * lists use and Onion's Game List Options recognizes as a game. */
        const char *separator = strstr(entry->stored_path, "launch.sh:");
        if (separator && !strncmp(separator + 10, "/mnt/SDCARD/", 12) &&
            !strncmp(rom, "/mnt/SDCARD/", 12)) {
            rom = separator + 10;
        }
        if (entry->stored_image && !strncmp(entry->stored_image, "/mnt/SDCARD/", 12) &&
            !strncmp(art, "/mnt/SDCARD/", 12)) {
            art = entry->stored_image;
        }
    }
    else if (!app && !entry->launch && !external) {
        int system = catalog->pages[0].view.selected;
        if (system < 0 || system >= catalog->pages[0].count) {
            return NULL;
        }
        const MainUIEntry *console = &catalog->pages[0].entries[system];
        size_t root = strlen(console->path);
        if (!console->config || !console->raw_rompath || !console->raw_imgpath ||
            strncmp(entry->path, console->path, root) || entry->path[root] != '/') {
            return NULL;
        }
        char base[MAINUI_PATH_MAX], portable[MAINUI_PATH_MAX];
        snprintf(base, sizeof base, "%s", console->config);
        char *slash = strrchr(base, '/');
        if (!slash) {
            return NULL;
        }
        *slash = 0;
        const char *dir = portable_path(portable, catalog->sd, base);
        const char *file = strrchr(entry->path, '/') + 1;
        const char *dot = strrchr(file, '.');
        /* Write the stock spelling 1:1: Favorites, Recents and GameSwitcher
         * store it as is. Never normalize it here or depend on artwork lookup;
         * comparisons go through mainui_rom_key() instead. */
        /* Absolute config paths already contain their prefix. Preserve them
         * verbatim too; prepending the console directory would break launch. */
        bool absolute_rom = console->raw_rompath[0] == '/';
        bool absolute_image = console->raw_imgpath[0] == '/';
        int r = snprintf(path, sizeof path, "%s%s%s/%s", absolute_rom ? "" : dir,
                         absolute_rom ? "" : "/", console->raw_rompath, entry->path + root + 1);
        int i = snprintf(image, sizeof image, "%s%s%s/%.*s.png", absolute_image ? "" : dir,
                         absolute_image ? "" : "/", console->raw_imgpath,
                         (int)(dot ? (size_t)(dot - file) : strlen(file)), file);
        if (r < 0 || r >= (int)sizeof path || i < 0 || i >= (int)sizeof image) {
            return NULL;
        }
        rom = path;
        art = image;
    }
    cJSON *record = cJSON_CreateObject();
    if (!record) {
        return NULL;
    }
    if (!cJSON_AddStringToObject(record, "label", entry->label) ||
        !cJSON_AddStringToObject(record, "rompath", rom) ||
        !cJSON_AddStringToObject(record, "launch", portable_path(launcher, catalog->sd, launch)) ||
        !cJSON_AddStringToObject(record, "imgpath", art) ||
        !cJSON_AddNumberToObject(record, "type", app ? 3 : 5)) {
        cJSON_Delete(record);
        return NULL;
    }
    return record;
}

static bool within_root(const char *path, const char *root)
{
    size_t length = strlen(root);
    return length && !strncmp(path, root, length) && path[length] == '/';
}

static void set_source(MainUISource *out, const char *label, const char *root, const char *images)
{
    snprintf(out->label, sizeof out->label, "%s", label ? label : "");
    snprintf(out->rom_root, sizeof out->rom_root, "%s", root);
    snprintf(out->images, sizeof out->images, "%s", images ? images : "");
}

/* A launcher outside the catalog: its folder's config.json, read as a
 * console's (label, else the folder's name; rompath; imgpath, else Imgs). */
static bool launcher_source(const MainUICatalog *catalog, const char *launcher, const char *rom,
                            MainUISource *out)
{
    char folder[MAINUI_PATH_MAX], config[MAINUI_PATH_MAX], root[MAINUI_PATH_MAX],
        images[MAINUI_PATH_MAX];
    snprintf(folder, sizeof folder, "%s", launcher);
    char *slash = strrchr(folder, '/');
    if (!slash || !mainui_path_within(launcher, catalog->sd)) {
        return false;
    }
    *slash = 0;
    if (!mainui_catalog_path(config, catalog->sd, folder, "config.json")) {
        return false;
    }
    char *text = mainui_read_text(config, 1024 * 1024);
    cJSON *json = text ? cJSON_Parse(text) : NULL;
    free(text);
    const cJSON *label = cJSON_GetObjectItemCaseSensitive(json, "label");
    const cJSON *roms = cJSON_GetObjectItemCaseSensitive(json, "rompath");
    const cJSON *art = cJSON_GetObjectItemCaseSensitive(json, "imgpath");
    bool ok = cJSON_IsString(roms) && *roms->valuestring &&
              mainui_catalog_path(root, catalog->sd, folder, roms->valuestring) &&
              mainui_path_within(root, catalog->sd) && within_root(rom, root) &&
              mainui_catalog_path(images, catalog->sd, folder,
                                  cJSON_IsString(art) ? art->valuestring : "Imgs");
    if (ok) {
        set_source(out, cJSON_IsString(label) ? label->valuestring : strrchr(folder, '/') + 1, root,
                   images);
    }
    cJSON_Delete(json);
    return ok;
}

bool mainui_catalog_source(const MainUICatalog *catalog, const char *rom, const char *launch,
                           MainUISource *out)
{
    char host[MAINUI_PATH_MAX], launcher[MAINUI_PATH_MAX];
    if (!catalog || !rom || !out || !mainui_catalog_path(host, catalog->sd, catalog->sd, rom)) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (launch && *launch && mainui_catalog_path(launcher, catalog->sd, catalog->sd, launch)) {
        /* Consoles can share a ROM folder: the launcher tells them apart. */
        for (int i = 0; i < catalog->pages[0].count; ++i) {
            const MainUIEntry *system = &catalog->pages[0].entries[i];
            if (system->launch && !strcmp(system->launch, launcher) &&
                within_root(host, system->path)) {
                set_source(out, system->label, system->path, system->images);
                return true;
            }
        }
        if (launcher_source(catalog, launcher, host, out)) {
            return true;
        }
    }
    for (int i = 0; i < catalog->pages[0].count; ++i) {
        const MainUIEntry *system = &catalog->pages[0].entries[i];
        if (within_root(host, system->path)) {
            set_source(out, system->label, system->path, system->images);
            return true;
        }
    }
    return false;
}
