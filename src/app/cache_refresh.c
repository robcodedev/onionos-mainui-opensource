/* SPDX-License-Identifier: GPL-3.0-only
 * --rebuild-cache: ROM list caches rebuilt for another program, such as
 * EmulationStation, without MainUI's screens. It reads the consoles as Games
 * and Expert do and builds each cache with the catalog's own writer; it
 * starts no SDL, theme, session or launch, and writes nothing else.
 */
#include "app/cache_refresh.h"
#include "cJSON.h"
#include "catalog/catalog.h"
#include "core/core.h"
#include "platform/files.h" /* mainui_read_text */
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* SIGINT or SIGTERM: no cache is started after it, and the one being built
 * is given up before it is published. */
static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static bool stop(void *context)
{
    (void)context;
    return stop_requested != 0;
}

bool mainui_cache_refresh_requested(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rebuild-cache")) {
            return true;
        }
    }
    return false;
}

/* An installed console's ID: its folder from the SD card's root, Emu/<name>
 * or RApp/<name>, one plain name, nothing else. */
static bool valid_id(const char *id)
{
    const char *name = !strncmp(id, "Emu/", 4) ? id + 4 : !strncmp(id, "RApp/", 5) ? id + 5 : NULL;
    return name && *name && !strchr(name, '/') && strcmp(name, ".") && strcmp(name, "..");
}

/* Every console of Games and Expert: where it is, its ID and whether a
 * ROM list cache of its own is MainUI's to build. */
typedef struct {
    MainUICatalog *catalog;
    int index;
    char id[272]; /* RApp/ and a folder name of up to 255 bytes */
    bool eligible, requested;
    int group; /* the destination's, the first entry with its ROM folder */
} Console;

/* A ROM folder as the card has it: two spellings of one folder, such as
 * Roms/FC and Roms/fc on FAT, are one folder, and their caches one file.
 * A folder that cannot be read is known by its spelling only. */
typedef struct {
    dev_t device;
    ino_t inode;
    bool known;
} Folder;

static Folder folder_of(const char *path)
{
    struct stat info;
    Folder folder = {0};
    if (path && !stat(path, &info) && S_ISDIR(info.st_mode)) {
        folder = (Folder){info.st_dev, info.st_ino, true};
    }
    return folder;
}

static const char *base_name(const char *path)
{
    const char *name = strrchr(path, '/');
    return name ? name + 1 : path;
}

/* One cache file: the same folder and the same name but for case, which
 * on a case-sensitive card can only be one folder linked under two names,
 * and is taken as one file to be safe. */
static bool same_cache(const char *a, Folder fa, const char *b, Folder fb)
{
    if (fa.known && fb.known) {
        return fa.device == fb.device && fa.inode == fb.inode &&
               !strcasecmp(base_name(a), base_name(b));
    }
    return !strcmp(a, b);
}

/* The ROM folders of other programs' databases: every game collection's
 * (config.json with "externalcache": 1 in Emu or RApp, hidden or not) and
 * Search's. Read once, when the first cache is about to be built. */
typedef struct {
    Folder *folders;
    char **paths;
    int count, capacity;
    bool read, failed;
    char problem[MAINUI_PATH_MAX + 64]; /* why they could not all be read */
} Owners;

/* Paths kept off the stack, as on the device it is small. */
typedef struct {
    char resolved[MAINUI_PATH_MAX], directory[MAINUI_PATH_MAX], base[MAINUI_PATH_MAX],
        file[MAINUI_PATH_MAX];
} Paths;

static bool owner_add(Owners *owners, const char *path)
{
    if (owners->count == owners->capacity) {
        int capacity = owners->capacity ? owners->capacity * 2 : 8;
        Folder *folders = realloc(owners->folders, (size_t)capacity * sizeof *folders);
        if (folders) {
            owners->folders = folders;
        }
        char **paths = realloc(owners->paths, (size_t)capacity * sizeof *paths);
        if (paths) {
            owners->paths = paths;
        }
        if (!folders || !paths) {
            return false;
        }
        owners->capacity = capacity;
    }
    owners->paths[owners->count] = strdup(path);
    if (!owners->paths[owners->count]) {
        return false;
    }
    owners->folders[owners->count++] = folder_of(path);
    return true;
}

/* Fails closed: a console folder or config that cannot be listed, read or
 * understood may be a collection's, so no cache is built while one is. A
 * folder with no config.json is no console. */
static __attribute__((noinline)) void owners_read(Owners *owners, const char *sd)
{
    owners->read = true;
    Paths *p = malloc(sizeof *p);
    if (!p || !mainui_catalog_path(p->resolved, sd, sd, "App/Search/data") ||
        !owner_add(owners, p->resolved)) {
        owners->failed = true;
        snprintf(owners->problem, sizeof owners->problem, "Out of memory");
        free(p);
        return;
    }
    static const char *const kinds[] = {"Emu", "RApp"};
    for (int k = 0; k < 2 && !owners->failed; k++) {
        int length = snprintf(p->directory, sizeof p->directory, "%s/%s", sd, kinds[k]);
        errno = 0;
        DIR *listing =
            length > 0 && length < (int)sizeof p->directory ? opendir(p->directory) : NULL;
        if (!listing) {
            if (errno != ENOENT) {
                owners->failed = true;
                snprintf(owners->problem, sizeof owners->problem, "Cannot list %s", kinds[k]);
            }
            continue;
        }
        for (;;) {
            errno = 0;
            struct dirent *item = readdir(listing);
            if (!item) {
                if (errno) {
                    owners->failed = true;
                    snprintf(owners->problem, sizeof owners->problem, "Cannot list %s", kinds[k]);
                }
                break;
            }
            if (item->d_name[0] == '.') {
                continue;
            }
            int n = snprintf(p->base, sizeof p->base, "%s/%s", p->directory, item->d_name);
            int m = snprintf(p->file, sizeof p->file, "%s/config.json", p->base);
            if (n < 0 || n >= (int)sizeof p->base || m < 0 || m >= (int)sizeof p->file) {
                continue; /* not a path MainUI reads either */
            }
            errno = 0;
            char *text = mainui_read_text(p->file, 1024 * 1024);
            if (!text && (errno == ENOENT || errno == ENOTDIR)) {
                continue;
            }
            cJSON *json = text ? cJSON_Parse(text) : NULL;
            free(text);
            const cJSON *external = cJSON_GetObjectItemCaseSensitive(json, "externalcache");
            const cJSON *rompath = cJSON_GetObjectItemCaseSensitive(json, "rompath");
            if (!cJSON_IsObject(json)) {
                owners->failed = true;
                snprintf(owners->problem, sizeof owners->problem,
                         "Cannot read %s/%.255s/config.json", kinds[k], item->d_name);
            }
            else if (cJSON_IsNumber(external) && external->valuedouble == 1 &&
                     cJSON_IsString(rompath) && *rompath->valuestring &&
                     mainui_catalog_path(p->resolved, sd, p->base, rompath->valuestring) &&
                     !owner_add(owners, p->resolved)) {
                owners->failed = true;
                snprintf(owners->problem, sizeof owners->problem, "Out of memory");
            }
            cJSON_Delete(json);
            if (owners->failed) {
                break;
            }
        }
        closedir(listing);
    }
    free(p);
}

static bool owned(const Owners *owners, const char *path, Folder folder)
{
    for (int i = 0; i < owners->count; i++) {
        if (same_cache(path, folder, owners->paths[i], owners->folders[i])) {
            return true;
        }
    }
    return false;
}

static void owners_free(Owners *owners)
{
    for (int i = 0; i < owners->count; i++) {
        free(owners->paths[i]);
    }
    free(owners->paths);
    free(owners->folders);
}

static int consoles_of(MainUICatalog *catalog, Console *out, int count, int limit)
{
    size_t root = strlen(catalog->sd);
    for (int i = 0; i < catalog->pages[0].count && count < limit; i++) {
        const MainUIEntry *entry = &catalog->pages[0].entries[i];
        const char *config = entry->config;
        size_t length = config ? strlen(config) : 0;
        if (!config || length <= root + 12 || strncmp(config, catalog->sd, root) ||
            config[root] != '/' || strcmp(config + length - 12, "/config.json")) {
            continue;
        }
        Console *console = &out[count];
        *console = (Console){catalog, i, "", false, false, -1};
        snprintf(console->id, sizeof console->id, "%.*s", (int)(length - 12 - root - 1),
                 config + root + 1);
        /* Not a game collection or Search's results (another program's
         * database), nor a standalone launcher, which has no ROM list. */
        console->eligible = !entry->external && !entry->description;
        count++;
    }
    return count;
}

static const MainUIEntry *entry_of(const Console *console)
{
    return &console->catalog->pages[0].entries[console->index];
}

/* builder: the console the cache is built with, which names it. */
static void report(const Console *consoles, int count, int group, int builder, const char *sd,
                   const char *status, const MainUIRebuild *result, const char *error)
{
    const MainUIEntry *entry = entry_of(&consoles[builder]);
    const char *name = base_name(entry->path);
    char destination[MAINUI_PATH_MAX + 64];
    size_t root = strlen(sd);
    const char *relative = !strncmp(entry->path, sd, root) && entry->path[root] == '/'
                               ? entry->path + root + 1
                               : entry->path;
    snprintf(destination, sizeof destination, "%s/%s_cache6.db", relative, name);
    const char *system = consoles[builder].id;
    cJSON *line = cJSON_CreateObject();
    cJSON *systems = cJSON_CreateArray();
    cJSON_AddStringToObject(line, "system", system);
    for (int i = 0; i < count; i++) {
        if (consoles[i].group == group && consoles[i].eligible) {
            cJSON_AddItemToArray(systems, cJSON_CreateString(consoles[i].id));
        }
    }
    cJSON_AddItemToObject(line, "systems", systems);
    cJSON_AddStringToObject(line, "destination", destination);
    cJSON_AddStringToObject(line, "status", status);
    if (result && result->status == MAINUI_REBUILD_OK) {
        cJSON_AddNumberToObject(line, "rows", (double)result->rows);
        if (result->unsynced) {
            cJSON_AddStringToObject(line, "warning", "Published, but flushing its folder failed");
        }
    }
    else {
        cJSON_AddStringToObject(line, "error", error);
    }
    char *text = cJSON_PrintUnformatted(line);
    if (text) {
        puts(text);
        fflush(stdout);
    }
    free(text);
    cJSON_Delete(line);
}

static int usage(const char *problem)
{
    fprintf(stderr,
            "%s\nUsage: MainUI --rebuild-cache (--system Emu/<name> | --system "
            "RApp/<name> ... | --all) [--sd-root DIR]\n",
            problem);
    return 2;
}

int mainui_cache_refresh_main(int argc, char **argv)
{
    stop_requested = 0; /* from a run before, as tests run it again */
    const char *sd = NULL;
#ifdef MAINUI_ONION
    sd = "/mnt/SDCARD";
#endif
    bool all = false;
    const char **requested = calloc((size_t)argc, sizeof *requested);
    int request_count = 0;
    if (!requested) {
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rebuild-cache")) {
            continue;
        }
        if (!strcmp(argv[i], "--all")) {
            all = true;
        }
        else if ((!strcmp(argv[i], "--system") || !strcmp(argv[i], "--sd-root")) && i + 1 < argc) {
            if (!strcmp(argv[i], "--sd-root")) {
                sd = argv[++i];
            }
            else if (!valid_id(argv[++i])) {
                free(requested);
                return usage("--system expects an installed console's folder, such as Emu/FC");
            }
            else {
                requested[request_count++] = argv[i];
            }
        }
        else {
            free(requested);
            return usage("Unknown or incomplete option for --rebuild-cache");
        }
    }
    if (all == (request_count > 0) || !sd) {
        free(requested);
        return usage(!sd ? "--sd-root is required here"
                         : "Give one or more --system, or --all, not both");
    }
    /* The card's root as one absolute path, as MainUI has it: consoles are
     * found within it, whatever folder this was started in. */
    char *root = realpath(sd, NULL);
    struct stat info;
    if (root && (stat(root, &info) || !S_ISDIR(info.st_mode))) {
        free(root);
        root = NULL;
    }
    size_t size = root ? strlen(root) + 32 : 0;
    char *directory = root ? malloc(size) : NULL;
    if (!directory) {
        free(root);
        free(requested);
        return usage("--sd-root is not a folder that can be read");
    }
    sd = root;
    MainUIConfig config;
    snprintf(directory, size, "%s/.tmp_update/config", sd);
    mainui_config_load(&config, directory);
    free(directory);
    MainUICatalog *catalogs[2] = {calloc(1, sizeof(MainUICatalog)),
                                  calloc(1, sizeof(MainUICatalog))};
    int limit = 0, status = 0;
    Folder *folders = NULL;
    Owners owners = {0};
    bool failed = false, busy = false;
    Console *consoles = NULL;
    struct sigaction action = {0};
    action.sa_handler = request_stop;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    MainUICancel cancel = {stop, NULL};
    if (!catalogs[0] || !catalogs[1]) {
        status = 1;
        goto done;
    }
    catalogs[0]->cancel = catalogs[1]->cancel = cancel;
    bool read = mainui_catalog_open(catalogs[0], sd, config.case_sensitive);
    read = mainui_catalog_expert(catalogs[1], sd, config.case_sensitive) && read;
    if (!read) {
        fprintf(stderr, "Cannot read the consoles: %s\n",
                *catalogs[0]->error ? catalogs[0]->error : catalogs[1]->error);
        status = 1;
        goto done;
    }
    limit = catalogs[0]->pages[0].count + catalogs[1]->pages[0].count;
    consoles = calloc((size_t)(limit ? limit : 1), sizeof *consoles);
    if (!consoles) {
        status = 1;
        goto done;
    }
    int count = consoles_of(catalogs[0], consoles, 0, limit);
    count = consoles_of(catalogs[1], consoles, count, limit);
    /* Each request names exactly one console MainUI builds for; nothing is
     * written until all do. */
    for (int r = 0; r < request_count; r++) {
        int found = -1;
        for (int i = 0; i < count; i++) {
            found = !strcmp(consoles[i].id, requested[r]) ? i : found;
        }
        if (found < 0 || !consoles[found].eligible) {
            fprintf(stderr, "%s: %s\n", requested[r],
                    found < 0 ? "no such console installed"
                              : "not a console MainUI builds a ROM list for");
            status = 2;
            goto done;
        }
        consoles[found].requested = true;
    }
    /* One destination for consoles sharing a ROM folder, every console
     * counted, those not asked for and other programs' too. */
    folders = calloc((size_t)(count ? count : 1), sizeof *folders);
    if (!folders) {
        status = 1;
        goto done;
    }
    for (int i = 0; i < count; i++) {
        folders[i] = folder_of(entry_of(&consoles[i])->path);
        for (int j = 0; j <= i; j++) {
            if (same_cache(entry_of(&consoles[i])->path, folders[i], entry_of(&consoles[j])->path,
                           folders[j])) {
                consoles[i].group = j;
                break;
            }
        }
    }
    for (int g = 0; g < count && !status; g++) {
        if (consoles[g].group != g) {
            continue;
        }
        bool wanted = false, shared_elsewhere = false, conflict = false;
        int builder = -1, first = -1;
        for (int i = g; i < count; i++) {
            if (consoles[i].group != g) {
                continue;
            }
            wanted = wanted || consoles[i].requested || (all && consoles[i].eligible);
            shared_elsewhere = shared_elsewhere || !consoles[i].eligible;
            if (consoles[i].eligible) {
                first = first < 0 ? i : first;
                /* Built with the console asked for, whose folder its
                 * relative paths are written from; with --all the first. */
                builder = builder < 0 && consoles[i].requested ? i : builder;
                conflict = conflict || !mainui_catalog_same_build(entry_of(&consoles[first]),
                                                                  entry_of(&consoles[i]));
            }
        }
        if (!wanted) {
            continue;
        }
        builder = builder < 0 ? first : builder;
        if (stop_requested) {
            MainUIRebuild none = {MAINUI_REBUILD_CANCELLED, 0, "", false};
            report(consoles, count, g, builder, catalogs[0]->sd, "cancelled", &none,
                   "Cancelled before it started");
            failed = true;
            continue;
        }
        if (!owners.read && !shared_elsewhere && !conflict) {
            owners_read(&owners, sd);
        }
        if (!shared_elsewhere && !conflict && owners.failed) {
            report(consoles, count, g, builder, catalogs[0]->sd, "error", NULL, owners.problem);
            failed = true;
            continue;
        }
        shared_elsewhere =
            shared_elsewhere ||
            (!conflict && owned(&owners, entry_of(&consoles[builder])->path, folders[builder]));
        if (shared_elsewhere || conflict) {
            report(consoles, count, g, builder, catalogs[0]->sd, "error", NULL,
                   shared_elsewhere ? "Its ROM folder's cache belongs to a game collection or "
                                      "another program"
                                    : "Consoles sharing its ROM folder build it differently");
            failed = true;
            continue;
        }
        /* Its other spellings, if any, are refused above as set
         * differently: the lock taken here is the only one MainUI takes. */
        MainUIRebuild result;
        mainui_catalog_rebuild(consoles[builder].catalog, consoles[builder].index, &result);
        static const char *names[] = {"ok", "busy", "error", "cancelled"};
        report(consoles, count, g, builder, catalogs[0]->sd, names[result.status], &result,
               result.error);
        failed = failed || result.status == MAINUI_REBUILD_ERROR ||
                 result.status == MAINUI_REBUILD_CANCELLED;
        busy = busy || result.status == MAINUI_REBUILD_BUSY;
    }
    if (!status) {
        status = failed ? 1 : busy ? 3 : 0;
    }
done:;
    /* The exit status from the lines written: any failure or cancellation
     * 1, else any busy 3, else 0; invalid requests 2, before any line. */
    free(consoles);
    free(folders);
    owners_free(&owners);
    free(root);
    for (int i = 0; i < 2; i++) {
        if (catalogs[i]) {
            mainui_catalog_close(catalogs[i]);
            free(catalogs[i]);
        }
    }
    free(requested);
    return status;
}
