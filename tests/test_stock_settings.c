/* SPDX-License-Identifier: GPL-3.0-only */
#include "app/render.h"
#include "app/screen_events.h"
#include "app/settings_page.h"
#include "menus/stock_settings.h"
#include "platform/audio.h"
#include "platform/system_config.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "platform/files.h"
#include "ui/theme.h"
#include <SDL/SDL_ttf.h>
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* A process, such as keymon, holding system.json's lock for ms. */
static pid_t hold_system_lock(const char *sd, int ms)
{
    int ready[2];
    assert(pipe(ready) == 0);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        char path[4096];
        snprintf(path, sizeof path, "%s/system.json", sd);
        char held = mainui_file_lock(path) != NULL;
        if (write(ready[1], &held, 1) != 1) {
            _exit(1);
        }
        const struct timespec pause = {ms / 1000, (ms % 1000) * 1000000L};
        nanosleep(&pause, NULL);
        _exit(0); /* the lock goes with the process */
    }
    close(ready[1]);
    char held = 0;
    assert(read(ready[0], &held, 1) == 1 && held);
    close(ready[0]);
    return child;
}

static int saved(const char *sd, const char *key)
{
    cJSON *system = mainui_system_read(sd);
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(system, key);
    int result = cJSON_IsNumber(value) ? value->valueint : -1;
    cJSON_Delete(system);
    return result;
}

/* One press on a value row: exactly one change sound, also at a limit, and
 * none from the selection logic on the following frame. Returns the menu
 * volume that was requested before the sound. */
static int press(MainUIApp *ui, SDLKey key)
{
    unsigned before = mainui_audio_change_requests(NULL);
    assert(mainui_screen_settings_open(ui, key));
    int volume = -2;
    assert(mainui_audio_change_requests(&volume) == before + 1);
    mainui_prepare_frame(ui);
    assert(mainui_audio_change_requests(NULL) == before + 1);
    assert(!*ui->message_title);
    return volume;
}

/* A key written more than once in system.json: one save leaves a single copy
 * with the new value, which is what the next read sees (review of 1.0.3). */
static int duplicates(const char *sd)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/system.json", sd);
    FILE *file = fopen(path, "wb");
    assert(file && fputs("{\"brightness\":7,\"brightness\":2,\"bgmvol\":\"x\",\"bgmvol\":3,"
                         "\"bgmvol\":4,\"other\":{\"kept\":true}}\n",
                         file) >= 0);
    assert(fclose(file) == 0);
    assert(saved(sd, "brightness") == 7); /* cJSON reads the first copy */
    cJSON *values = cJSON_CreateObject();
    assert(values && cJSON_AddNumberToObject(values, "brightness", 8) &&
           cJSON_AddNumberToObject(values, "bgmvol", 5));
    assert(mainui_system_patch(sd, values));
    cJSON_Delete(values);
    assert(saved(sd, "brightness") == 8 && saved(sd, "bgmvol") == 5);
    cJSON *system = mainui_system_read(sd);
    int copies = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, system)
    {
        copies += !strcmp(item->string, "brightness") || !strcmp(item->string, "bgmvol");
    }
    assert(copies == 2);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(system, "other"), "kept")));
    cJSON_Delete(system);
    puts("Duplicate settings keys are replaced by one value");
    return 0;
}

/* A damaged system.json is never rewritten; the reason is shown once. */
static int damaged(const char *sd)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/system.json", sd);
    const char *broken = "{\"brightness\":5,broken\n";
    FILE *file = fopen(path, "wb");
    assert(file && fputs(broken, file) >= 0);
    assert(fclose(file) == 0);
    assert(mainui_system_damaged(sd));
    MainUIApp *ui = calloc(1, sizeof *ui);
    assert(ui);
    ui->running = ui->settings_open = true;
    ui->confirmation = -1;
    ui->sd = sd;
    ui->settings.count = 1;
    ui->settings.rows[0] = SET_BRIGHTNESS;
    ui->settings.values[SET_BRIGHTNESS] = 5;
    assert(mainui_screen_settings_open(ui, SDLK_RIGHT));
    assert(strstr(ui->message_body, "damaged"));
    ui->message_title[0] = ui->message_body[0] = 0;
    assert(mainui_screen_settings_open(ui, SDLK_RIGHT));
    assert(!*ui->message_title); /* not again in this session */
    char text[64] = {0};
    file = fopen(path, "rb");
    assert(file && fread(text, 1, sizeof text - 1, file) > 0);
    fclose(file);
    assert(!strcmp(text, broken));
    free(ui);
    puts("A damaged system.json is reported once and left unchanged");
    return 0;
}

/* Brightness, Menu sound and Sleep timer click on every Left/Right (#10). */
static int sounds(const char *sd)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/system.json", sd);
    FILE *file = fopen(path, "wb");
    assert(file && fputs("{\"brightness\":9,\"bgmvol\":1,\"hibernate\":30}\n", file) >= 0);
    assert(fclose(file) == 0);
    MainUIApp *ui = calloc(1, sizeof *ui);
    assert(ui);
    ui->running = ui->settings_open = true;
    ui->confirmation = -1;
    ui->sd = sd;
    ui->settings.count = 3;
    ui->settings.rows[0] = SET_BRIGHTNESS;
    ui->settings.rows[1] = SET_SOUND;
    ui->settings.rows[2] = SET_SLEEP;
    ui->settings.values[SET_BRIGHTNESS] = 9;
    ui->settings.values[SET_SOUND] = 1;
    ui->settings.values[SET_SLEEP] = 30;
    mainui_prepare_frame(ui); /* initial presentation is silent */
    unsigned start = mainui_audio_change_requests(NULL);
    assert(start == 0);

    press(ui, SDLK_RIGHT);
    assert(ui->settings.values[SET_BRIGHTNESS] == 10 && saved(sd, "brightness") == 10);
    press(ui, SDLK_RIGHT); /* at the maximum: unchanged, still one click */
    assert(ui->settings.values[SET_BRIGHTNESS] == 10);
    press(ui, SDLK_LEFT);
    assert(saved(sd, "brightness") == 9);

    /* Moving the selection keeps its single sound from the frame logic. */
    assert(mainui_screen_settings_open(ui, SDLK_DOWN));
    assert(mainui_audio_change_requests(NULL) == start + 3);
    mainui_prepare_frame(ui);
    assert(mainui_audio_change_requests(NULL) == start + 4);

    /* Menu sound plays at the new volume: silent at 0, also at the minimum. */
    assert(press(ui, SDLK_LEFT) == 0 && saved(sd, "bgmvol") == 0);
    assert(press(ui, SDLK_LEFT) == 0 && ui->settings.values[SET_SOUND] == 0);
    assert(press(ui, SDLK_RIGHT) == 1 && saved(sd, "bgmvol") == 1);

    assert(mainui_screen_settings_open(ui, SDLK_DOWN));
    mainui_prepare_frame(ui);
    press(ui, SDLK_RIGHT); /* the sleep timer wraps 30 -> 0 */
    assert(saved(sd, "hibernate") == 0);
    press(ui, SDLK_LEFT);
    assert(saved(sd, "hibernate") == 30);
    assert(mainui_audio_change_requests(NULL) == start + 10);

    /* Other rows stay silent on Left/Right. */
    ui->settings.rows[2] = SET_ABOUT;
    assert(mainui_screen_settings_open(ui, SDLK_RIGHT));
    assert(mainui_audio_change_requests(NULL) == start + 10);
    free(ui);
    puts("Settings value rows click once per press, at limits too, after the volume change");
    return 0;
}

/* A fake of keymon's live copy, which can fail a write, make the file
 * publication fail (by moving the SD folder away) or change a value as
 * keymon would. */
/* A fake of keymon's live copy. A write to `fail` changes nothing and fails,
 * after `fail_after` writes that work; one may change another value as keymon
 * would. Moving the SD folder away makes the file publication fail. */
static struct {
    const char *keys[4];
    int values[4];
    const char *fail, *move_away, *external_key;
    int fail_after, external_value, gets;
    bool moved;
    char sd[4096], away[4200];
} fake = {.keys = {"brightness", "lumination", "hue", "contrast"}};

static int fake_slot(const char *key)
{
    for (int i = 0; i < 4; i++) {
        if (!strcmp(key, fake.keys[i])) {
            return i;
        }
    }
    return -1;
}

static bool fake_get(void *context, const char *key, int *value)
{
    (void)context;
    fake.gets++;
    int slot = fake_slot(key);
    if (slot >= 0) {
        *value = fake.values[slot];
    }
    return slot >= 0;
}

static bool fake_set(void *context, const char *key, int value)
{
    (void)context;
    int slot = fake_slot(key);
    if (slot < 0) {
        return true;
    }
    if (fake.fail && !strcmp(key, fake.fail) && fake.fail_after-- <= 0) {
        if (fake.external_key) {
            fake.values[fake_slot(fake.external_key)] = fake.external_value;
            fake.external_key = NULL; /* once */
        }
        return false;
    }
    fake.values[slot] = value;
    if (fake.move_away && !fake.moved && !strcmp(key, fake.move_away)) {
        assert(!rename(fake.sd, fake.away));
        fake.moved = true;
    }
    return true;
}

static void fake_back(void)
{
    if (fake.moved) {
        assert(!rename(fake.away, fake.sd));
    }
    fake.fail = fake.move_away = fake.external_key = NULL;
    fake.fail_after = 0;
    fake.moved = false;
}

/* A save that fails after keymon's live values changed puts them back, so the
 * live value, the file and the shown value agree again (interaction review
 * F6). When one cannot be put back, or something else changed it, the save
 * says so and Settings shows the value in effect (rebuild review C1). */
static int monitor(const char *config, const char *sd)
{
    static const MainUISettingsMonitor live = {fake_get, fake_set, NULL};
    mainui_system_set_monitor(&live);
    snprintf(fake.sd, sizeof fake.sd, "%s", sd);
    snprintf(fake.away, sizeof fake.away, "%s.away", sd);
    char path[4200];
    snprintf(path, sizeof path, "%s/system.json", sd);
    FILE *file = fopen(path, "w");
    assert(file);
    fputs("{\"brightness\":7,\"lumination\":5,\"hue\":10,\"contrast\":10,\"other\":1}\n", file);
    fclose(file);
    memcpy(fake.values, (int[]){7, 5, 10, 10}, sizeof fake.values);
    MainUIStockSettings settings = {.count = 1, .rows = {SET_BRIGHTNESS}};
    settings.values[SET_BRIGHTNESS] = 7;

    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_SAVED);
    assert(settings.values[SET_BRIGHTNESS] == 8 && fake.values[0] == 8 &&
           saved(sd, "brightness") == 8 && saved(sd, "other") == 1);

    fake.move_away = "brightness"; /* the file cannot be replaced */
    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_NOT_SAVED);
    fake_back();
    assert(settings.values[SET_BRIGHTNESS] == 8 && fake.values[0] == 8 &&
           saved(sd, "brightness") == 8);

    /* Nor can the live value be put back: Settings shows the 9 in effect. */
    fake.move_away = fake.fail = "brightness";
    fake.fail_after = 1;
    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_PARTLY);
    fake_back();
    assert(settings.values[SET_BRIGHTNESS] == 9 && fake.values[0] == 9 &&
           saved(sd, "brightness") == 8);
    /* Leaving and reopening Settings keeps showing the live 9 (review N3),
     * and the next press starts from it and saves. */
    MainUIStockSettings reopened = {0};
    mainui_stock_settings_load(&reopened, config, sd, 0);
    assert(reopened.values[SET_BRIGHTNESS] == 9);
    for (int i = 0; i < reopened.count; i++) {
        if (reopened.rows[i] == SET_BRIGHTNESS) {
            reopened.selected = i;
        }
    }
    assert(mainui_stock_setting_adjust(&reopened, sd, -1) == MAINUI_SETTINGS_SAVED);
    assert(reopened.values[SET_BRIGHTNESS] == 8 && fake.values[0] == 8 &&
           saved(sd, "brightness") == 8);
    settings.values[SET_BRIGHTNESS] = 8;
    /* The brightness combo lowered the live level to 3 while Settings still
     * shows 8: Right steps from 3 to 4. */
    fake.values[0] = 3;
    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_SAVED);
    assert(settings.values[SET_BRIGHTNESS] == 4 && fake.values[0] == 4 &&
           saved(sd, "brightness") == 4);
    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_SAVED);
    assert(settings.values[SET_BRIGHTNESS] == 5 && saved(sd, "brightness") == 5);
    settings.values[SET_BRIGHTNESS] = 8;
    fake.values[0] = 8;
    assert(mainui_stock_setting_adjust(&settings, sd, -1) == MAINUI_SETTINGS_SAVED);
    assert(mainui_stock_setting_adjust(&settings, sd, 1) == MAINUI_SETTINGS_SAVED);
    assert(settings.values[SET_BRIGHTNESS] == 8 && saved(sd, "brightness") == 8);

    /* Display: the third live value cannot be written; the two before it go
     * back, so nothing changed. */
    cJSON *display = cJSON_Parse("{\"lumination\":6,\"hue\":11,\"contrast\":12}");
    fake.fail = "contrast";
    assert(mainui_system_patch_result(sd, display) == MAINUI_SETTINGS_NOT_SAVED);
    fake_back();
    assert(fake.values[1] == 5 && fake.values[2] == 10 && fake.values[3] == 10);
    assert(saved(sd, "lumination") == 5 && saved(sd, "contrast") == 10);
    /* keymon changed hue meanwhile: that value stays, and the save says so. */
    fake.fail = "contrast";
    fake.external_key = "hue";
    fake.external_value = 3;
    assert(mainui_system_patch_result(sd, display) == MAINUI_SETTINGS_PARTLY);
    fake_back();
    assert(fake.values[1] == 5 && fake.values[2] == 3 && fake.values[3] == 10);
    int value = 0;
    assert(mainui_system_live_value(sd, "hue", &value) && value == 3);
    /* Display opens with the live hue 3; saturation, not kept live, comes
     * from the file. */
    assert(saved(sd, "hue") == 10);
    MainUISettingsPage page;
    mainui_settings_page_open(&page, SET_DISPLAY, sd, NULL);
    assert(page.values[1] == 3 && page.values[0] == 5 && page.values[3] == 10);
    /* About, opened by its worker thread, needs none of them: keymon's
     * memory is left to the UI thread. */
    int gets = fake.gets;
    mainui_settings_page_open(&page, SET_ABOUT, sd, NULL);
    assert(fake.gets == gets);
    assert(!mainui_system_live_value(sd, "other", &value));
    /* And a successful patch changes all of them. */
    assert(mainui_system_patch_result(sd, display) == MAINUI_SETTINGS_SAVED);
    assert(fake.values[1] == 6 && fake.values[2] == 11 && fake.values[3] == 12 &&
           saved(sd, "hue") == 11);
    cJSON_Delete(display);
    /* keymon holds system.json's lock while it reads the file: a save waits
     * up to 300 ms for it, so a quick run of Display changes is not refused,
     * and gives up after that. */
    display = cJSON_Parse("{\"lumination\":7}");
    pid_t holder = hold_system_lock(sd, 100);
    assert(mainui_system_patch_result(sd, display) == MAINUI_SETTINGS_SAVED);
    assert(waitpid(holder, NULL, 0) == holder && saved(sd, "lumination") == 7);
    cJSON_Delete(display);
    display = cJSON_Parse("{\"lumination\":8}");
    holder = hold_system_lock(sd, 5000);
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    assert(mainui_system_patch_result(sd, display) == MAINUI_SETTINGS_NOT_SAVED);
    clock_gettime(CLOCK_MONOTONIC, &end);
    long waited = (end.tv_sec - start.tv_sec) * 1000 + (end.tv_nsec - start.tv_nsec) / 1000000;
    assert(waited >= 280 && waited < 1500 && saved(sd, "lumination") == 7);
    kill(holder, SIGKILL);
    assert(waitpid(holder, NULL, 0) == holder);
    cJSON_Delete(display);
    mainui_system_set_monitor(NULL);
    puts("A failed settings save puts keymon's live values back, or says it could not");
    return 0;
}

/* A value missing from system.json, or not a number, shows stock's default:
 * brightness 7, Menu sound 8, no sleep. */
/* main-menu.json's "settings" as text, then the rows it gives. */
static void rows_for(const char *config, const char *sd, const char *json, int model,
                     const MainUISettingKind *expected, int count)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/main-menu.json", config);
    if (json) {
        FILE *file = fopen(path, "wb");
        assert(file && fputs(json, file) >= 0 && fclose(file) == 0);
    }
    else {
        remove(path);
    }
    MainUIStockSettings settings;
    mainui_stock_settings_load(&settings, config, sd, model);
    assert(settings.count == count);
    for (int i = 0; i < count; i++) {
        assert(settings.rows[i] == expected[i]);
    }
}

/* Open MainUI's order, not stock's: Shutdown, Brightness, Wi-Fi, Menu
 * sound, Sleep timer, Display, Tweaks, Themes, Change language, About device.
 * A list keeps its own order; an object's rows come first, the rest after
 * in the default order. sd has Themes' and Tweaks' launchers. */
static int order(const char *config, const char *sd)
{
    const MainUISettingKind all[] = {SET_SHUTDOWN, SET_BRIGHTNESS, SET_WIFI,   SET_SOUND,
                                     SET_SLEEP,    SET_DISPLAY,    SET_TWEAKS, SET_THEMES,
                                     SET_LANGUAGE, SET_ABOUT};
    rows_for(config, sd, NULL, 354, all, 10);
    rows_for(config, sd, "{\"settings\":{}}", 354, all, 10);
    /* The original Mini has no Wi-Fi. */
    const MainUISettingKind mini[] = {SET_SHUTDOWN, SET_BRIGHTNESS, SET_SOUND,
                                      SET_SLEEP,    SET_DISPLAY,    SET_TWEAKS,
                                      SET_THEMES,   SET_LANGUAGE,   SET_ABOUT};
    rows_for(config, sd, NULL, 283, mini, 9);
    const MainUISettingKind listed[] = {SET_ABOUT, SET_SHUTDOWN, SET_BRIGHTNESS};
    rows_for(config, sd, "{\"settings\":[\"about\",\"shutdown\",\"brightness\"]}", 354, listed, 3);
    const MainUISettingKind object[] = {SET_DISPLAY, SET_SHUTDOWN, SET_BRIGHTNESS,
                                        SET_WIFI,    SET_SOUND,    SET_SLEEP,
                                        SET_TWEAKS,  SET_THEMES,   SET_LANGUAGE};
    rows_for(config, sd, "{\"settings\":{\"display\":true,\"shutdown\":true,\"about\":false}}", 354,
             object, 9);
    /* Nothing allowed: every row, in the default order. */
    rows_for(config, sd, "{\"settings\":[]}", 354, all, 10);
    puts("Settings in Open MainUI's order; a list keeps its own");
    return 0;
}

/* main-menu.json under config allows no usable row (an empty list, every
 * row false, or only Themes and Tweaks, whose apps sd lacks): every row
 * shown, in the default order, Wi-Fi only on a model that has it. */
static int fallback(const char *config, const char *sd)
{
    const MainUISettingKind all[] = {SET_SHUTDOWN, SET_BRIGHTNESS, SET_WIFI,     SET_SOUND,
                                     SET_SLEEP,    SET_DISPLAY,    SET_LANGUAGE, SET_ABOUT};
    const MainUISettingKind mini[] = {SET_SHUTDOWN, SET_BRIGHTNESS, SET_SOUND, SET_SLEEP,
                                      SET_DISPLAY,  SET_LANGUAGE,   SET_ABOUT};
    const int models[] = {0, 283, 354, 284};
    for (unsigned i = 0; i < sizeof models / sizeof *models; ++i) {
        MainUIStockSettings settings;
        mainui_stock_settings_load(&settings, config, sd, models[i]);
        bool original = models[i] == 283;
        assert(settings.count == (original ? 7 : 8));
        for (int row = 0; row < settings.count; ++row) {
            assert(settings.rows[row] == (original ? mini : all)[row]);
        }
    }
    puts("Settings with no usable row show every row, in the default order");
    return 0;
}

static int defaults(const char *config, const char *sd)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/system.json", sd);
    const char *files[] = {"{}\n", "{\"brightness\":\"9\",\"bgmvol\":\"x\",\"hibernate\":null}\n"};
    for (int i = 0; i < 2; i++) {
        FILE *file = fopen(path, "wb");
        assert(file && fputs(files[i], file) >= 0 && fclose(file) == 0);
        MainUIStockSettings settings;
        mainui_stock_settings_load(&settings, config, sd, 0);
        assert(settings.values[SET_BRIGHTNESS] == 7 && settings.values[SET_SOUND] == 8 &&
               settings.values[SET_SLEEP] == 0);
    }
    /* Display's Colors without a usable lumination: 10 on the Mini+ (354)
     * and Mini Flip (285), 7 on the Mini (283) and an unknown model; hue,
     * saturation and contrast 10 on all. A saved lumination is kept. */
    char runtime[4096], model_path[4200];
    snprintf(runtime, sizeof runtime, "%s/runtime", sd);
    assert(!mkdir(runtime, 0755) || errno == EEXIST);
    snprintf(model_path, sizeof model_path, "%s/deviceModel", runtime);
    const char *systems[] = {"{}\n", "{\"lumination\":21}\n", "{\"lumination\":7}\n"};

    const struct {
        const char *model;
        int lumination[3];
    } models[] = {{"283", {7, 7, 7}}, {"354", {10, 10, 7}}, {"285", {10, 10, 7}}, {"", {7, 7, 7}}};

    for (size_t m = 0; m < sizeof models / sizeof *models; m++) {
        FILE *file = fopen(model_path, "wb");
        assert(file && fputs(models[m].model, file) >= 0 && fclose(file) == 0);
        for (int i = 0; i < 3; i++) {
            file = fopen(path, "wb");
            assert(file && fputs(systems[i], file) >= 0 && fclose(file) == 0);
            MainUISettingsPage page;
            mainui_settings_page_open(&page, SET_DISPLAY, sd, runtime);
            assert(page.values[0] == models[m].lumination[i] && page.values[1] == 10 &&
                   page.values[2] == 10 && page.values[3] == 10);
        }
    }
    puts("Missing Settings values show stock's defaults");
    return 0;
}

/* A one-colour 4x4 image at <directory>/skin/<name>. */
static void icon(const char *directory, const char *name, Uint32 colour)
{
    char path[4200];
    snprintf(path, sizeof path, "%s/skin", directory);
    assert(!mkdir(directory, 0755) || errno == EEXIST);
    assert(!mkdir(path, 0755) || errno == EEXIST);
    snprintf(path, sizeof path, "%s/skin/%s", directory, name);
    SDL_Surface *surface = SDL_CreateRGBSurface(SDL_SWSURFACE, 4, 4, 32, 0xff0000, 0xff00, 0xff, 0);
    assert(surface && !SDL_FillRect(surface, NULL, colour) && !SDL_SaveBMP(surface, path));
    SDL_FreeSurface(surface);
}

static Uint32 colour_of(SDL_Surface *surface)
{
    assert(surface);
    SDL_Surface *copy = SDL_CreateRGBSurface(SDL_SWSURFACE, 1, 1, 32, 0xff0000, 0xff00, 0xff, 0);
    SDL_Rect one = {1, 1, 1, 1};
    assert(copy && !SDL_BlitSurface(surface, &one, copy, NULL));
    Uint32 pixel = *(Uint32 *)copy->pixels & 0xffffff;
    SDL_FreeSurface(copy);
    return pixel;
}

/* Sleep timer's icon: the active theme's icon-sleep-48.png, else its About
 * device icon, so a theme keeps one look; only then the built-in theme's,
 * the same way. About device keeps its own. In work, base-0 to base-3 are
 * the built-in theme's files without its skin folder (the case's). */
static int icons(const char *work)
{
    assert(SDL_Init(0) == 0 && TTF_Init() == 0);

    enum {
        SLEEP = 0xff0000,
        INFO = 0x00ff00,
        BASE_SLEEP = 0x0000ff,
        BASE_INFO = 0xffff00
    };

    static const struct {
        bool sleep, info, base_sleep;
        Uint32 expected;
    } cases[] = {{true, true, true, SLEEP},
                 {false, true, true, INFO},
                 {false, false, true, BASE_SLEEP},
                 {false, false, false, BASE_INFO}};

    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        char active[4096], base[4096];
        snprintf(active, sizeof active, "%s/active-%zu", work, i);
        snprintf(base, sizeof base, "%s/base-%zu", work, i);
        icon(base, "icon-device-info-48.png", BASE_INFO);
        if (cases[i].base_sleep) {
            icon(base, "icon-sleep-48.png", BASE_SLEEP);
        }
        assert(!mkdir(active, 0755) || errno == EEXIST);
        if (cases[i].sleep) {
            icon(active, "icon-sleep-48.png", SLEEP);
        }
        if (cases[i].info) {
            icon(active, "icon-device-info-48.png", INFO);
        }
        static MainUITheme theme;
        assert(mainui_theme_open(&theme, active, base, &config));
        const MainUISettingsArtwork *art = mainui_theme_settings_artwork(&theme);
        assert(colour_of(art->icons[SET_SLEEP]) == cases[i].expected);
        assert(colour_of(art->icons[SET_ABOUT]) == (cases[i].info ? INFO : BASE_INFO));
        assert(art->icons[SET_SLEEP] != art->icons[SET_ABOUT]);
        mainui_theme_close(&theme);
    }
    TTF_Quit();
    SDL_Quit();
    puts("Sleep timer's own icon, else its theme's About device icon");
    return 0;
}

int main(int argc, char **argv)
{
    assert(argc == 3 || argc == 4);
    if (argc == 4 && !strcmp(argv[3], "sounds")) {
        return sounds(argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "duplicates")) {
        return duplicates(argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "damaged")) {
        return damaged(argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "icons")) {
        return icons(argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "order")) {
        return order(argv[1], argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "fallback")) {
        return fallback(argv[1], argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "defaults")) {
        return defaults(argv[1], argv[2]);
    }
    if (argc == 4 && !strcmp(argv[3], "monitor")) {
        return monitor(argv[1], argv[2]);
    }
    /* A fourth argument names a mode: an unknown one is a mistake. */
    assert(argc == 3);
    MainUIStockSettings settings;
    mainui_stock_settings_load(&settings, argv[1], argv[2], 0);
    assert(settings.count == 3);
    assert(settings.rows[0] == SET_DISPLAY && settings.rows[1] == SET_BRIGHTNESS &&
           settings.rows[2] == SET_ABOUT);
    assert(!strcmp(mainui_stock_setting_icon(SET_SHUTDOWN), "skin/icon-Shutdown.png"));
    assert(!strcmp(mainui_stock_setting_label(SET_SOUND), "Menu sound"));
    assert(!strcmp(mainui_stock_setting_label(SET_WIFI), "Wi-Fi"));
    puts("Stock Settings whitelist and reference labels verified");
    return 0;
}
