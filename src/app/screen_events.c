/* SPDX-License-Identifier: GPL-3.0-only */
#include "app/screen_events.h"
#include "app/display_repair.h"
#include "app/loop.h"
#include "app/pdf.h"
#include "app/positions.h"
#include "app/render.h"
#include "app/wifi_power.h"
#include "catalog/saved_actions.h"
#include "localization/language.h"
#include "menus/favorite_context.h"
#include "platform/audio.h"
#include "platform/device_request.h"
#include "platform/files.h"
#include "platform/input.h"
#include "platform/launch.h"
#include "platform/menu_button.h"
#include "platform/system_config.h"
#include "platform/timing.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool mainui_launch_tool(const char *directory, const char *sd, const MainUILaunchSource *source,
                        const char *label, const char *launch, int type, char error[256])
{
    char resolved[4096];
    FILE *file = mainui_catalog_path(resolved, sd, sd, launch) ? fopen(resolved, "rb") : NULL;
    if (!file) {
        snprintf(error, 256, "The configured launcher is unavailable.");
        return false;
    }
    fclose(file);
    cJSON *record = cJSON_CreateObject();
    bool ok = record && cJSON_AddStringToObject(record, "label", label) &&
              cJSON_AddStringToObject(record, "launch", launch) &&
              cJSON_AddStringToObject(record, "rompath", launch) &&
              cJSON_AddNumberToObject(record, "type", type) &&
              cJSON_AddBoolToObject(record, "app_action", true) &&
              mainui_session_launch(directory, source, record, error);
    cJSON_Delete(record);
    return ok;
}

/* Arabic and Bengali need their letters joined and reordered, which the
 * SDL_ttf Onion uses cannot do. A library preloaded by Onion's runtime.sh can,
 * and it decides that when it starts MainUI: a change to or from these
 * languages restarts MainUI. */
static bool shaped_language(const char *filename)
{
    return !strcmp(filename, "ar.lang") || !strcmp(filename, "bn.lang");
}

bool mainui_screen_language_open(MainUIApp *ui, SDLKey key)
{
    if (!ui->language_open) {
        return false;
    }
    if (key == SDLK_ESCAPE) {
        ui->language_open = false;
        mainui_languages_close(&ui->languages);
    }
    else if ((key == SDLK_UP || key == SDLK_DOWN) && ui->languages.count) {
        ui->languages.selected =
            (ui->languages.selected + (key == SDLK_UP ? ui->languages.count - 1 : 1)) %
            ui->languages.count;
        if (ui->languages.selected < ui->languages.start) {
            ui->languages.start = ui->languages.selected;
        }
        else if (ui->languages.selected >= ui->languages.start + 6) {
            ui->languages.start = ui->languages.selected - 5;
        }
    }
    else if (key == SDLK_RETURN) {
        const char *chosen =
            ui->languages.selected >= 0 && ui->languages.selected < ui->languages.count
                ? ui->languages.entries[ui->languages.selected].filename
                : "en.lang";
        bool language_font = strncmp(chosen, "en.lang", 7) != 0;
        cJSON *system = mainui_system_read(ui->sd);
        const cJSON *current = cJSON_GetObjectItemCaseSensitive(system, "language");
        const char *previous = cJSON_IsString(current) ? current->valuestring : "en.lang";
        bool shaping =
            strcmp(previous, chosen) && (shaped_language(previous) || shaped_language(chosen));
        cJSON_Delete(system);
        if (mainui_language_select(&ui->languages, ui->sd)) {
            ui->language_open = false;
            mainui_languages_close(&ui->languages);
            ui->cached_start = -1;
            /* Stock reloads its fonts on a language change. The built-in
             * fallback differs by language, so when the theme relies on it,
             * restart MainUI (Onion starts it again) and resume Settings. */
            bool fonts = ui->theme.fallback_font_used && language_font != ui->theme.language_font;
            if ((fonts || shaping) && ui->handoff_dir) {
                MainUIStack legacy;
                cJSON *resume = mainui_session_snapshot(
                    MAINUI_MENU_SETTINGS, NULL, NULL, &ui->settings_view, &ui->home_view, &legacy);
                char error[256] = "";
                if (resume && mainui_launch_publish_restart(ui->handoff_dir, resume, error)) {
                    ui->running = false;
                }
                else {
                    fprintf(stderr, "Language changed; it applies fully at the next start: %s\n",
                            error);
                }
                cJSON_Delete(resume);
            }
        }
        else {
            snprintf(ui->message_title, 256, "Language");
            snprintf(ui->message_body, 256, "Could not load or save language.");
        }
    }
    return true;
}

/* Open a confirmation. When A opened it, A must be released and pressed again
 * to confirm: key repeat from the press that opened it never counts. */
static void open_confirmation(MainUIApp *ui, int action)
{
    ui->confirmation = action;
    ui->return_latched = ui->held[SDLK_RETURN];
}

void mainui_settings_save_failed(MainUIApp *ui, MainUISettingsResult result)
{
    /* A damaged file is explained once per session, not on every press. */
    bool damaged = mainui_system_damaged(ui->sd);
    if (!damaged || !ui->system_damage_reported) {
        snprintf(ui->message_title, 256, "Settings");
        snprintf(ui->message_body, 256, "%s",
                 damaged ? "system.json is damaged, so settings are not saved. "
                           "Repair it on a computer."
                 : result == MAINUI_SETTINGS_PARTLY
                     ? "Could not save system.json, and the change could not be "
                       "fully undone."
                     : "Could not save system.json.");
    }
    else {
        fprintf(stderr, "Setting not saved: system.json is damaged\n");
    }
    ui->system_damage_reported |= damaged;
}

bool mainui_screen_settings_open(MainUIApp *ui, SDLKey key)
{
    if (!ui->settings_open) {
        return false;
    }
    if (key == SDLK_ESCAPE) {
        ui->settings_open = false;
    }
    else if ((key == SDLK_UP || key == SDLK_DOWN) && ui->settings.count) {
        ui->settings.selected =
            (ui->settings.selected + (key == SDLK_UP ? ui->settings.count - 1 : 1)) %
            ui->settings.count;
        if (ui->settings.selected < ui->settings.start) {
            ui->settings.start = ui->settings.selected;
        }
        else if (ui->settings.selected >= ui->settings.start + 6) {
            ui->settings.start = ui->settings.selected - 5;
        }
    }
    else if ((key == SDLK_LEFT || key == SDLK_RIGHT) && ui->settings.count &&
             (ui->settings.rows[ui->settings.selected] == SET_BRIGHTNESS ||
              ui->settings.rows[ui->settings.selected] == SET_SOUND ||
              ui->settings.rows[ui->settings.selected] == SET_SLEEP)) {
        MainUISettingsResult saved =
            mainui_stock_setting_adjust(&ui->settings, ui->sd, key == SDLK_LEFT ? -1 : 1);
        if (saved != MAINUI_SETTINGS_SAVED) {
            mainui_settings_save_failed(ui, saved);
        }
        if (ui->device_enabled) {
            if (ui->settings.rows[ui->settings.selected] == SET_BRIGHTNESS &&
                !mainui_device_brightness(&ui->device_adapter,
                                          ui->settings.values[SET_BRIGHTNESS])) {
                snprintf(ui->message_title, 256, "Brightness");
                snprintf(ui->message_body, 256, "Could not apply display brightness.");
            }
            mainui_device_settings_changed(&ui->device_adapter);
        }
        if (ui->settings.rows[ui->settings.selected] == SET_SOUND) {
            mainui_audio_volume(ui->settings.values[SET_SOUND]);
        }
        /* Stock clicks on every press of these rows, also at a limit where the
         * value stays. After the volume change, so Menu sound plays at the new
         * level and is silent at 0. The selection does not move, so the
         * selection-change sound in mainui_prepare_frame() stays quiet (#10). */
        mainui_audio_change();
    }
    else if ((key == SDLK_LEFT || key == SDLK_RIGHT) && ui->settings.count &&
             ui->settings.rows[ui->settings.selected] == SET_WIFI) {
        /* Left turns Wi-Fi off and Right on, as on the Wi-Fi page; a held
         * direction asks once. */
        if (!ui->key_repeat) {
            mainui_wifi_request(ui, key == SDLK_RIGHT);
            mainui_audio_change();
        }
    }
    else if (key == SDLK_RETURN && ui->settings.count &&
             ui->settings.rows[ui->settings.selected] == SET_LANGUAGE) {
        if (mainui_languages_open(&ui->languages, ui->sd, ui->theme.fallback)) {
            ui->language_open = true;
        }
        else {
            snprintf(ui->message_title, 256, "Language");
            snprintf(ui->message_body, 256, "No readable language files.");
        }
        /* Held, the press that opened it never picks a language, nor closes
         * the message that says there is none. */
        ui->return_latched = ui->held[SDLK_RETURN];
    }
    else if (key == SDLK_RETURN && ui->settings.count &&
             (ui->settings.rows[ui->settings.selected] == SET_THEMES ||
              ui->settings.rows[ui->settings.selected] == SET_TWEAKS)) {
        MainUISettingKind kind = ui->settings.rows[ui->settings.selected];
        ui->launch_pending =
            ui->handoff_dir &&
            mainui_launch_tool(ui->handoff_dir, ui->sd, &ui->launch_source,
                               mainui_stock_setting_label(kind),
                               kind == SET_THEMES ? "/mnt/SDCARD/App/ThemeSwitcher/launch.sh"
                                                  : "/mnt/SDCARD/App/Tweaks/launch.sh",
                               3, ui->message_body);
        if (!ui->launch_pending) {
            snprintf(ui->message_title, 256, "Launch unavailable");
            if (!ui->handoff_dir) {
                snprintf(ui->message_body, 256, "No runtime handoff directory configured.");
            }
        }
    }
    else if (key == SDLK_RETURN && ui->settings.count &&
             ui->settings.rows[ui->settings.selected] == SET_SHUTDOWN) {
        open_confirmation(ui, CONTEXT_SHUTDOWN);
    }
    else if (key == SDLK_RETURN && ui->settings.count &&
             (ui->settings.rows[ui->settings.selected] == SET_DISPLAY ||
              ui->settings.rows[ui->settings.selected] == SET_WIFI ||
              ui->settings.rows[ui->settings.selected] == SET_ABOUT)) {
        MainUISettingKind kind = ui->settings.rows[ui->settings.selected];
        if (kind == SET_ABOUT && ui->device_enabled) {
            /* Cached/pending background readings are applied before the next frame. */
            ui->settings_page = (MainUISettingsPage){.open = true, .kind = SET_ABOUT};
        }
        else {
            mainui_settings_page_open(&ui->settings_page, kind, ui->sd,
                                      ui->device_enabled ? ui->device_adapter.runtime
                                                         : ui->handoff_dir);
        }
        ui->settings_page.managed_device = ui->device_enabled;
        mainui_wifi_page_opened(ui);
        /* Nor does it act on the page's first row. */
        ui->return_latched = ui->held[SDLK_RETURN];
    }
    return true;
}

/* The Apps grid moves as the Games grid does, with its "grid" settings in
 * console-view.json: the D-pad by one app, L1 and R1, and L2 and R2, by a
 * page. */
static void apps_grid_move(MainUIApp *ui, SDLKey key)
{
    MainUIViewport *view = &ui->apps_view;
    int columns = MAINUI_APPS_GRID_COLUMNS, rows = MAINUI_APPS_GRID_ROWS;
    bool wrap = !ui->console_view.grid_no_wrap;
    int horizontal = (key == SDLK_RIGHT) - (key == SDLK_LEFT);
    int vertical = (key == SDLK_DOWN) - (key == SDLK_UP);
    int pages =
        (key == SDLK_BACKSPACE || key == SDLK_PAGEDOWN) - (key == SDLK_TAB || key == SDLK_PAGEUP);
    if (ui->console_view.grid_stock && horizontal) {
        mainui_grid_move_stock(view, horizontal, columns, rows, wrap);
    }
    else if (ui->console_view.grid_stock && vertical) {
        mainui_grid_move_stock_vertical(view, vertical, columns, rows, wrap);
    }
    else if (!wrap && ((horizontal > 0 && view->selected >= view->total - 1) ||
                       (horizontal < 0 && view->selected <= 0))) {
        return;
    }
    else if (horizontal || vertical || pages) {
        mainui_grid_move(view, horizontal, vertical, pages, columns, rows);
    }
}

bool mainui_screen_apps(MainUIApp *ui, SDLKey key)
{
    if (!ui->apps) {
        return false;
    }
    if (key == SDLK_ESCAPE) {
        mainui_catalog_close(ui->apps);
        free(ui->apps);
        ui->apps = NULL;
        ui->menu_view.cached_start = -1;
    }
    else if (key == SDLK_RETURN && ui->apps_view.selected >= 0 &&
             ui->apps_view.selected < ui->apps->pages[0].count) {
        if (ui->handoff_dir) {
            ui->launch_pending =
                mainui_session_launch(ui->handoff_dir, &ui->launch_source, NULL, ui->message_body);
            if (!ui->launch_pending) {
                snprintf(ui->message_title, 256, "Launch unavailable");
            }
            return true;
        }
        MainUIEntry *app = mainui_catalog_entry(ui->apps, ui->apps_view.selected);
        snprintf(ui->message_title, 256, "%s", app->label);
        snprintf(ui->message_body, 256, "App launching requires the Onion runtime.");
        SDL_WM_SetCaption("App launch requires the Onion device runtime", NULL);
    }
    else if (mainui_apps_grid(ui)) {
        apps_grid_move(ui, key);
    }
    else if (key == SDLK_LEFT) {
        /* As in a ROM list: the selected description scrolls again from its
         * start, after the delay. */
        ui->selected_at = SDL_GetTicks();
    }
    else {
        int delta = mainui_input_list_delta(key, 4);
        if (delta) {
            mainui_viewport_move(&ui->apps_view, 4, delta, delta == 1 || delta == -1);
        }
    }
    return true;
}

/* Why a Wi-Fi connection cannot start now, or NULL when nothing runs: a
 * connection or a Wi-Fi switch already under way (one at a time), or
 * something waiting to start after the job running. */
static const char *wifi_busy(const MainUIApp *ui)
{
    const MainUIDeviceJob *job = &ui->device_job;
    if (!job->thread) {
        return NULL;
    }
    int operation = job->queued_operation ? job->queued_operation : job->operation;
    return operation == 3 || operation == 7 ? "Connection in progress. Please wait..."
                                            : "Wi-Fi is busy. Try again in a moment.";
}

bool mainui_screen_name_input_key(MainUIApp *ui, const SDL_keysym *key)
{
    if (!ui->name_input.open) {
        return false;
    }
    MainUINameResult result = mainui_name_input_key(&ui->name_input, key);
    if (ui->settings_keyboard) {
        if (result == NAME_CANCEL) {
            mainui_name_input_close(&ui->name_input);
            ui->settings_page.connect_after_password = false;
            ui->settings_keyboard = 0;
        }
        else if (result == NAME_SUBMIT) {
            size_t length = strlen(ui->name_input.text);
            /* An empty password is an open network's, never one the scan
             * found protected: saved without one, it could not join. */
            bool open = !ui->settings_page.connect_after_password;
            bool valid = ui->settings_keyboard == 1
                             ? length > 0 && length <= 32
                             : (open && length == 0) || (length >= 8 && length <= 63);
            if (valid) {
                if (ui->settings_keyboard == 1) {
                    strcpy(ui->settings_page.ssid, ui->name_input.text);
                }
                else {
                    strcpy(ui->settings_page.password, ui->name_input.text);
                }
                bool connect =
                    ui->settings_keyboard == 2 && ui->settings_page.connect_after_password;
                /* The keyboard closes only once the connection is under way
                 * or queued; a refused request keeps the password typed. */
                if (connect && ui->settings_page.wifi && ui->device_enabled) {
                    const char *busy = wifi_busy(ui);
                    if (!mainui_device_job_start(&ui->device_job, &ui->device_adapter, 3,
                                                 ui->settings_page.ssid,
                                                 ui->settings_page.password)) {
                        memset(ui->settings_page.password, 0, sizeof ui->settings_page.password);
                        snprintf(ui->name_input.error, sizeof ui->name_input.error, "%s",
                                 busy ? busy : "Cannot start connecting.");
                        return true;
                    }
                    snprintf(ui->settings_page.message, sizeof ui->settings_page.message, "%s",
                             mainui_wifi_connecting());
                    ui->settings_page.message_held = false;
                    ui->wifi_connecting = true;
                    /* A new attempt ends the watch on an earlier one. */
                    ui->wifi_join_watch = false;
                    memset(ui->settings_page.password, 0, sizeof ui->settings_page.password);
                }
                ui->settings_page.connect_after_password = false;
                mainui_name_input_close(&ui->name_input);
                ui->settings_keyboard = 0;
            }
            else {
                snprintf(ui->name_input.error, sizeof ui->name_input.error, "%s",
                         ui->settings_keyboard == 1 ? "SSID must contain 1-32 UTF-8 bytes."
                         : open ? "Use 8-63 bytes, or empty for an open network."
                                : "This network needs its password: 8-63 bytes.");
            }
        }
        return true;
    }
    if (ui->media_keyboard) {
        if (result == NAME_SUBMIT) {
            mainui_media_search(&ui->details.media, ui->name_input.text, false);
        }
        if (result != NAME_EDITING) {
            mainui_name_input_close(&ui->name_input);
            ui->media_keyboard = false;
        }
        return true;
    }
    if (ui->search_keyboard) {
        if (result == NAME_CANCEL) {
            mainui_name_input_close(&ui->name_input);
            ui->search_keyboard = false;
            if (ui->search.results) {
                ui->view = ui->search.source_view;
                ui->library = NULL;
                mainui_search_close(&ui->search);
            }
            ui->cached_start = -1;
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(
                ui->theme.title_font, mainui_catalog_heading(ui->catalog), ui->heading_color);
        }
        else if (result == NAME_SUBMIT) {
            MainUIViewport source_view = ui->search.results ? ui->search.source_view : ui->view;
            MainUILaunchSource source = {.section = ui->catalog == ui->expert ? MAINUI_MENU_EXPERT
                                                                              : MAINUI_MENU_GAMES,
                                         .catalog = ui->catalog,
                                         .view = &source_view,
                                         .home = &ui->home_view};
            ui->search_confirm_held = key->sym == SDLK_RETURN;
            if (!mainui_catalog_job_start(&ui->catalog_job, JOB_SEARCH, &source, ui->sd,
                                          ui->config.case_sensitive, ui->config.rows,
                                          ui->name_input.text, ++ui->catalog_generation)) {
                snprintf(ui->name_input.error, sizeof ui->name_input.error, "Cannot start Search.");
            }
        }
        return true;
    }
    if (result == NAME_CANCEL) {
        mainui_name_input_close(&ui->name_input);
    }
    else if (result == NAME_SUBMIT) {
        if (mainui_favorite_edit(&ui->favorite_editor, ui->library, ui->sd, ui->name_action,
                                 ui->name_input.text, &ui->view.selected)) {
            mainui_name_input_close(&ui->name_input);
            /* The list grew or reordered under the old window. */
            mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                  ui->view.selected);
            ui->cached_start = -1;
            ui->selected_at = SDL_GetTicks();
        }
        else {
            snprintf(ui->name_input.error, sizeof ui->name_input.error, "%s",
                     ui->favorite_editor.error);
        }
    }
    return true;
}

static bool screen_message_key(MainUIApp *ui, SDLKey key)
{
    if (!*ui->message_title) {
        return false;
    }
    if (key == SDLK_ESCAPE || key == SDLK_RETURN) {
        *ui->message_title = 0;
        /* A held A that dismissed the message must not act on what is below. */
        ui->return_latched = key == SDLK_RETURN && ui->held[SDLK_RETURN];
    }
    return true;
}

void mainui_markers_refresh(MainUIApp *ui, bool force)
{
    if (!ui->sd || (!force && ui->favorites && !mainui_library_changed(ui->favorites, ui->sd))) {
        return;
    }
    MainUILibrary *fresh = calloc(1, sizeof *fresh);
    if (!fresh || !mainui_library_open(fresh, ui->sd, false)) {
        /* The last markers stay; the next entry point tries again. */
        fprintf(stderr, "Favorite markers unavailable: cannot read Roms/favourite.json\n");
        if (fresh) {
            mainui_library_close(fresh);
        }
        free(fresh);
        return;
    }
    if (ui->favorites) {
        mainui_library_close(ui->favorites);
        free(ui->favorites);
    }
    ui->favorites = fresh;
    mainui_details_markers(&ui->details, ui->favorites);
    ui->cached_start = -1;
}

static bool screen_confirmation_key(MainUIApp *ui, SDLKey key)
{
    if (ui->confirmation < 0) {
        return false;
    }
    if (key == SDLK_ESCAPE) {
        ui->confirmation = -1;
    }
    else if (key == SDLK_RETURN) {
        /* One press acts once: its repeat must not dismiss what follows. */
        ui->return_latched = ui->held[SDLK_RETURN];
        bool ok = false;
        if (ui->confirmation == CONTEXT_DISPLAY_REPAIR) {
            ui->confirmation = -1;
            if (!mainui_display_repair_script_available(ui->sd)) {
                snprintf(ui->settings_page.message, sizeof ui->settings_page.message,
                         "Display refresh unavailable: repair script not found.");
            }
            else if (mainui_display_repair_request(ui->settings_page.selected)) {
                fprintf(stderr, "[display-repair] request saved, exiting MainUI cleanly\n");
                ui->running = false; /* runtime.sh's existing loop relaunches MainUI */
            }
            else {
                snprintf(ui->settings_page.message, sizeof ui->settings_page.message,
                         "Could not prepare the display refresh.");
            }
            return true;
        }
        if (ui->confirmation == CONTEXT_FAVORITE_DELETE) {
            ui->confirmation = -1;
            bool deleted = ui->library &&
                           mainui_favorite_edit(&ui->favorite_editor, ui->library, ui->sd,
                                                CONTEXT_FAVORITE_DELETE, NULL, &ui->view.selected);
            /* Also after a partial failure (folders saved and the list
             * reloaded, its games kept): the window fits the list shown. */
            if (ui->library) {
                mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                      ui->view.selected);
                ui->library->views[ui->library->current + 1] = ui->view;
                ui->selected_at = SDL_GetTicks();
            }
            if (!deleted) {
                snprintf(ui->message_title, sizeof ui->message_title, "%s",
                         mainui_translate(404, "Delete folder"));
                snprintf(ui->message_body, sizeof ui->message_body, "%s",
                         ui->favorite_editor.error);
            }
            /* The Favorite marks in game lists, as after Remove. */
            mainui_markers_refresh(ui, true);
            ui->cached_start = -1;
            return true;
        }
        bool delete_unchanged = false;
        if (ui->confirmation == CONTEXT_DELETE_ROM) {
            ok = !ui->library &&
                 mainui_browser_delete(ui->catalog, &ui->view, ui->config.rows, &delete_unchanged);
            /* A list that cannot be reopened after the deletion leaves the
             * console grid on screen. */
            ui->cached_start = ui->menu_view.cached_start = -1;
            mainui_preview_close(&ui->preview);
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(
                ui->theme.title_font, mainui_catalog_heading(ui->catalog), ui->heading_color);
        }
        if (ui->confirmation == CONTEXT_SHUTDOWN) {
            ok = ui->device_enabled ? mainui_device_power_off(&ui->device_adapter)
                                    : mainui_device_shutdown(ui->handoff_dir);
            ui->launch_pending = ok;
        }
        if (ui->confirmation == CONTEXT_CLEAR_RECENT) {
            ok = mainui_saved_action(ui->sd, true, SAVED_CLEAR, NULL);
        }
        if (ok) {
            mainui_markers_refresh(ui, true);
        }
        if (ok && ui->library && !ui->search.results) {
            ok = mainui_library_reload(ui->library, ui->sd);
            if (ok) {
                mainui_viewport_restore(&ui->view, ui->library->visible_count, ui->config.rows, 0,
                                        0, ui->config.rows - 1);
                ui->cached_start = -1;
            }
        }
        if (!ok) {
            snprintf(ui->message_title, sizeof ui->message_title, "Action unavailable");
            snprintf(ui->message_body, sizeof ui->message_body, "%s",
                     ui->confirmation == CONTEXT_SHUTDOWN ? "Shutdown requires the Onion runtime."
                     : ui->confirmation == CONTEXT_DELETE_ROM ? ui->catalog->error
                                                              : "Could not clear the saved list.");
            /* A refused delete, or one fully undone, leaves the list as it
             * was: shown, its reason is not the list's error, which would
             * keep A and the shortcuts from its other games. */
            if (ui->confirmation == CONTEXT_DELETE_ROM && delete_unchanged) {
                ui->catalog->error[0] = 0;
            }
        }
        ui->confirmation = -1;
    }
    return true;
}

bool mainui_screen_settings_page_key(MainUIApp *ui, SDLKey key)
{
    if (!ui->settings_page.open) {
        return false;
    }
    /* A held switch key's repeats do nothing: they neither ask again nor
     * clear the page's message, such as the failure just shown. */
    if (ui->key_repeat && mainui_settings_page_switch_key(&ui->settings_page, key)) {
        return true;
    }
    ui->settings_keyboard =
        mainui_settings_page_key(&ui->settings_page, key, ui->sd,
                                 ui->device_enabled ? ui->device_adapter.runtime : ui->handoff_dir);
    /* The Wi-Fi switch, as Settings' Wi-Fi row turns it: once per press. */
    if (ui->settings_keyboard == 5 || ui->settings_keyboard == 6) {
        if (!ui->key_repeat) {
            mainui_wifi_request(ui, ui->settings_keyboard == 5);
        }
        ui->settings_keyboard = 0;
    }
    if (ui->settings_page.display_repair_offer) {
        ui->settings_page.display_repair_offer = false;
        if (!ui->display_repair_offered && ui->real_device && !ui->snapshot) {
            ui->display_repair_offered = true;
            open_confirmation(ui, CONTEXT_DISPLAY_REPAIR);
        }
    }
    if (ui->settings_keyboard >= 3) {
        const char *busy = wifi_busy(ui);
        bool started =
            ui->settings_page.wifi &&
            mainui_device_job_start(&ui->device_job, &ui->device_adapter, ui->settings_keyboard,
                                    ui->settings_page.ssid, ui->settings_page.password);
        /* A connection that was not accepted says so (an open network). */
        snprintf(ui->settings_page.message, sizeof ui->settings_page.message, "%s",
                 started && ui->settings_keyboard == 4 ? "Scanning..."
                 : started && (ui->settings_keyboard == 3 || ui->settings_keyboard == 7)
                     ? mainui_wifi_connecting()
                 : !started && (ui->settings_keyboard == 3 || ui->settings_keyboard == 7) &&
                         ui->settings_page.wifi
                     ? (busy ? busy : "Cannot start connecting.")
                     : "");
        if (started) {
            memset(ui->settings_page.password, 0, sizeof ui->settings_page.password);
        }
        if (started && (ui->settings_keyboard == 3 || ui->settings_keyboard == 7)) {
            ui->wifi_join_watch = false;
            ui->settings_page.message_held = false;
            ui->wifi_connecting = true;
        }
        ui->settings_keyboard = 0;
    }
    if (ui->settings_keyboard) {
        mainui_name_input_open(&ui->name_input, &ui->theme, ui->settings_keyboard == 1 ? 151 : 152,
                               ui->settings_keyboard == 1 ? ui->settings_page.ssid
                                                          : ui->settings_page.password);
        ui->name_input.secret = ui->settings_keyboard == 2;
    }
    return true;
}

/* Add the game `record` to Favorites, or remove it from Favorites or
 * Recents (entry->action), as the context menu and the X and Y Favorite
 * shortcut do; the list shown and its markers follow. */
/* True when the Favorite or Recent was added or removed, also if the list
 * shown could not be reloaded after. */
static bool saved_list_update(MainUIApp *ui, const MainUIContextEntry *entry, const cJSON *record)
{
    bool recent = entry->action == CONTEXT_REMOVE_RECENT;
    MainUISavedAction action = entry->action == CONTEXT_ADD_FAVORITE ? SAVED_ADD : SAVED_REMOVE;
    bool ok = entry->action == CONTEXT_REMOVE_FAVORITE
                  ? mainui_favorite_remove(ui->sd, record)
                  : mainui_saved_action(ui->sd, recent, action, record);
    if (ok && entry->action == CONTEXT_REMOVE_FAVORITE) {
        mainui_favorite_editor_close(&ui->favorite_editor);
    }
    bool done = ok;
    if (ok) {
        mainui_markers_refresh(ui, true);
    }
    if (ok && ui->library && !ui->search.results) {
        ok = mainui_library_reload(ui->library, ui->sd);
        if (ok) {
            /* One row fewer: the next row takes the selection, and a gap
             * left below the last row closes. */
            mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                  ui->view.selected);
            ui->cached_start = -1;
        }
    }
    if (!ok) {
        snprintf(ui->message_title, sizeof ui->message_title, "%s", mainui_context_label(entry));
        snprintf(ui->message_body, sizeof ui->message_body, "Could not update the saved list.");
    }
    return done;
}

bool mainui_screen_context_menu_key(MainUIApp *ui, SDLKey key, int *requested_section)
{
    if (!ui->context_open) {
        return false;
    }
    if (key == SDLK_ESCAPE || key == SDLK_RCTRL) {
        ui->context_open = false;
        return true;
    }
    if (key == SDLK_UP || key == SDLK_DOWN) {
        ui->context.selected =
            (ui->context.selected + (key == SDLK_UP ? ui->context.visible_count - 1 : 1)) %
            ui->context.visible_count;
        return true;
    }
    if (key != SDLK_RETURN) {
        return true;
    }
    const MainUIContextEntry *entry =
        &ui->context.entries[ui->context.visible[ui->context.selected]];
    ui->context_open = false;
    (*requested_section) = mainui_context_section(entry->action);
    /* A press used for a row other than Start, in any list, must not repeat
     * into what the row opens or launch the game or app underneath. The
     * release clears this for either mapping. */
    if (entry->action != CONTEXT_START) {
        ui->return_latched = ui->held[SDLK_RETURN];
    }
    if (entry->action == CONTEXT_START) {
        if (ui->handoff_dir) {
            ui->launch_pending = mainui_session_launch(ui->handoff_dir, &ui->launch_source,
                                                       ui->context_record, ui->message_body);
            if (!ui->launch_pending) {
                snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
            }
            return true;
        }
        snprintf(ui->message_title, sizeof ui->message_title, "Launch");
        snprintf(ui->message_body, sizeof ui->message_body,
                 "Launching requires the Onion runtime.");
        return true;
    }
    if (entry->action == CONTEXT_ADD_FAVORITE || entry->action == CONTEXT_REMOVE_RECENT ||
        entry->action == CONTEXT_REMOVE_FAVORITE) {
        saved_list_update(ui, entry, ui->context_record);
        return true;
    }
    if (entry->action == CONTEXT_APP_INFO) {
        MainUIEntry *app = ui->apps ? mainui_catalog_entry(ui->apps, ui->apps_view.selected) : NULL;
        if (app) {
            mainui_app_info_open(&ui->app_info, app->label, app->description);
        }
        return true;
    }
    if (entry->action == CONTEXT_FAVORITE_DELETE) {
        /* It removes the Favorites inside too: asked first. */
        open_confirmation(ui, CONTEXT_FAVORITE_DELETE);
        return true;
    }
    if (entry->action >= CONTEXT_FAVORITE_MOVE && entry->action <= CONTEXT_FAVORITE_SORT) {
        if (entry->action == CONTEXT_FAVORITE_CREATE || entry->action == CONTEXT_FAVORITE_RENAME) {
            ui->name_action = entry->action;
            const char *initial = "";
            if (ui->name_action == CONTEXT_FAVORITE_RENAME) {
                initial = mainui_library_label(ui->library, ui->view.selected);
            }
            if (ui->input_text) {
                initial = ui->input_text;
            }
            mainui_name_input_open(&ui->name_input, &ui->theme,
                                   ui->name_action == CONTEXT_FAVORITE_CREATE ? 400 : 403, initial);
            ui->input_text = NULL;
        }
        else if (mainui_favorite_edit(&ui->favorite_editor, ui->library, ui->sd, entry->action,
                                      NULL, &ui->view.selected)) {
            /* Keep the visible window and scroll only as far as needed to show
             * the selection, also after Paste: a move within the window must
             * not jump the list. */
            mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                  ui->view.selected);
            ui->library->views[ui->library->current + 1] = ui->view;
            ui->cached_start = -1;
            ui->selected_at = SDL_GetTicks();
        }
        else {
            snprintf(ui->message_title, sizeof ui->message_title, "%s",
                     mainui_context_label(entry));
            snprintf(ui->message_body, sizeof ui->message_body, "%s", ui->favorite_editor.error);
        }
        return true;
    }
    if (entry->action == CONTEXT_REFRESH_SYSTEM) {
        if (!mainui_catalog_job_start(&ui->catalog_job, JOB_REFRESH_SYSTEM, &ui->launch_source,
                                      ui->sd, ui->config.case_sensitive, ui->config.rows, NULL,
                                      ++ui->catalog_generation)) {
            snprintf(ui->message_title, sizeof ui->message_title, "Refresh roms");
            snprintf(ui->message_body, sizeof ui->message_body, "Cannot start refresh.");
        }
        return true;
    }
    if (entry->action == CONTEXT_CLEAR_RECENT || entry->action == CONTEXT_SHUTDOWN) {
        open_confirmation(ui, entry->action);
        return true;
    }
    if (entry->action == CONTEXT_DELETE_ROM) {
        open_confirmation(ui, CONTEXT_DELETE_ROM);
        return true;
    }
    if (entry->action == CONTEXT_REFRESH) {
        /* Release inactive console readers too before deleting shared caches.
         * The grid's position is in pages[0] only for a catalog left inside a
         * console; on the grid it is the view, which stays. */
        MainUICatalog *opened[] = {ui->games, ui->expert};
        MainUIViewport *saved[] = {&ui->games_view, &ui->expert_view};
        for (int i = 0; i < 2; ++i) {
            if (opened[i] && opened[i]->depth) {
                *saved[i] = opened[i]->pages[0].view;
                if (opened[i] == ui->catalog && !ui->home && !ui->library) {
                    ui->view = opened[i]->pages[0].view;
                }
            }
            if (opened[i]) {
                while (mainui_catalog_back(opened[i])) {
                }
            }
        }
        if (ui->catalog && !ui->home && !ui->library) {
            mainui_browser_grid_restore(ui->catalog, &ui->view, ui->view.selected);
        }
        ui->cached_start = ui->menu_view.cached_start = -1;
        if (!mainui_catalog_job_start(&ui->catalog_job, JOB_REFRESH_ALL, &ui->launch_source, ui->sd,
                                      ui->config.case_sensitive, ui->config.rows, NULL,
                                      ++ui->catalog_generation)) {
            snprintf(ui->message_title, sizeof ui->message_title, "Refresh all roms");
            snprintf(ui->message_body, sizeof ui->message_body, "Cannot start refresh.");
        }
        return true;
    }
    if (entry->action == CONTEXT_SEARCH && !ui->home && !ui->apps && !ui->library && ui->catalog &&
        ui->catalog->depth) {
        if (!mainui_positions_save(ui->catalog, &ui->view)) {
            fprintf(stderr, "Could not save source ROM-list position.\n");
        }
        ui->search_keyboard = true;
        mainui_name_input_open(&ui->name_input, &ui->theme, 153,
                               ui->input_text ? ui->input_text : "");
        ui->input_text = NULL;
        return true;
    }
    if (entry->action == CONTEXT_THEMES || entry->action == CONTEXT_TWEAKS ||
        entry->action == CONTEXT_SEARCH ||
        (entry->action >= CONTEXT_CUSTOM1 && entry->action <= CONTEXT_CUSTOM3)) {
        const char *launch = *entry->launch ? entry->launch
                             : entry->action == CONTEXT_THEMES
                                 ? "/mnt/SDCARD/App/ThemeSwitcher/launch.sh"
                             : entry->action == CONTEXT_TWEAKS ? "/mnt/SDCARD/App/Tweaks/launch.sh"
                                                               : "/mnt/SDCARD/App/Search/launch.sh";
        ui->launch_pending =
            ui->handoff_dir &&
            mainui_launch_tool(ui->handoff_dir, ui->sd, &ui->launch_source,
                               mainui_context_label(entry), launch, entry->type, ui->message_body);
        if (!ui->launch_pending) {
            snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
            if (!ui->handoff_dir) {
                snprintf(ui->message_body, sizeof ui->message_body,
                         "No runtime handoff directory configured.");
            }
        }
        return true;
    }
    if ((*requested_section) < 0) {
        snprintf(ui->message_title, sizeof ui->message_title, "%s", mainui_context_label(entry));
        snprintf(ui->message_body, sizeof ui->message_body,
                 "This action requires the Onion runtime.");
        return true;
    }
    return false;
}

static bool screen_context_open_key(MainUIApp *ui, SDLKey key)
{
    if (key != SDLK_RCTRL || ui->settings_open) {
        return false;
    }
    cJSON_Delete(ui->context_record);
    ui->context_record = NULL;
    const MainUIContextAction app_actions[] = {CONTEXT_START, CONTEXT_ADD_FAVORITE};
    /* An app's own menu: Info too, when it has a description to show. */
    const MainUIContextAction apps_actions[] = {CONTEXT_START, CONTEXT_ADD_FAVORITE,
                                                CONTEXT_APP_INFO};
    const MainUIContextAction game_actions[] = {CONTEXT_START, CONTEXT_ADD_FAVORITE,
                                                CONTEXT_DELETE_ROM};
    const MainUIContextAction rom_actions[] = {CONTEXT_START, CONTEXT_ADD_FAVORITE,
                                               CONTEXT_DELETE_ROM, CONTEXT_SEARCH,
                                               CONTEXT_REFRESH_SYSTEM};
    const MainUIContextAction recent_actions[] = {CONTEXT_START, CONTEXT_REMOVE_RECENT,
                                                  CONTEXT_CLEAR_RECENT};
    const MainUIContextAction system_actions[] = {CONTEXT_SEARCH, CONTEXT_REFRESH_SYSTEM};
    const MainUIContextAction grid_actions[] = {CONTEXT_REFRESH, CONTEXT_REFRESH_SYSTEM};
    int system_index =
        ui->catalog && ui->catalog->depth ? ui->catalog->pages[0].view.selected : ui->view.selected;
    bool refreshable = ui->catalog && system_index >= 0 &&
                       system_index < ui->catalog->pages[0].count &&
                       !mainui_catalog_external_system(ui->catalog, system_index);
    /* Search, or another external database, is not a ROM folder to refresh. */
    if (ui->apps) {
        ui->context_record = mainui_catalog_record(ui->apps, ui->apps_view.selected);
        MainUIEntry *app =
            ui->context_record ? mainui_catalog_entry(ui->apps, ui->apps_view.selected) : NULL;
        mainui_context_rows(&ui->context, apps_actions,
                            !app                                      ? 0
                            : mainui_app_info_shown(app->description) ? 3
                                                                      : 2);
    }
    else if (ui->library) {
        /* An empty list has no row 0: its slot may hold a removed row. */
        if (ui->view.selected >= 0 && ui->view.selected < ui->library->visible_count &&
            !mainui_library_is_folder(ui->library, ui->view.selected)) {
            ui->context_record = cJSON_Duplicate(
                ui->library->items[ui->library->visible[ui->view.selected]].json, true);
        }
        if (ui->search.results) {
            mainui_context_rows(&ui->context, game_actions, ui->context_record ? 2 : 0);
            mainui_game_menu_apply(&ui->context, &ui->game_menu, MAINUI_GAME_MENU_SEARCH_RESULTS);
        }
        else if (ui->library->recent) {
            mainui_context_rows(&ui->context, recent_actions, ui->context_record ? 3 : 0);
            mainui_game_menu_apply(&ui->context, &ui->game_menu, MAINUI_GAME_MENU_RECENTS);
        }
        else {
            mainui_favorite_context(&ui->context, ui->library, ui->view.selected,
                                    ui->favorite_editor.key != NULL);
            mainui_game_menu_apply(&ui->context, &ui->game_menu, MAINUI_GAME_MENU_FAVORITES);
        }
    }
    else if (ui->home) {
        ui->context = ui->home_context;
    }
    else if (ui->catalog && !ui->catalog->depth) {
        mainui_context_rows(&ui->context, grid_actions, refreshable ? 2 : 1);
        mainui_game_menu_apply(&ui->context, &ui->console_view.menu, MAINUI_GAME_MENU_CONSOLES);
    }
    else {
        if (ui->catalog) {
            ui->context_record = mainui_catalog_record(
                ui->catalog, mainui_browser_index(ui->catalog, ui->view.selected));
        }
        if (ui->catalog && mainui_catalog_external_results(ui->catalog)) {
            /* Its games are other consoles' ROMs, listed by another program:
             * neither deleted from here nor searched in place. */
            mainui_context_rows(&ui->context, app_actions, ui->context_record ? 2 : 0);
        }
        else if (ui->context_record) {
            mainui_context_rows(&ui->context, rom_actions, refreshable ? 5 : 4);
        }
        else {
            mainui_context_rows(&ui->context, system_actions, refreshable ? 2 : 1);
        }
        mainui_game_menu_apply(&ui->context, &ui->game_menu, MAINUI_GAME_MENU_ROMS);
    }
    /* The patched ROM popup uses exact persistent ROM membership,
     * including games assigned to a Favorite folder, read as it is now. */
    mainui_markers_refresh(ui, false);
    const cJSON *rom = cJSON_GetObjectItemCaseSensitive(ui->context_record, "rompath");
    if (cJSON_IsString(rom) && mainui_library_contains(ui->favorites, rom->valuestring)) {
        for (int i = 0; i < ui->context.count; i++) {
            if (ui->context.entries[i].action == CONTEXT_ADD_FAVORITE) {
                ui->context.entries[i].action = CONTEXT_REMOVE_FAVORITE;
            }
        }
    }
    ui->context.selected = 0;
    ui->context_open = ui->context.visible_count > 0;
    return true;
}

bool mainui_screen_home_key(MainUIApp *ui, SDLKey key, int requested_section)
{
    if (!ui->home) {
        return false;
    }
    if (key == SDLK_ESCAPE) {
        /* B has no action on the main menu. */
        return true;
    }
    else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
        mainui_viewport_move(&ui->home_view, 4, key == SDLK_LEFT ? -1 : 1, true);
    }
    else if (key == SDLK_RETURN && (ui->home_view.selected >= 0 || requested_section >= 0)) {
        MainUIMenuSection section = requested_section >= 0
                                        ? (MainUIMenuSection)requested_section
                                        : ui->menu.sections[ui->home_view.selected];
        /* The press that opens a section is used up until released: held, it
         * never reaches what the section shows once read, such as an app. */
        ui->return_latched = ui->held[SDLK_RETURN];
        /* Opening a section reads it again, so changes made outside MainUI
         * show up here; nothing is watched while a screen stays open. */
        mainui_markers_refresh(ui, false);
        if ((section == MAINUI_MENU_GAMES || section == MAINUI_MENU_EXPERT) && ui->sd) {
            MainUICatalog *previous = section == MAINUI_MENU_GAMES ? ui->games : ui->expert;
            MainUIViewport *saved =
                section == MAINUI_MENU_GAMES ? &ui->games_view : &ui->expert_view;
            if (previous && previous->depth) {
                *saved = previous->pages[0].view; /* left from a ROM list */
            }
            ui->launch_source.section = section;
            if (!mainui_catalog_job_start(&ui->catalog_job, JOB_DISCOVER, &ui->launch_source,
                                          ui->sd, ui->config.case_sensitive, ui->config.rows, NULL,
                                          ++ui->catalog_generation)) {
                snprintf(ui->message_title, sizeof ui->message_title, "%s unavailable",
                         section == MAINUI_MENU_GAMES ? "Games" : "Expert");
                snprintf(ui->message_body, sizeof ui->message_body, "Cannot start discovery.");
            }
            return true;
        }
        if (section == MAINUI_MENU_GAMES || section == MAINUI_MENU_EXPERT) {
            if (!(section == MAINUI_MENU_GAMES ? ui->games : ui->expert)) {
                return true; /* no SD card to discover from */
            }
            ui->catalog = section == MAINUI_MENU_GAMES ? ui->games : ui->expert;
            MainUIViewport saved = ui->catalog->depth             ? ui->catalog->pages[0].view
                                   : section == MAINUI_MENU_GAMES ? ui->games_view
                                                                  : ui->expert_view;
            while (ui->catalog->depth) {
                mainui_catalog_back(ui->catalog);
            }
            mainui_browser_grid_restore(ui->catalog, &ui->view, saved.selected);
            ui->home = false;
            ui->cached_start = -1;
            ui->menu_view.cached_start = -1;
        }
        else if (section == MAINUI_MENU_RECENTS || section == MAINUI_MENU_FAVORITES) {
            ui->library = calloc(1, sizeof *ui->library);
            if (!ui->library ||
                !mainui_library_open(ui->library, ui->sd, section == MAINUI_MENU_RECENTS)) {
                /* Stay on the main menu: an unreadable list must not quit. */
                bool recent = section == MAINUI_MENU_RECENTS;
                fprintf(stderr, "Cannot read saved library (%s)\n",
                        recent ? "recentlist.json" : "favourite.json");
                if (ui->library) {
                    mainui_favorite_editor_close(&ui->favorite_editor);
                    mainui_library_close(ui->library);
                }
                free(ui->library);
                ui->library = NULL;
                snprintf(ui->message_title, sizeof ui->message_title, "%s unavailable",
                         recent ? "Recents" : "Favorites");
                snprintf(ui->message_body, sizeof ui->message_body, "Cannot read Roms/%s.",
                         recent ? "recentlist.json" : "favourite.json");
                return true;
            }
            ui->selected_at = SDL_GetTicks();
            ui->preview_sync_once = true;
            ui->systems_view = ui->view;
            MainUIViewport saved = ui->saved_library_views[ui->library->recent ? 1 : 0];
            mainui_viewport_restore(&ui->view, ui->library->visible_count, ui->config.rows,
                                    saved.selected, saved.start, saved.end);
            /* The list may be shorter now (a Favorite removed from a console
             * list): close the gap the old window would leave below it. */
            mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                  ui->view.selected);
            ui->home = false;
            ui->cached_start = -1;
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(
                ui->theme.title_font, mainui_library_heading(ui->library), ui->heading_color);
        }
        else if (section == MAINUI_MENU_SETTINGS) {
            mainui_stock_settings_load(&ui->settings, ui->config_dir, ui->sd,
                                       ui->device_status.model.id);
            ui->settings_open = true;
        }
        else if (section == MAINUI_MENU_APPS) {
            ui->launch_source.section = section;
            if (!mainui_catalog_job_start(&ui->catalog_job, JOB_DISCOVER, &ui->launch_source,
                                          ui->sd, ui->config.case_sensitive, ui->config.rows, NULL,
                                          ++ui->catalog_generation)) {
                snprintf(ui->message_title, sizeof ui->message_title, "Apps unavailable");
                snprintf(ui->message_body, sizeof ui->message_body, "Cannot start discovery.");
            }
        }
        /* Every MAINUI_MENU_* section is handled above. */
    }
    return true;
}

bool mainui_screen_list_key(MainUIApp *ui, SDLKey key)
{
    if (ui->library) {
        bool changed = false;
        if (key == SDLK_ESCAPE) {
            ui->library->views[ui->library->current + 1] = ui->view;
            if (mainui_library_back(ui->library)) {
                changed = true;
            }
            else {
                ui->saved_library_views[ui->library->recent ? 1 : 0] = ui->view;
                mainui_favorite_editor_close(&ui->favorite_editor);
                mainui_library_close(ui->library);
                free(ui->library);
                ui->library = NULL;
                ui->home = true;
                ui->view = ui->systems_view;
                ui->cached_start = -1;
                return true;
            }
        }
        else if (key == SDLK_RETURN) {
            ui->library->views[ui->library->current + 1] = ui->view;
            changed = mainui_library_enter(ui->library, ui->view.selected);
            /* Opening a Favorites folder, or "..", uses the press up. */
            if (changed) {
                ui->return_latched = ui->held[SDLK_RETURN];
            }
            if (!changed && key == SDLK_RETURN && ui->handoff_dir && ui->view.selected >= 0 &&
                ui->view.selected < ui->library->visible_count &&
                !mainui_library_is_folder(ui->library, ui->view.selected)) {
                ui->launch_pending = mainui_session_launch(ui->handoff_dir, &ui->launch_source,
                                                           NULL, ui->message_body);
                if (!ui->launch_pending) {
                    snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
                }
            }
        }
        else {
            int delta = mainui_input_list_delta(key, ui->config.rows);
            if (delta) {
                mainui_viewport_move(&ui->view, ui->config.rows, delta, delta == 1 || delta == -1);
            }
        }
        if (changed) {
            ui->preview_sync_once = true;
            /* The folder's remembered window; an edit since may have changed
             * its size or moved the row it was left from. */
            ui->view = ui->library->views[ui->library->current + 1];
            mainui_viewport_refit(&ui->view, ui->library->visible_count, ui->config.rows,
                                  ui->view.selected);
            ui->cached_start = -1;
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(
                ui->theme.title_font, mainui_library_heading(ui->library), ui->heading_color);
        }
        ui->selected_at = SDL_GetTicks();
        return true;
    }
    if (ui->catalog && !ui->catalog->depth && key != SDLK_RETURN) {
        if (key == SDLK_ESCAPE) {
            ui->home = true;
        }
        else if (mainui_console_mode(ui) == MAINUI_CONSOLE_LIST) {
            /* Listed, as a game list: Up and Down one console, wrapping;
             * Left and Right, R2 and L2 a page. L and R jump by first
             * letter, and L2 with Up and R2 with Down go to the ends, in
             * dispatch_key(). */
            int rows = ui->config.rows;
            int delta = key == SDLK_UP                               ? -1
                        : key == SDLK_DOWN                           ? 1
                        : key == SDLK_LEFT || key == SDLK_TAB        ? -rows
                        : key == SDLK_RIGHT || key == SDLK_BACKSPACE ? rows
                                                                     : 0;
            if (delta) {
                mainui_viewport_move(&ui->view, rows, delta, delta == 1 || delta == -1);
            }
        }
        else {
            /* The carousel is one row: Up and Down do nothing there. */
            bool carousel = mainui_console_mode(ui) == MAINUI_CONSOLE_CAROUSEL;
            int horizontal = (key == SDLK_RIGHT) - (key == SDLK_LEFT);
            /* The grid's Right and Left as console-view.json's "grid" sets
             * them: stock's pages, and no wrapping at the ends. */
            if (!carousel && horizontal && ui->console_view.grid_stock) {
                mainui_grid_move_stock(&ui->view, horizontal, ui->catalog == ui->expert ? 3 : 4,
                                       ui->catalog == ui->expert ? 3 : 2,
                                       !ui->console_view.grid_no_wrap);
                return true;
            }
            /* Stock's Up and Down go round the column within the page, or
             * stop at its ends without "wrap". */
            if (!carousel && ui->console_view.grid_stock && (key == SDLK_UP || key == SDLK_DOWN)) {
                mainui_grid_move_stock_vertical(
                    &ui->view, key == SDLK_DOWN ? 1 : -1, ui->catalog == ui->expert ? 3 : 4,
                    ui->catalog == ui->expert ? 3 : 2, !ui->console_view.grid_no_wrap);
                return true;
            }
            if (!carousel && ui->console_view.grid_no_wrap &&
                ((horizontal > 0 && ui->view.selected >= ui->view.total - 1) ||
                 (horizontal < 0 && ui->view.selected <= 0))) {
                return true;
            }
            if (carousel) {
                /* Which way the row moves, for its slide round the ends. */
                int way = horizontal + (key == SDLK_BACKSPACE || key == SDLK_PAGEDOWN) -
                          (key == SDLK_TAB || key == SDLK_PAGEUP);
                if (way) {
                    ui->menu_view.carousel_direction = way;
                }
            }
            /* With "wrap": false the carousel stops at its ends: Right on
             * the last console and Left on the first do nothing. */
            bool stops = carousel && !ui->console_view.carousel_wrap;
            if (stops && ((horizontal > 0 && ui->view.selected >= ui->view.total - 1) ||
                          (horizontal < 0 && ui->view.selected <= 0))) {
                return true;
            }
            if (carousel && (key == SDLK_TAB || key == SDLK_BACKSPACE)) {
                /* L2/R2 move three consoles, as many as show beside the
                 * selected one, wrapping round as Left and Right do, or
                 * stopping at the ends without "wrap"; L1/R1 move a grid
                 * page (8 or 9), as R2/L2 do in the grid. */
                int jump = key == SDLK_BACKSPACE ? 3 : -3;
                int target = ui->view.selected + jump;
                if (stops) {
                    target = target < 0                 ? 0
                             : target >= ui->view.total ? ui->view.total - 1
                                                        : target;
                }
                else if (ui->view.total > 0) {
                    target = ((target % ui->view.total) + ui->view.total) % ui->view.total;
                }
                if (target == ui->view.selected) {
                    return true;
                }
                /* A three-console shoulder jump replaces the visible window.
                 * Do not animate it as a one-console slide: the previous
                 * selected artwork may no longer be among the five slots. */
                ui->menu_view.carousel_snap = true;
                mainui_grid_restore(&ui->view, ui->view.total, target,
                                    ui->catalog == ui->expert ? 3 : 4,
                                    ui->catalog == ui->expert ? 3 : 2);
                return true;
            }
            int before = ui->view.selected;
            mainui_grid_move(&ui->view, (key == SDLK_RIGHT) - (key == SDLK_LEFT),
                             carousel ? 0 : (key == SDLK_DOWN) - (key == SDLK_UP),
                             /* L2/R2, as stock, and L1/R1 too (the carousel's L2/R2
                              * are above). */
                             (key == SDLK_BACKSPACE || key == SDLK_PAGEDOWN) -
                                 (key == SDLK_TAB || key == SDLK_PAGEUP),
                             ui->catalog == ui->expert ? 3 : 4, ui->catalog == ui->expert ? 3 : 2);
            if (carousel && (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) &&
                ui->view.selected != before) {
                /* L1/R1 page jumps also change the entire visible window. */
                ui->menu_view.carousel_snap = true;
            }
        }
        return true;
    }
    int delta = 0;
    switch (key) {
    case SDLK_ESCAPE:
        if (ui->catalog && mainui_browser_back(ui->catalog, &ui->view)) {
            ui->preview_sync_once = true;
            ui->cached_start = ui->menu_view.cached_start = -1;
        }
        else if (key == SDLK_ESCAPE) {
            ui->running = false;
        }
        break;
    case SDLK_RETURN:
        /* An empty list or grid has nothing to open or launch. */
        if (ui->catalog && ui->view.selected >= 0 &&
            ui->view.selected < mainui_browser_count(ui->catalog)) {
            /* A press that opens a console or folder, or goes back up, is used
             * up until released: held, it never launches what opens. */
            bool opens = mainui_browser_folder(ui->catalog, ui->view.selected) ||
                         mainui_browser_index(ui->catalog, ui->view.selected) < 0;
            if (opens) {
                ui->return_latched = ui->held[SDLK_RETURN];
            }
            if (mainui_browser_folder(ui->catalog, ui->view.selected) &&
                mainui_browser_index(ui->catalog, ui->view.selected) >= 0) {
                if (!mainui_positions_save(ui->catalog, &ui->view)) {
                    fprintf(stderr, "Could not save ROM-list position.\n");
                }
                if (!mainui_catalog_job_start(&ui->catalog_job, JOB_ENTER, &ui->launch_source,
                                              ui->sd, ui->config.case_sensitive, ui->config.rows,
                                              NULL, ++ui->catalog_generation)) {
                    snprintf(ui->message_title, sizeof ui->message_title, "Catalog unavailable");
                    snprintf(ui->message_body, sizeof ui->message_body,
                             "Cannot start folder read.");
                }
            }
            else if (mainui_browser_index(ui->catalog, ui->view.selected) < 0 &&
                     mainui_browser_back(ui->catalog, &ui->view)) {
                ui->preview_sync_once = true;
                ui->cached_start = ui->menu_view.cached_start = -1;
            }
            else if (key == SDLK_RETURN && ui->handoff_dir &&
                     !mainui_browser_folder(ui->catalog, ui->view.selected) &&
                     !*ui->catalog->error) {
                ui->launch_pending = mainui_session_launch(ui->handoff_dir, &ui->launch_source,
                                                           NULL, ui->message_body);
                if (!ui->launch_pending) {
                    snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
                }
            }
            else if (*ui->catalog->error) {
                fprintf(stderr, "%s\n", ui->catalog->error);
                if (!ui->snapshot) {
                    SDL_WM_SetCaption(ui->catalog->error, NULL);
                }
            }
        }
        break;
    case SDLK_LEFT:
        ui->selected_at = SDL_GetTicks();
        break;
    case SDLK_UP:
        delta = -1;
        break;
    case SDLK_DOWN:
        delta = 1;
        break;
    case SDLK_TAB:
        delta = -ui->config.rows;
        break;
    case SDLK_BACKSPACE:
        delta = ui->config.rows;
        break;
    default:
        break;
    }
    if (ui->catalog && ui->cached_start == -1) {
        if (ui->heading) {
            SDL_FreeSurface(ui->heading);
        }
        ui->heading = TTF_RenderUTF8_Blended(
            ui->theme.title_font, mainui_catalog_heading(ui->catalog), ui->heading_color);
        ui->selected_at = SDL_GetTicks();
        SDL_WM_SetCaption("Open MainUI - game browser", NULL);
    }
    if (delta) {
        mainui_viewport_move(&ui->view, ui->config.rows, delta, delta == 1 || delta == -1);
        ui->selected_at = SDL_GetTicks();
    }
    return true;
}

bool mainui_screen_search_key(MainUIApp *ui, SDLKey key)
{
    if (ui->search.results && key == SDLK_ESCAPE) {
        if (ui->search.postgame) {
            mainui_launch_clear_search(ui->handoff_dir);
            ui->view = ui->search.source_view;
            ui->library = NULL;
            mainui_search_close(&ui->search);
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(
                ui->theme.title_font, mainui_catalog_heading(ui->catalog), ui->heading_color);
            ui->cached_start = -1;
        }
        else {
            ui->search_keyboard = true;
            mainui_name_input_open(&ui->name_input, &ui->theme, 153, ui->search.query);
        }
        return true;
    }
    return false;
}

/* A game list (Games, Expert, Favorites, Recents, Search) with nothing open
 * over it. */
static bool game_list_open(const MainUIApp *ui)
{
    return !ui->home && !ui->apps && !ui->settings_open && !ui->language_open &&
           !ui->context_open && ui->confirmation < 0 && !*ui->message_title && !ui->details.open &&
           !ui->name_input.open && (ui->library || !ui->catalog || ui->catalog->depth);
}

/* Game Info with nothing over it. */
static bool game_info_open(const MainUIApp *ui)
{
    return ui->details.open && !ui->details.media.open && !*ui->message_title &&
           !ui->name_input.open && !ui->context_open && ui->confirmation < 0;
}

/* The selected row is a game, not a folder or "..". */
static bool game_selected(MainUIApp *ui)
{
    return ui->view.selected >= 0 &&
           (ui->library ? ui->view.selected < ui->library->visible_count &&
                              !mainui_library_is_folder(ui->library, ui->view.selected)
                        : ui->catalog && ui->catalog->depth && !*ui->catalog->error &&
                              mainui_browser_index(ui->catalog, ui->view.selected) >= 0 &&
                              !mainui_browser_folder(ui->catalog, ui->view.selected));
}

/* Apps in front with nothing over it, and an app selected. */
static bool app_selected(const MainUIApp *ui)
{
    return ui->apps && !ui->app_info.open && !ui->settings_open && !ui->context_open &&
           ui->confirmation < 0 && !*ui->message_title && !ui->name_input.open &&
           ui->apps_view.selected >= 0 && ui->apps_view.selected < ui->apps->pages[0].count;
}

/* The Favorite shortcut: the selected game, or app in Apps, is added to
 * Favorites, or removed when it is one, as the context menu's Add to
 * favorites and Remove Favorite do. */
/* True when it removed the selected Favorite. */
static bool toggle_favorite(MainUIApp *ui)
{
    cJSON *record =
        ui->apps      ? mainui_catalog_record(ui->apps, ui->apps_view.selected)
        : ui->library ? cJSON_Duplicate(
                            ui->library->items[ui->library->visible[ui->view.selected]].json, true)
                      : mainui_catalog_record(ui->catalog,
                                              mainui_browser_index(ui->catalog, ui->view.selected));
    if (!record) {
        return false;
    }
    mainui_markers_refresh(ui, false);
    const cJSON *rom = cJSON_GetObjectItemCaseSensitive(record, "rompath");
    MainUIContextEntry entry = {
        .action = cJSON_IsString(rom) && mainui_library_contains(ui->favorites, rom->valuestring)
                      ? CONTEXT_REMOVE_FAVORITE
                      : CONTEXT_ADD_FAVORITE};
    bool done = saved_list_update(ui, &entry, record);
    cJSON_Delete(record);
    return done && entry.action == CONTEXT_REMOVE_FAVORITE;
}

/* What a launch from the screen in front would be: the screen, its list and
 * selection. Every key sets it before acting (dispatch_key()), and so does
 * the X shortcut, which acts from its release without one: after a start,
 * a list reload or entering Favorites it would otherwise describe a screen
 * no longer shown, or a list already freed. */
/* Game Info's media menu as game-menu.json orders it, Saved Games with the
 * Previous Session in the backup mode. */
static MainUIMediaOptions media_options(const MainUIApp *ui)
{
    MainUIMediaOptions options = {.order_count = ui->game_menu.details_count,
                                  .previous = ui->game_menu.resume_mode == MAINUI_RESUME_BACKUP,
                                  .autosave = ui->game_menu.saves_auto,
                                  .upscale = ui->game_menu.saves_upscale,
                                  .gallery_upscale = ui->game_menu.gallery_upscale,
                                  .framed = ui->game_menu.saves_framed,
                                  .game_menu = &ui->game_menu,
                                  .correct_aspect = ui->game_menu.saves_correct_aspect};
    memcpy(options.order, ui->game_menu.details, sizeof options.order);
    return options;
}

static void saves_message(MainUIApp *ui, const char *body)
{
    snprintf(ui->message_title, sizeof ui->message_title, "%s",
             mainui_translate(416, "Saved Games"));
    snprintf(ui->message_body, sizeof ui->message_body, "%s", body);
}

/* A on a save in Saved Games: it goes into the game's Auto state as
 * game-menu.json's resume_mode says, and the game launches, as GameSwitcher
 * resumes a state: Onion's force_auto_load_state flag, in the handoff
 * folder (/tmp), has RetroArch load Auto this once. When the game cannot
 * launch, Auto is put back (overwrite has nothing to put back); if even
 * that fails, the message says where the earlier Auto is. */
static void resume_save(MainUIApp *ui)
{
    MainUIMediaViewer *media = &ui->details.media;
    char flag[4096], error[256];
    int n = ui->handoff_dir
                ? snprintf(flag, sizeof flag, "%s/force_auto_load_state", ui->handoff_dir)
                : -1;
    int undo = MAINUI_SAVES_UNDO_NONE;
    struct stat launcher, rom;
    /* A flag already there belongs to another launch: never removed here. */
    bool flag_owned = n >= 0 && n < (int)sizeof flag && access(flag, F_OK) != 0;
    if (!media->saves || n < 0 || n >= (int)sizeof flag) {
        saves_message(ui, "Launch unavailable.");
    }
    /* Onion could not start the game without its launcher, but Auto would
     * already be replaced: refuse before any file changes. */
    else if (!*ui->details.launch || stat(ui->details.launch, &launcher) ||
             !S_ISREG(launcher.st_mode)) {
        saves_message(ui, "The emulator's launch script is missing.");
    }
    /* Nor without the game itself, moved or deleted while its console's
     * cache still lists it. */
    else if (!*ui->details.host_rom || stat(ui->details.host_rom, &rom)) {
        saves_message(ui, errno == ENOENT || errno == ENOTDIR || !*ui->details.host_rom
                              ? "The game's file is missing."
                              : "Cannot check the game's file. Try again.");
    }
    /* Nor when the launch would surely be refused, a request already
     * pending or a game the command cannot name: the flag, perhaps the
     * pending launch's, and the states stay as they are. */
    else if (!mainui_session_launch_check(ui->handoff_dir, &ui->launch_source, error)) {
        saves_message(ui, error);
    }
    else if (!mainui_write_text_atomic(flag, "")) {
        saves_message(ui, "Cannot ask RetroArch to load the state.");
    }
    else if (!mainui_saves_resume(media->saves, media->save_index, ui->game_menu.resume_mode, &undo,
                                  error)) {
        if (flag_owned) {
            mainui_remove_file(flag);
        }
        saves_message(ui, error);
    }
    else {
        ui->launch_pending =
            mainui_session_launch(ui->handoff_dir, &ui->launch_source, NULL, ui->message_body);
        if (!ui->launch_pending) {
            /* Only a flag this resume set: one there before is not its. */
            if (flag_owned) {
                mainui_remove_file(flag);
            }
            if (undo == MAINUI_SAVES_UNDO_KEPT) {
                saves_message(ui, "The game did not launch. Auto holds the chosen state.");
            }
            else if (mainui_saves_undo(media->saves, media->save_index, undo, error)) {
                snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
            }
            else {
                char body[256];
                snprintf(body, sizeof body,
                         "The game did not launch, and Auto cannot be put back: it is in %s, or "
                         "beside it as .mainui-new.",
                         undo == MAINUI_SAVES_UNDO_SWAP ? "the chosen slot" : "the backup");
                saves_message(ui, body);
            }
        }
    }
    /* Failed launches and interrupted state operations may have updated
     * Auto or Previous Session. The viewer must show the files now on disk. */
    if (!ui->launch_pending && media->saves) {
        mainui_media_refresh_saves(media, ui->screen,
                                   ui->game_menu.resume_mode == MAINUI_RESUME_BACKUP);
    }
}

/* Left on a game in a game list opens its Saved Games, over Game Info opened
 * unseen, when game-menu.json lists them, turns on their left_shortcut,
 * and the game has any. A title
 * scrolling then is reset instead, as Left did, and the next Left on that
 * game opens them; a held Left's repeats only reset the title. False leaves
 * Left as it was. */
static bool saved_games_left(MainUIApp *ui, bool repeat)
{
    if (repeat || !game_selected(ui) || !ui->game_menu.saves_left ||
        !mainui_game_menu_details(&ui->game_menu, MAINUI_DETAILS_SAVED_GAMES)) {
        return false;
    }
    char *rom = malloc(MAINUI_PATH_MAX), *launch = malloc(MAINUI_PATH_MAX);
    MainUISaves *saves = malloc(sizeof *saves);
    /* A folder with Saved Games turned off: not looked for, Left as before. */
    bool any = rom && launch && saves &&
               mainui_details_locate(ui->catalog, ui->library, ui->view.selected, rom, launch) &&
               !mainui_game_menu_saves_disabled(&ui->game_menu, launch) &&
               mainui_details_launcher(ui->catalog, ui->library, ui->view.selected, rom, launch) &&
               mainui_saves_locate(saves, ui->sd, launch, rom) &&
               mainui_saves_list(saves, ui->game_menu.resume_mode == MAINUI_RESUME_BACKUP,
                                 ui->game_menu.saves_auto) > 0;
    free(rom);
    free(launch);
    free(saves);
    if (!any) {
        return false;
    }
    if (!ui->saves_left_armed && mainui_marquee_moving(ui, SDL_GetTicks())) {
        ui->saves_left_armed = true;
        return false;
    }
    ui->saves_left_armed = false;
    MainUIMediaOptions options = media_options(ui);
    if (!mainui_details_open(&ui->details, ui->catalog, ui->library, ui->favorites,
                             ui->view.selected, &ui->preview, &ui->config)) {
        return false;
    }
    if (!mainui_details_media(&ui->details, ui->sd, ui->screen, MAINUI_MEDIA_START_SAVES,
                              &options)) {
        mainui_details_close(&ui->details);
        return false;
    }
    ui->details.media.from_list = true;
    return true;
}

/* gallery.direct_from_list, with Right's gallery on: Game Info, just opened
 * by Right in a game list, opens its gallery at once, so B or Left from the
 * first item goes back to the list. A game without a gallery keeps Game Info. */
static void gallery_from_list(MainUIApp *ui)
{
    if (!ui->game_menu.gallery_direct || !ui->game_menu.gallery_right) {
        return;
    }
    MainUIMediaOptions options = media_options(ui);
    if (mainui_details_media(&ui->details, ui->sd, ui->screen, MAINUI_MEDIA_START_GALLERY,
                             &options)) {
        ui->details.media.from_list = true;
        ui->details.media.held_right = true;
    }
}

static void prepare_launch(MainUIApp *ui)
{
    ui->search.view = ui->view;
    ui->settings_view = (MainUIViewport){ui->settings.count, ui->settings.selected,
                                         ui->settings.start, ui->settings.start + 5};
    ui->launch_source = (MainUILaunchSource){
        .sd = ui->sd,
        .section = ui->settings_open ? MAINUI_MENU_SETTINGS
                   : ui->apps        ? MAINUI_MENU_APPS
                   : ui->library && !ui->search.results
                       ? (ui->library->recent ? MAINUI_MENU_RECENTS : MAINUI_MENU_FAVORITES)
                   : ui->catalog == ui->expert ? MAINUI_MENU_EXPERT
                                               : MAINUI_MENU_GAMES,
        .catalog = ui->settings_open ? NULL
                   : ui->apps        ? ui->apps
                                     : ui->catalog,
        .library = ui->search.results ? NULL : ui->library,
        .view = ui->settings_open    ? &ui->settings_view
                : ui->search.results ? &ui->search.source_view
                : ui->apps           ? &ui->apps_view
                                     : &ui->view,
        .home = &ui->home_view,
        .search = ui->search.results ? &ui->search : NULL,
        .home_only = ui->home && !ui->settings_open && !ui->apps};
}

void mainui_screen_save_stopped(MainUIApp *ui)
{
    if (!ui->handoff_dir || ui->snapshot || ui->launch_pending) {
        return;
    }
    if (ui->catalog_job.thread || ui->restore_rom_list) {
        fprintf(stderr, "[return] stopped while a screen was opening: none saved\n");
        return;
    }
    prepare_launch(ui);
    if (mainui_session_save_screen(ui->handoff_dir, &ui->launch_source)) {
        fprintf(stderr, "[return] stopped: the screen is saved for the next start\n");
    }
    else {
        fprintf(stderr, "[return] stopped: the screen could not be saved\n");
    }
}

bool mainui_screen_enter_console(MainUIApp *ui)
{
    if (ui->home || ui->library || !ui->catalog || ui->catalog->depth || ui->view.selected < 0 ||
        ui->view.selected >= mainui_browser_count(ui->catalog) ||
        !mainui_browser_folder(ui->catalog, ui->view.selected) ||
        mainui_browser_index(ui->catalog, ui->view.selected) < 0) {
        return false;
    }
    prepare_launch(ui);
    if (!mainui_catalog_job_start(&ui->catalog_job, JOB_ENTER, &ui->launch_source, ui->sd,
                                  ui->config.case_sensitive, ui->config.rows, NULL,
                                  ++ui->catalog_generation)) {
        fprintf(stderr, "[return] cannot start opening the console's ROM list\n");
        return false;
    }
    return true;
}

/* X or Y on a game, as its shortcut in keymap.json says (Y here from
 * dispatch_key, X from mainui_dispatch_event, both when released):
 *  - none: Y launches the game as A does, as in stock (X is B and never
 *    comes here);
 *  - Game List Options: the game is launched with keymon's /tmp/launch_alt
 *    set, so runtime.sh opens Game List Options for it instead of starting
 *    it (#14). keymon sets the flag itself for Y only, and skips it while
 *    its cached state does not say MainUI is running (after boot, or just
 *    after a game), so MainUI sets it for either button;
 *  - Favorite: the game is added to Favorites or removed;
 *  - anything else, or a keymap.json that cannot be read: nothing (logged,
 *    no message), for keymon runs an app or tool shortcut, and a game it did
 *    not mean to start must not.
 * On a folder or ".." nothing happens. */
static void button_shortcut(MainUIApp *ui, char button)
{
    if (!game_selected(ui) || !ui->sd) {
        return;
    }
    char why[160];
    MainUIShortcut shortcut = mainui_button_shortcut(ui->sd, button, why);
    if (shortcut == MAINUI_SHORTCUT_KEYMON) {
        fprintf(stderr, "[launch] %c ignored: %s\n", button, why);
        return;
    }
    if (shortcut == MAINUI_SHORTCUT_FAVORITE) {
        bool removed = toggle_favorite(ui);
        /* Game Info's star follows (mainui_markers_refresh()). Removed from
         * the Favorites list it is shown from, the game's row is gone, even
         * when another Favorite for its ROM keeps the star lit: Game Info
         * closes on the list, the next row selected, so A never launches a
         * game other than the one shown. */
        if (removed && ui->details.open && ui->library && !ui->library->recent &&
            !ui->search.results) {
            mainui_details_close(&ui->details);
            ui->cached_start = -1;
        }
        return;
    }
    /* Game Info takes only the Favorite shortcut. */
    if (ui->details.open) {
        return;
    }
    if (!ui->handoff_dir || (button == 'X' && shortcut != MAINUI_SHORTCUT_GAME_OPTIONS)) {
        return;
    }
    prepare_launch(ui);
    ui->launch_source.alternate = shortcut == MAINUI_SHORTCUT_GAME_OPTIONS;
    ui->launch_pending =
        mainui_session_launch(ui->handoff_dir, &ui->launch_source, NULL, ui->message_body);
    ui->launch_source.alternate = false;
    if (!ui->launch_pending) {
        snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
    }
}

/* X or Y on an app in Apps: only the Favorite shortcut acts there, adding
 * the app to Favorites or removing it. Game List Options, none, or keymon's
 * app or tool do nothing, as before. */
static void app_shortcut(MainUIApp *ui, char button)
{
    if (!app_selected(ui) || !ui->sd) {
        return;
    }
    char why[160];
    MainUIShortcut shortcut = mainui_button_shortcut(ui->sd, button, why);
    if (shortcut == MAINUI_SHORTCUT_KEYMON) {
        fprintf(stderr, "[launch] %c ignored: %s\n", button, why);
    }
    else if (shortcut == MAINUI_SHORTCUT_FAVORITE) {
        toggle_favorite(ui);
    }
}

/* X has a shortcut MainUI runs (Favorite or Game List Options): X is no
 * longer B anywhere. On a game in a game list it acts when released, as Y
 * does (keymon clears its Game List Options flag as X goes down, so a
 * launch on the press could lose it). Anywhere else (folders, grids,
 * menus, dialogs, Game Info, a loading list) it does nothing, as Y with a
 * shortcut does nothing but its shortcut. The on-screen keyboard, read
 * before this, still types a space. */
static bool x_bound(const MainUIApp *ui)
{
    MainUIShortcut shortcut =
        ui->sd ? mainui_button_shortcut(ui->sd, 'X', NULL) : MAINUI_SHORTCUT_NONE;
    return shortcut == MAINUI_SHORTCUT_FAVORITE || shortcut == MAINUI_SHORTCUT_GAME_OPTIONS;
}

static int carousel_pace(const MainUIApp *ui);
static bool carousel_input_active(const MainUIApp *ui);

static void dispatch_key(MainUIApp *ui, SDL_Event *event)
{
    SDLKey pressed = mainui_input_key(event->key.keysym.sym);
    /* X acts as B, as stock's menus, grids, lists, Settings and dialogs all
     * treat it (the on-screen keyboard, handled before this, types a space). */
    SDLKey key = pressed == SDLK_LSHIFT ? SDLK_ESCAPE : pressed;
    if (ui->device_enabled && ui->device_status.sleeping == 1) {
        return;
    }
    if (key == SDLK_ESCAPE && !ui->name_input.open && ui->settings_page.open &&
        ui->settings_page.kind == SET_WIFI) {
        /* Leaving the menu cancels visible and silent scans without interrupting
         * radio power transitions. Scan scheduling never depends on message text. */
        if (ui->device_job.queued_operation == 4) {
            ui->device_job.queued_operation = 0;
        }
        if (ui->device_job.thread && ui->device_job.operation == 4) {
            atomic_store(&ui->device_job.cancel, true);
        }
        ui->settings_page.message[0] = 0;
    }
    if (ui->search.release_pending) {
        if (key == SDLK_RETURN) {
            return;
        }
        ui->search.release_pending = false;
    }
    bool was_held = pressed >= 0 && pressed < SDLK_LAST && ui->held[pressed];
    ui->key_repeat = was_held;
    if (key != SDLK_LEFT) {
        ui->saves_left_armed = false;
    }

    if (pressed >= 0 && pressed < SDLK_LAST) {
        ui->held[pressed] = true;
    }
    /* B, and X as B, act once per press: their repeats while held do
     * nothing, so a held B never goes back more than one level. */
    if (key == SDLK_ESCAPE && was_held) {
        return;
    }
    prepare_launch(ui);
    /* An app's Info, over Apps, takes every key until it closes. */
    if (ui->app_info.open) {
        mainui_app_info_key(&ui->app_info, key);
        if (key == SDLK_RETURN) {
            ui->return_latched = ui->held[SDLK_RETURN];
        }
        return;
    }
    /* A message is drawn over Details, so it takes the keys first. */
    if (ui->details.open && screen_message_key(ui, key)) {
        return;
    }
    /* The media gallery, over Game Info, takes every key. Right opens it. */
    if (ui->details.open && ui->details.media.open) {
        bool from_list = ui->details.media.from_list;
        ui->details.media.key_held = was_held;
        mainui_media_key(&ui->details.media, key, ui->screen);
        /* B, or Right leaving, back from Saved Games opened by Left in the
         * list, or B or Left leaving the gallery opened by Right there: the
         * list. */
        if (!ui->details.media.open && from_list &&
            (key == SDLK_ESCAPE || key == SDLK_RIGHT || key == SDLK_LEFT)) {
            /* Back on the same game: its title goes on where it was held. */
            mainui_details_close(&ui->details);
            ui->cached_start = -1;
            return;
        }
        if (!ui->details.media.open) {
            mainui_details_reset_scroll(&ui->details);
        }
        if (ui->details.media.resume_requested) {
            ui->details.media.resume_requested = false;
            resume_save(ui);
        }
        if (ui->details.media.pdf_requested) {
            ui->details.media.pdf_requested = false;
            mainui_pdf_launch(ui, ui->details.media.pdf_path);
        }
        /* A in the walkthrough: the keyboard, with the last search. */
        if (ui->details.media.search_requested) {
            ui->details.media.search_requested = false;
            ui->media_keyboard = true;
            mainui_name_input_open(&ui->name_input, &ui->theme, 153, ui->details.media.search);
        }
        return;
    }
    if (ui->details.open && (key == SDLK_RIGHT || key == SDLK_RCTRL)) {
        if (key == SDLK_RIGHT && !ui->game_menu.gallery_right) {
            return;
        }
        MainUIMediaOptions options = media_options(ui);
        mainui_details_media(
            &ui->details, ui->sd, ui->screen,
            key == SDLK_RCTRL ? MAINUI_MEDIA_START_MENU : MAINUI_MEDIA_START_GALLERY, &options);
        return;
    }
    if (ui->details.open && key == SDLK_RETURN && ui->handoff_dir) {
        ui->launch_pending =
            mainui_session_launch(ui->handoff_dir, &ui->launch_source, NULL, ui->message_body);
        if (!ui->launch_pending) {
            snprintf(ui->message_title, sizeof ui->message_title, "Launch unavailable");
            mainui_details_close(&ui->details);
        }
        return;
    }
    if (ui->details.open && key == SDLK_LALT) {
        if (!was_held) {
            button_shortcut(ui, 'Y');
        }
        return;
    }
    if (ui->details.open) {
        if (ui->details.swallow_page_key == key) {
            return;
        }
        if ((key == SDLK_HOME || key == SDLK_END) && !ui->details.lines_per_page) {
            mainui_details_prepare(&ui->details, &ui->theme);
        }
        /* Another game restarts the clock when the frame sees it; Back on
         * the same one lets its title go on where it was held. */
        mainui_details_key(&ui->details, ui->catalog, ui->library, ui->favorites, &ui->view,
                           ui->config.rows, key, &ui->config);
        ui->cached_start = -1;
        return;
    }
    bool shoulder =
        key == SDLK_PAGEUP || key == SDLK_PAGEDOWN || key == SDLK_HOME || key == SDLK_END;
    if (ui->home && !ui->apps && !ui->settings_open && !ui->context_open && !*ui->message_title &&
        ui->home_context.hotkey && shoulder && !was_held && ui->held[SDLK_PAGEUP] &&
        ui->held[SDLK_PAGEDOWN] && ui->held[SDLK_HOME] && ui->held[SDLK_END]) {
        mainui_context_reveal(&ui->home_context);
        ui->context = ui->home_context;
        ui->context_open = ui->context.visible_count > 0;
        return;
    }
    bool game_list = !ui->home && !ui->apps && !ui->settings_open && !ui->language_open &&
                     !ui->context_open && ui->confirmation < 0 && !*ui->message_title &&
                     (ui->library || !ui->catalog || ui->catalog->depth);
    if (game_list && mainui_screen_search_key(ui, key)) {
        return;
    }
    if (game_list && ui->catalog && key == SDLK_RIGHT &&
        mainui_details_open(&ui->details, ui->catalog, ui->library, ui->favorites,
                            ui->view.selected, &ui->preview, &ui->config)) {
        ui->letter_jump.active = false;
        gallery_from_list(ui);
        return;
    }
    if (game_list && ui->catalog && key == SDLK_LEFT && saved_games_left(ui, was_held)) {
        ui->letter_jump.active = false;
        return;
    }
    /* Y on a game: its shortcut (button_shortcut()), once per press. */
    if (game_list && key == SDLK_LALT) {
        if (!was_held) {
            button_shortcut(ui, 'Y');
        }
        return;
    }
    /* The consoles listed take a game list's L and R letter jump, by their
     * names in the order shown, and its L2 with Up and R2 with Down. */
    bool console_list = !ui->settings_open && !ui->language_open && !ui->context_open &&
                        ui->confirmation < 0 && !*ui->message_title &&
                        mainui_console_mode(ui) == MAINUI_CONSOLE_LIST;
    if ((game_list || console_list) && (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN)) {
        if (!ui->letter_jump.active) {
            mainui_letter_jump_begin(&ui->letter_jump, ui->view.selected, ui->view.total,
                                     key == SDLK_PAGEUP ? -1 : 1, mainui_list_label_at,
                                     &ui->list_labels);
        }
        return;
    }
    ui->letter_jump.active = false;
    if ((game_list || console_list) &&
        ((key == SDLK_HOME && ui->held[SDLK_UP]) || (key == SDLK_END && ui->held[SDLK_DOWN]))) {
        /* Modifier first, one jump per shoulder press; keyup releases the latch. */
        if (!was_held) {
            int target = key == SDLK_HOME ? 0 : ui->view.total - 1;
            mainui_viewport_move(&ui->view, ui->config.rows, target - ui->view.selected, false);
            ui->selected_at = SDL_GetTicks();
        }
        return;
    }
    /* L2/R2 retain stock paging. The legacy host aliases remain accepted. */
    if (key == SDLK_HOME) {
        key = SDLK_TAB;
    }
    else if (key == SDLK_END) {
        key = SDLK_BACKSPACE;
    }
    event->key.keysym.sym = key;
    if (screen_message_key(ui, key)) {
        return;
    }
    if (screen_confirmation_key(ui, key)) {
        return;
    }
    if (mainui_screen_settings_page_key(ui, key)) {
        return;
    }
    int requested_section = -1;
    if (mainui_screen_context_menu_key(ui, key, &requested_section)) {
        return;
    }
    if (screen_context_open_key(ui, key)) {
        return;
    }
    if (key == SDLK_F2 && !ui->settings_open && !ui->language_open && !ui->home && !ui->library &&
        ui->catalog) {
        mainui_catalog_job_start(&ui->catalog_job, JOB_RELOAD, &ui->launch_source, ui->sd,
                                 ui->config.case_sensitive, ui->config.rows, NULL,
                                 ++ui->catalog_generation);
        return;
    }
    /* Y on an app: its Favorite shortcut, once per press. */
    if (key == SDLK_LALT && app_selected(ui)) {
        if (!was_held) {
            app_shortcut(ui, 'Y');
        }
        return;
    }
    const char *button = mainui_input_button(key);
    if (button && key != SDLK_PAGEUP && key != SDLK_PAGEDOWN) {
        /* Unassigned controller actions are silent. */
        return;
    }
    if (mainui_screen_language_open(ui, key)) {
        return;
    }
    if (mainui_screen_settings_open(ui, key)) {
        return;
    }
    if (mainui_screen_apps(ui, key)) {
        return;
    }
    if (mainui_screen_home_key(ui, key, requested_section)) {
        return;
    }
    /* A rapid separate tap is deferred rather than lost. Held SDL repeats
     * may also reserve one move, but release cancels that reservation. */
    int pace = carousel_pace(ui);
    bool carousel_direction =
        carousel_input_active(ui) && (key == SDLK_LEFT || key == SDLK_RIGHT) && pace > 0;
    Uint32 now = carousel_direction ? SDL_GetTicks() : 0;
    if (carousel_direction) {
        int direction = key == SDLK_RIGHT ? 1 : -1;
        bool waiting =
            ui->carousel_direction_paced && (Sint32)(now - ui->carousel_last_direction_at) < pace;
        if (mainui_menu_carousel_sliding(&ui->menu_view) &&
            (Sint32)(now - ui->menu_view.slide_start) < ui->console_view.duration_ms) {
            waiting = true;
        }
        if (waiting) {
            if (!was_held || !ui->carousel_pending_tap ||
                ui->carousel_pending_direction != direction) {
                ui->carousel_pending_direction = direction;
                ui->carousel_pending_tap = !was_held;
            }
            return;
        }
        /* A new accepted movement supersedes an older queued direction. */
        ui->carousel_pending_direction = 0;
        ui->carousel_pending_tap = false;
    }
    else if (key != SDLK_LEFT && key != SDLK_RIGHT) {
        /* A shoulder jump, B, A, etc. invalidates the queued movement. */
        ui->carousel_pending_direction = 0;
        ui->carousel_pending_tap = false;
    }
    int selected = ui->view.selected;
    mainui_screen_list_key(ui, key);
    if (carousel_direction && ui->view.selected != selected) {
        ui->carousel_last_direction_at = now;
        ui->carousel_direction_paced = true;
    }
    else if (mainui_console_mode(ui) != MAINUI_CONSOLE_CAROUSEL) {
        ui->carousel_direction_paced = false;
    }
}

/* The Carousel keeps only one pending direction. A completed tap is kept
 * until it can move; a held repeat is discarded on release. This avoids
 * both dropped deliberate taps and an unlimited backlog of repeats. */
static int carousel_pace(const MainUIApp *ui)
{
    int pace = ui->console_view.repeat_ms;
    if (ui->console_view.slide && ui->console_view.duration_ms > pace) {
        pace = ui->console_view.duration_ms;
    }
    return pace;
}

static bool carousel_input_active(const MainUIApp *ui)
{
    return !ui->input_script && !ui->context_open && !ui->settings_open &&
           !ui->settings_page.open && !ui->name_input.open && !ui->search_keyboard &&
           !ui->details.open && ui->confirmation < 0 && !*ui->message_title &&
           mainui_console_mode(ui) == MAINUI_CONSOLE_CAROUSEL;
}

int mainui_screen_carousel_due(const MainUIApp *ui, Uint32 now)
{
    if (!ui->carousel_pending_direction || !carousel_input_active(ui)) {
        return -1;
    }
    int remaining = 0;
    if (ui->carousel_direction_paced) {
        Sint32 until = (Sint32)(ui->carousel_last_direction_at + (Uint32)carousel_pace(ui) - now);
        if (until > remaining) {
            remaining = until;
        }
    }
    /* The animation starts on the first drawn frame, not at keydown. Avoid
     * beginning a second slide while the first is still visible. */
    if (mainui_menu_carousel_sliding(&ui->menu_view)) {
        Sint32 until =
            (Sint32)(ui->menu_view.slide_start + (Uint32)ui->console_view.duration_ms - now);
        if (until > remaining) {
            remaining = until;
        }
    }
    /* Wait for the previous selection to be drawn before consuming the
     * pending move; the render loop will wake again after the frame. */
    if (ui->menu_view.cached_start == MAINUI_MENU_VIEW_CAROUSEL &&
        ui->menu_view.slid_to != ui->view.selected && remaining < 16) {
        remaining = 16;
    }
    return remaining;
}

void mainui_screen_carousel_step(MainUIApp *ui, Uint32 now)
{
    if (!ui->carousel_pending_direction) {
        return;
    }
    if (!carousel_input_active(ui)) {
        ui->carousel_pending_direction = 0;
        ui->carousel_pending_tap = false;
        ui->carousel_direction_paced = false;
        return;
    }
    if (mainui_screen_carousel_due(ui, now) > 0) {
        return;
    }
    int direction = ui->carousel_pending_direction;
    ui->carousel_pending_direction = 0;
    ui->carousel_pending_tap = false;
    int selected = ui->view.selected;
    mainui_screen_list_key(ui, direction > 0 ? SDLK_RIGHT : SDLK_LEFT);
    if (ui->view.selected != selected) {
        ui->carousel_last_direction_at = now;
        ui->carousel_direction_paced = true;
    }
}

/* Keymon sends no Menu after Select with L2 or R2 (Start not held) where
 * that is its brightness combo: on any model but the Plus (354) and Flip
 * (285), as keymon tells them apart, unless .altBrightness moves brightness
 * to Menu with Up or Down. Everywhere else it does. */
static bool keymon_brightness_combo(const MainUIApp *ui)
{
    char flag[MAINUI_PATH_MAX + 16];
    int model = ui->device_status.model.id;
    return model != 285 && model != 354 &&
           (!*ui->default_config ||
            snprintf(flag, sizeof flag, "%s/.altBrightness", ui->default_config) >=
                (int)sizeof flag ||
            access(flag, F_OK) != 0);
}

/* A release of Menu opens the context menu, as Select does and as stock does
 * for keymon's "Context menu" long press. It never closes the menu: after a
 * long press the physical release follows the one keymon sent. */
static void menu_release(MainUIApp *ui)
{
    if (ui->select_menu_pending && (Sint32)(SDL_GetTicks() - ui->select_menu_until) < 0) {
        ui->select_menu_pending = false;
        return;
    }
    ui->select_menu_pending = false;
    if (ui->context_open || ui->catalog_job.thread || ui->name_input.open) {
        return;
    }
    /* Menu is handled before normal key dispatch. Dismiss a fullscreen
     * preview here so it cannot restart after the context menu closes. */
    if (mainui_list_video_fullscreen(&ui->list_video)) {
        mainui_list_video_dismiss(&ui->list_video);
    }
    SDL_Event select;
    memset(&select, 0, sizeof select);
    select.type = SDL_KEYDOWN;
    select.key.state = SDL_PRESSED;
    select.key.keysym.sym = SDLK_RCTRL;
    bool held = ui->held[SDLK_RCTRL];
    dispatch_key(ui, &select);
    ui->held[SDLK_RCTRL] = held;
}

/* Keymon "quiets" MainUI with an L1 press and an L1 release after its
 * long-press Menu release, and again for every repeat of Menu while Menu
 * stays down and once more when it is released; in a list each L1 starts a
 * letter jump. As each key is sent with an SD card sync, they can come late
 * and L1 can stay down long enough to repeat. So every L1 pressed within 3 s
 * of a Menu event the reader saw, with no other key between, is keymon's: it
 * is ignored with its repeats and its release, as stock does. Menu itself
 * (F1) does not count as another key. A real L1 caught by this would act on
 * the context menu, where L1 does nothing anyway. */
static bool quiet_l1(MainUIApp *ui, const SDL_Event *event)
{
    if (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP) {
        return false;
    }
    SDLKey key = event->key.keysym.sym;
    int events = mainui_menu_button_events();
    if (events != ui->menu_events_seen) {
        ui->menu_events_seen = events;
        ui->quiet_l1_armed = true;
    }
    if (key == SDLK_PAGEUP && ui->quiet_l1_held) {
        ui->quiet_l1_held = event->type == SDL_KEYDOWN;
        return true;
    }
    if (event->type != SDL_KEYDOWN || key == SDLK_F1) {
        return false;
    }
    if (key == SDLK_PAGEUP && ui->quiet_l1_armed && mainui_menu_button_recent(3000)) {
        ui->quiet_l1_held = true;
        static int logged;
        if (logged < 20) {
            logged++;
            fprintf(stderr, "[menu] ignored keymon's L1 after Menu\n");
        }
        return true;
    }
    ui->quiet_l1_armed = false;
    return false;
}

/* Whether SDL holds Menu's keyup still to dispatch, reading what the device
 * has sent first; -1 when SDL's queue cannot be read. The kernel hands a
 * release to every reader as it changes its state, so with Menu up there and
 * no keyup here, SDL has lost it. */
static int menu_keyup_queued(const MainUIApp *ui)
{
    SDL_PumpEvents();
    SDL_Event queued[128];
    int count = SDL_PeepEvents(queued, 128, SDL_PEEKEVENT, SDL_KEYUPMASK);
    for (int i = 0; i < count; ++i) {
        if (ui->handheld_input || ui->real_device) {
            mainui_input_device_event(&queued[i]);
        }
        if (mainui_input_key(queued[i].key.keysym.sym) == SDLK_F1) {
            return 1;
        }
    }
    return count < 0 ? -1 : 0;
}

/* Keymon acts on a button pressed while Menu is down (Menu with B, A, Up or
 * Down, say), so MainUI must not: such a press is ignored with its repeats
 * and its release, even after Menu is up. A key already down when Menu went
 * down is not part of a combo. Menu is down from SDL's Menu keydown to its
 * keyup, in the order SDL hands over keys, also when MainUI handles them
 * after Menu is up.
 *
 * With a single-press Menu action keymon grabs the device on Menu's press,
 * so after a combo such as Menu with Power SDL never gets Menu's release.
 * So on the device each press is decided afresh, with nothing remembered
 * from an earlier one: with the kernel's Menu up and no Menu keyup still to
 * dispatch in SDL's queue, SDL's Menu is lost and the press acts. SDL's Menu
 * stays down, as SDL drops the next Menu keydown and sends only its keyup;
 * that next press's combos are still caught, while Menu is down or its keyup
 * waits in the queue. When SDL's queue cannot be read the press acts, rather
 * than input stopping. Ignored keys come before quiet_l1, so they are no
 * "other key" there.
 *
 * Known limit: as SDL drops that next Menu keydown, a button tapped after
 * the lost release but before the next Menu press, when MainUI handles it
 * only after that next press's keyup is queued too, is taken for part of
 * that combo and ignored. Nothing in SDL's queue tells the two apart, and
 * the other way a late combo would act. It should not happen on a device:
 * keymon grabs on that next press too, so its button and Menu's release
 * never reach SDL. At worst one press does nothing. */
static bool menu_combo_key(MainUIApp *ui, const SDL_Event *event)
{
    if (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP) {
        return false;
    }
    SDLKey key = mainui_input_key(event->key.keysym.sym);
    if (key <= SDLK_UNKNOWN || key >= SDLK_LAST) {
        return false;
    }
    bool down = event->type == SDL_KEYDOWN;
    if (key == SDLK_F1) {
        if (down && !ui->menu_down) {
            ui->menu_combo = false;
        }
        ui->menu_down = down;
        return false;
    }
    if (ui->menu_combo_keys[key]) {
        ui->menu_combo_keys[key] = down;
        return true;
    }
    if (!down || ui->held[key] || !ui->menu_down) {
        return false;
    }
    if (mainui_menu_button_held() == 0 && menu_keyup_queued(ui) != 1) {
        return false;
    }
    ui->menu_combo_keys[key] = ui->menu_combo = true;
    static int logged;
    if (logged < 20) {
        logged++;
        fprintf(stderr, "[menu] ignored a button pressed with Menu\n");
    }
    return true;
}

bool mainui_dispatch_event(MainUIApp *ui, SDL_Event *event)
{
    if (event->type == SDL_USEREVENT && event->user.code == MAINUI_MENU_RELEASE_CODE) {
        /* After a combo Menu's release is no Menu press. */
        if (!event->user.data1) {
            menu_release(ui);
        }
        return true;
    }
    if (menu_combo_key(ui, event)) {
        return true;
    }
    if (quiet_l1(ui, event)) {
        return true;
    }
    /* Timer, decoder and key-up events must not replace the launch key time. */
    if (event->type == SDL_KEYDOWN) {
        mainui_mark(MAINUI_MARK_EVENT);
    }
    if (event->type == SDL_QUIT) {
        ui->running = false;
    }
    if (event->type == SDL_ACTIVEEVENT && !event->active.gain &&
        (event->active.state & SDL_APPINPUTFOCUS)) {
        /* Lost keyup events must not leave a modifier/chord stuck after Alt-Tab.
         * A pending confirmation is cancelled: its key state is unknown now. */
        memset(ui->held, 0, sizeof ui->held);
        mainui_name_input_reset_keys(&ui->name_input);
        ui->carousel_pending_direction = 0;
        ui->carousel_pending_tap = false;
        /* Their releases would be taken for presses. */
        ui->x_armed = ui->y_armed = ui->select_armed = ui->start_armed = false;
        ui->select_brightness = false;
        ui->menu_down = ui->menu_combo = false;
        memset(ui->menu_combo_keys, 0, sizeof ui->menu_combo_keys);
        ui->list_video.swallow = false;
        ui->list_video.swallow_key = SDLK_UNKNOWN;
        ui->letter_jump.active = false;
        ui->details.swallow_page_key = SDLK_UNKNOWN;
        ui->confirmation = -1;
        ui->return_latched = false;
    }
    /* X or Y turned off in keymap.json (false or "disable"): its presses,
     * repeats and releases do nothing anywhere in MainUI, and none is armed
     * to act on its release, but on the on-screen keyboard, where X types a
     * space and Y erases as always. */
    if ((event->type == SDL_KEYDOWN || event->type == SDL_KEYUP) && ui->sd &&
        !ui->name_input.open && !ui->search_keyboard) {
        SDLKey key = mainui_input_key(event->key.keysym.sym);
        char button = key == SDLK_LSHIFT ? 'X' : key == SDLK_LALT ? 'Y' : 0;
        if (button && mainui_button_shortcut(ui->sd, button, NULL) == MAINUI_SHORTCUT_DISABLED) {
            ui->held[key] = false;
            *(button == 'X' ? &ui->x_armed : &ui->y_armed) = false;
            return true;
        }
    }
    if (event->type == SDL_KEYUP) {
        SDLKey released = mainui_input_key(event->key.keysym.sym);
        if (ui->name_input.open) {
            mainui_name_input_release(&ui->name_input, event->key.keysym.sym);
        }
        if (released >= 0 && released < SDLK_LAST) {
            ui->held[released] = false;
        }
        if (!ui->carousel_pending_tap &&
            ((released == SDLK_LEFT && ui->carousel_pending_direction < 0) ||
             (released == SDLK_RIGHT && ui->carousel_pending_direction > 0))) {
            ui->carousel_pending_direction = 0;
        }
        /* Keymon's Menu after a Select release is ignored, but only when it
         * sends one: else a real Menu shortly after would be. */
        if (released == SDLK_RCTRL && ui->real_device) {
            ui->select_menu_pending = !(ui->select_brightness && keymon_brightness_combo(ui));
            ui->select_menu_until = SDL_GetTicks() + 1500;
        }
        if (released == SDLK_RCTRL) {
            ui->select_brightness = false;
        }
        /* On the device Menu releases come from platform/menu_button.c,
         * which also sees the lone release SDL drops. */
        if (released == SDLK_F1 && !ui->real_device && !ui->menu_combo) {
            menu_release(ui);
        }
        if (released == SDLK_RETURN) {
            ui->return_latched = false;
        }
        if (ui->list_video.swallow && released == ui->list_video.swallow_key) {
            ui->list_video.swallow = false;
            ui->list_video.swallow_key = SDLK_UNKNOWN;
        }
        if (released == ui->details.swallow_page_key) {
            ui->details.swallow_page_key = SDLK_UNKNOWN;
        }
    }
    /* Ignore repeats of a consumed confirm press until its release,
     * before a fullscreen video can take it as a dismissal. */
    if (event->type == SDL_KEYDOWN && ui->return_latched &&
        mainui_input_key(event->key.keysym.sym) == SDLK_RETURN) {
        return true;
    }
    /* Fullscreen list video: B and unbound X only dismiss the video. The
     * physical key that dismissed it is swallowed through its release, so
     * its repeat cannot also back out of the ROM list. Bound X shortcuts
     * still act normally on the list. */
    if (event->type == SDL_KEYDOWN && mainui_list_video_fullscreen(&ui->list_video) &&
        !(ui->device_enabled && ui->device_status.sleeping == 1)) {
        SDLKey pressed = mainui_input_key(event->key.keysym.sym);
        bool back = pressed == SDLK_ESCAPE || (pressed == SDLK_LSHIFT && !x_bound(ui));
        mainui_list_video_dismiss(&ui->list_video);
        if (back) {
            ui->held[pressed] = true;
            ui->list_video.swallow = true;
            ui->list_video.swallow_key = pressed;
            return true;
        }
    }
    if (event->type == SDL_KEYDOWN && ui->list_video.swallow &&
        mainui_input_key(event->key.keysym.sym) == ui->list_video.swallow_key) {
        return true;
    }
    if (ui->catalog_job.thread) {
        ui->x_armed = ui->y_armed = ui->select_armed = ui->start_armed = false;
        if (event->type == SDL_KEYUP && mainui_input_key(event->key.keysym.sym) == SDLK_RETURN) {
            ui->search_confirm_held = false;
        }
        SDLKey cancel = mainui_input_key(event->key.keysym.sym);
        if (event->type == SDL_KEYDOWN &&
            (cancel == SDLK_ESCAPE || (cancel == SDLK_LSHIFT && !x_bound(ui)))) {
            mainui_catalog_job_cancel(&ui->catalog_job);
            ui->catalog_generation++;
        }

        return true;
    }
    if (ui->name_input.open && (event->type == SDL_KEYDOWN || event->type == SDL_KEYUP)) {
        /* The keyboard owns both edges of its buttons. Never let a release
         * arm or execute an action on the screen beneath it. */
        ui->x_armed = ui->y_armed = ui->select_armed = ui->start_armed = false;
        SDLKey key = event->key.keysym.sym;
        if (event->type == SDL_KEYDOWN) {
            if (ui->name_input.select_down && (key == SDLK_HOME || key == SDLK_END)) {
                ui->select_brightness = true;
            }
            mainui_screen_name_input_key(ui, &event->key.keysym);
            if (!ui->name_input.open) {
                /* A, B and Start that closed it must not repeat into the
                 * underlying screen before their physical release. */
                if (key == SDLK_RETURN) {
                    ui->return_latched = true;
                }
                else if (key == SDLK_ESCAPE || key == SDLK_LCTRL || key == SDLK_F2) {
                    ui->held[mainui_input_key(key)] = true;
                }
            }
        }
        return true;
    }
    if (event->type == SDL_KEYUP && ui->search.release_pending &&
        mainui_input_key(event->key.keysym.sym) == SDLK_RETURN) {
        ui->search.release_pending = false;
        return true;
    }
    /* Y, Select and Start act when released, as stock acts on A, B, X, Y,
     * Select, Start and Menu. Keymon runs a Tweaks shortcut on Y by killing
     * MainUI as Y goes down; acting on the press as well could launch the
     * game Y is on, or at least put it first in Recents. While Select or
     * Start is held the other buttons are keymon's: Select with L2 or R2 is
     * brightness, Start with L2 or R2 volume, Select, Start and L1 or R1 the
     * CPU clock. MainUI ignores them, and they cancel Select and Start, so
     * no combo opens the context menu or reloads a list. */
    SDLKey key = mainui_input_key(event->key.keysym.sym);
    bool *armed = key == SDLK_LALT    ? &ui->y_armed
                  : key == SDLK_RCTRL ? &ui->select_armed
                  : key == SDLK_F2    ? &ui->start_armed
                                      : NULL;
    /* Another button pressed while X or Y is held cancels its release: it
     * would act on what that button moved to. The button itself still acts. */
    if (event->type == SDL_KEYDOWN && key != SDLK_LSHIFT) {
        ui->x_armed = false;
    }
    if (event->type == SDL_KEYDOWN && key != SDLK_LALT) {
        ui->y_armed = false;
    }
    /* Only if the game list or Game Info is still in front: a menu,
     * dialog, message or keyboard opened while X was held owns the keys. */
    if (event->type == SDL_KEYUP && key == SDLK_LSHIFT && ui->x_armed) {
        ui->x_armed = false;
        if (ui->device_enabled && ui->device_status.sleeping == 1) {
            return true;
        }
        if (game_list_open(ui) || game_info_open(ui)) {
            button_shortcut(ui, 'X');
        }
        else if (app_selected(ui)) {
            app_shortcut(ui, 'X');
        }
        return true;
    }
    if (event->type == SDL_KEYUP && armed && *armed) {
        *armed = false;
        SDL_Event press = *event;
        press.type = SDL_KEYDOWN;
        press.key.state = SDL_PRESSED;
        dispatch_key(ui, &press);
        ui->held[key] = false;
        return true;
    }
    bool combo =
        (ui->held[SDLK_RCTRL] && key != SDLK_RCTRL) || (ui->held[SDLK_F2] && key != SDLK_F2);
    if (event->type == SDL_KEYDOWN && combo) {
        ui->select_armed = ui->start_armed = false;
        if (ui->held[SDLK_RCTRL] && !ui->held[SDLK_F2] && (key == SDLK_HOME || key == SDLK_END)) {
            ui->select_brightness = true;
        }
        /* Held as keymon sees it: Start pressed during Select makes L2 or
         * R2 its volume, not brightness. */
        if (key > 0 && key < SDLK_LAST) {
            ui->held[key] = true;
        }
        return true;
    }
    if (event->type == SDL_KEYDOWN && key == SDLK_LSHIFT && (ui->x_armed || x_bound(ui))) {
        if (!ui->held[key] &&
            (((game_list_open(ui) || game_info_open(ui)) && game_selected(ui)) ||
             app_selected(ui)) &&
            !(ui->device_enabled && ui->device_status.sleeping == 1)) {
            ui->x_armed = true;
        }
        ui->held[key] = true;
        return true;
    }
    if (event->type == SDL_KEYDOWN && armed) {
        if (!ui->held[key]) {
            *armed = true;
        }
        ui->held[key] = true;
        return true;
    }
    if (event->type == SDL_KEYDOWN) {
        dispatch_key(ui, event);
        return true;
    }
    return event->type == SDL_QUIT || event->type == SDL_ACTIVEEVENT || event->type == SDL_KEYUP;
}
