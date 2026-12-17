/* SPDX-License-Identifier: GPL-3.0-only */
#include "app/loop.h"
#include "app/render.h"
#include "app/screen_events.h"
#include "app/wifi_power.h"
#include "localization/language.h"
#include "platform/audio.h"
#include "platform/input.h"
#include "platform/launch.h"
#include "platform/system_config.h"
#include "platform/timing.h"
#include "ui/carousel_worker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Uint32 timer_tick(Uint32 interval, void *unused)
{
    (void)unused;
    /* SDL invokes this on its timer thread. Only enqueue an event here;
     * font access, rendering and application-state mutation stay on the UI thread.
     */
    SDL_Event event;
    memset(&event, 0, sizeof event);
    event.type = SDL_USEREVENT;
    event.user.code = MAINUI_TICK_CODE;
    /* Slow frames must not fill SDL's bounded queue with repaint requests:
     * queued timer events can otherwise crowd out physical button presses. */
    if (SDL_PeepEvents(&event, 1, SDL_PEEKEVENT, SDL_EVENTMASK(SDL_USEREVENT)) == 0) {
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
    }
    return interval;
}

/* Stock's text for a Wi-Fi connection that failed (its translation 154). */
/* Joins took up to about 30 s on a noisy channel in testing. */
#define WIFI_JOIN_MS 30000u

/* After a connection is made: a wrong password shows only as a network that
 * is never joined. Say so on the Wi-Fi page once the join is overdue, and
 * take it back if the network is joined after all. */
static void wifi_join_check(MainUIApp *ui)
{
    MainUISettingsPage *page = &ui->settings_page;
    if (!ui->wifi_join_watch) {
        return;
    }
    if (!page->open || page->kind != SET_WIFI || !page->wifi) {
        /* Not known to have failed: choosing it again connects as before. */
        if (!ui->wifi_join_failed && !strcmp(page->retry_ssid, ui->wifi_join_ssid)) {
            page->retry_ssid[0] = 0;
        }
        ui->wifi_join_watch = false;
        return;
    }
    if (ui->wifi_join_fresh && ui->device_status.wifi == 1 &&
        !strcmp(ui->device_status.ssid, ui->wifi_join_ssid)) {
        /* Stock's "Connected", until the next button press. */
        snprintf(page->message, sizeof page->message, "%s", mainui_translate(147, "Connected"));
        page->message_held = true;
        if (!strcmp(page->retry_ssid, ui->wifi_join_ssid)) {
            page->retry_ssid[0] = 0;
        }
        ui->wifi_join_watch = false;
    }
    else if (!ui->wifi_join_failed && (Sint32)(SDL_GetTicks() - ui->wifi_join_until) >= 0) {
        snprintf(page->message, sizeof page->message, "%s",
                 mainui_translate(154, MAINUI_WIFI_FAILED));
        page->message_held = true;
        ui->wifi_join_failed = true;
        fprintf(stderr, "[wifi] %s not joined within %u s\n", ui->wifi_join_ssid,
                WIFI_JOIN_MS / 1000);
        /* Its saved password may be wrong: choosing it again asks for one. */
        snprintf(page->retry_ssid, sizeof page->retry_ssid, "%s", ui->wifi_join_ssid);
    }
}

const char *mainui_wifi_connecting(void)
{
    static char text[160];
    snprintf(text, sizeof text, "%s...", mainui_translate(133, "Connect"));
    return text;
}

/* The Wi-Fi page says "Connect..." for as long as a connection is under
 * way: its job, queued or running, then the wait for the network to be
 * joined. The connection's state decides, so a job that ends or a button
 * that clears the message does not take it away. Joined, failed or left,
 * the message is the one set there. */
static void wifi_connecting_message(MainUIApp *ui)
{
    MainUISettingsPage *page = &ui->settings_page;
    if (!ui->wifi_connecting) {
        return;
    }
    const MainUIDeviceJob *job = &ui->device_job;
    bool running = job->thread && (job->operation == 3 || job->operation == 7 ||
                                   job->queued_operation == 3 || job->queued_operation == 7);
    bool waiting = ui->wifi_join_watch && !ui->wifi_join_failed;
    if (!(running || waiting) || !page->open || page->kind != SET_WIFI || !page->wifi) {
        ui->wifi_connecting = false;
        if (!strcmp(page->message, mainui_wifi_connecting())) {
            page->message[0] = 0;
        }
        return;
    }
    snprintf(page->message, sizeof page->message, "%s", mainui_wifi_connecting());
    page->message_held = false;
}

/* Whether system.json saves Wi-Fi as off. It checks the SD card's stamp,
 * not its JSON, if system.json has not changed since the last call; a change
 * made by another program shows on Settings and an open Wi-Fi page. */
static bool saved_wifi_off(MainUIApp *ui)
{
    static MainUIFileStamp system_stamp;
    static char system_sd[4096];
    static bool known, wifi_disabled;
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/system.json", ui->sd);
    if (n > 0 && n < (int)sizeof path) {
        MainUIFileStamp current = mainui_file_stamp(path);
        if (!known || strcmp(system_sd, ui->sd) ||
            !mainui_file_stamp_equal(system_stamp, current)) {
            cJSON *system = mainui_system_read(ui->sd);
            const cJSON *wifi = cJSON_GetObjectItemCaseSensitive(system, "wifi");
            wifi_disabled = cJSON_IsNumber(wifi) && wifi->valuedouble == 0;
            mainui_wifi_external(ui, mainui_system_wifi(system));
            cJSON_Delete(system);
            system_stamp = current;
            snprintf(system_sd, sizeof system_sd, "%s", ui->sd);
            known = true;
        }
    }
    else {
        wifi_disabled = false;
        known = false;
    }
    return wifi_disabled;
}

bool mainui_poll_jobs(MainUIApp *ui)
{
    mainui_about_update(&ui->about_job, &ui->settings_page);
    ui->about_visible = ui->settings_page.open && ui->settings_page.kind == SET_ABOUT;
    if (ui->device_enabled && ui->about_visible && !ui->about_job.visible &&
        !ui->about_job.thread) {
        mainui_about_start(&ui->about_job, &ui->device_adapter, ui->sd);
    }
    ui->about_job.visible = ui->about_visible;
    bool wifi_visible = ui->settings_page.open && ui->settings_page.kind == SET_WIFI;
    if (wifi_visible && !ui->wifi_was_visible) {
        ui->next_wifi_scan = SDL_GetTicks();
    }
    ui->wifi_was_visible = wifi_visible;
    bool resumed = false, quit = false;
    if (ui->signals) {
        mainui_device_signals_take(&resumed, &quit);
    }
    if (quit) {
        ui->running = false;
        ui->stopped = true;
        return false;
    }
    if (ui->device_enabled) {
        bool status_ready = false;
        if (ui->device_job.thread) {
            int completed = mainui_device_job_take(&ui->device_job);
            int operation = ui->device_job.operation;
            if (completed >= 0) {
                status_ready = true;
                if (operation == 3 || operation == 4 || operation == 7) {
                    ui->next_wifi_scan = SDL_GetTicks() + 3000;
                }
                /* Jobs run one at a time: a status refresh done after a
                 * connection saved the status after it. A scan is no proof:
                 * it succeeds also when its own refresh could not be saved. */
                if (completed > 0 && operation == 0) {
                    ui->wifi_join_fresh = true;
                }
            }
            /* Why a Wi-Fi action failed, also with the Wi-Fi page closed. */
            if (!completed && operation && *ui->device_job.adapter.error) {
                fprintf(stderr, "[wifi] %s\n", ui->device_job.adapter.error);
            }
            /* A status read after turning Wi-Fi on or off is the first to use. */
            if (completed > 0 && operation == 0) {
                ui->wifi_status_stale = false;
            }
            if (completed >= 0 && operation && ui->settings_page.open &&
                ui->settings_page.kind == SET_WIFI) {
                if (!ui->settings_page.message_held) {
                    ui->settings_page.message[0] = 0;
                }
                /* Stock's notice for a connection that failed; turning Wi-Fi
                 * on says why it could not. Both stay until a button press. */
                if (!completed && (operation == 3 || operation == 7)) {
                    ui->wifi_join_watch = false;
                }
                /* A saved network that could not be selected asks for its
                 * password when it is chosen again. */
                if (!completed && operation == 7) {
                    snprintf(ui->settings_page.retry_ssid, sizeof ui->settings_page.retry_ssid,
                             "%s", ui->device_job.ssid);
                }
                if (!completed && (operation == 3 || operation == 7)) {
                    snprintf(ui->settings_page.message, sizeof ui->settings_page.message, "%s",
                             mainui_translate(154, MAINUI_WIFI_FAILED));
                    ui->settings_page.message_held = true;
                }
                /* The password is only checked as the network is joined.
                 * Meanwhile choosing that network again asks for its
                 * password: a new attempt replaces this one. */
                if (completed && (operation == 3 || operation == 7)) {
                    snprintf(ui->wifi_join_ssid, sizeof ui->wifi_join_ssid, "%s",
                             ui->device_job.ssid);
                    ui->wifi_join_until = SDL_GetTicks() + WIFI_JOIN_MS;
                    ui->wifi_join_watch = true;
                    ui->wifi_join_failed = ui->wifi_join_fresh = false;
                    snprintf(ui->settings_page.retry_ssid, sizeof ui->settings_page.retry_ssid,
                             "%s", ui->device_job.ssid);
                }
                if (completed && operation == 4) {
                    mainui_settings_page_scan_results(&ui->settings_page,
                                                      ui->device_adapter.runtime);
                }
                if (completed && operation == 5 && ui->settings_page.wifi) {
                    ui->next_wifi_scan = SDL_GetTicks();
                }
            }
            /* Turning Wi-Fi on or off ended, or could not start after the
             * change before it (completed 0): Settings and the page say so. */
            if (completed >= 0 && (operation == 5 || operation == 6)) {
                mainui_wifi_power_done(ui, operation, completed > 0);
            }
        }
        /* No scan while a keyboard is open or a connection is under way:
         * one job runs at a time, and the status refreshes that tell the
         * network was joined need it. */
        if (wifi_visible && ui->settings_page.wifi && !ui->device_job.thread &&
            !ui->name_input.open && !ui->wifi_connecting &&
            (Sint32)(SDL_GetTicks() - ui->next_wifi_scan) >= 0) {
            /* A scan turns Wi-Fi on: none while Wi-Fi is saved off, whether
             * another program turned it off since the last poll or a failed
             * Off left the switch showing ON. Checked again at the next one. */
            bool saved_off = ui->real_device && ui->device_status.model.wifi && !ui->snapshot &&
                             saved_wifi_off(ui);
            if (saved_off) {
                ui->next_wifi_scan = SDL_GetTicks() + 5500;
            }
            else if (ui->settings_page.wifi &&
                     mainui_device_job_start(&ui->device_job, &ui->device_adapter, 4, NULL, NULL)) {
                ui->next_wifi_scan = SDL_GetTicks() + 5500;
                if (!ui->settings_page.network_count && !ui->settings_page.message_held) {
                    snprintf(ui->settings_page.message, sizeof ui->settings_page.message,
                             "Scanning...");
                }
            }
        }
        Uint32 now = SDL_GetTicks();
        Uint32 status_interval =
            ui->settings_open || ui->settings_page.open || ui->language_open ? 1000 : 5000;
        /* Entering Settings must shorten an already scheduled background poll. */
        if ((Sint32)(ui->next_device_check - now) > (Sint32)status_interval) {
            ui->next_device_check = now + status_interval;
        }
        bool refresh_due = resumed || (Sint32)(now - ui->next_device_check) >= 0;
        if (status_ready || refresh_due) {
            if (refresh_due) {
                ui->next_device_check = now + status_interval;
            }
            int previous_sleep = ui->device_status.sleeping;
            ui->device_status = mainui_device_status(&ui->device_adapter);
            /* Without a real device no status job runs: its files are read
             * as they are, and are the status after a power change. */
            if (!ui->real_device) {
                ui->wifi_status_stale = false;
            }
            /* Joined: a later disconnect shows at once, not as ON. */
            if (!ui->wifi_status_stale && ui->device_status.wifi == 1) {
                ui->wifi_joining = false;
            }
            ui->next_battery_check = now + 1000;
            if (!ui->battery_override) {
                ui->theme.battery_percent = ui->device_status.battery;
                ui->theme.battery_charging = ui->device_status.charging;
            }
            if (resumed || previous_sleep != ui->device_status.sleeping) {
                ui->active_at = now;
                mainui_audio_pause(!resumed && ui->device_status.sleeping == 1);
                mainui_media_sleep(&ui->details.media, !resumed && ui->device_status.sleeping == 1,
                                   now);
                /* A list's preview stops; it starts again on waking. */
                mainui_list_video_sleep(&ui->list_video);
                memset(ui->held, 0, sizeof ui->held);
                /* The keyboard's too: its releases are drained below. */
                mainui_name_input_reset_keys(&ui->name_input);
                /* As on focus loss: a release after sleep is no press. */
                ui->x_armed = ui->y_armed = ui->select_armed = ui->start_armed = false;
                ui->select_brightness = false;
                ui->menu_down = ui->menu_combo = false;
                memset(ui->menu_combo_keys, 0, sizeof ui->menu_combo_keys);
                SDL_EnableKeyRepeat(0, 0);
                SDL_Event stale[16];
                for (int drained = 0; drained < 256; drained += 16) {
                    if (SDL_PeepEvents(stale, 16, SDL_GETEVENT, SDL_KEYDOWNMASK | SDL_KEYUPMASK) <=
                        0) {
                        break;
                    }
                }
                SDL_EnableKeyRepeat(ui->config.repeat_delay, ui->config.repeat_interval);
                ui->letter_jump.active = false;
                ui->search_confirm_held = ui->search.release_pending = false;
                /* Sleep cancels a confirmation; held keys are unknown. */
                ui->confirmation = -1;
                ui->return_latched = false;
            }
            if (refresh_due && ui->real_device && ui->device_status.model.wifi &&
                !ui->device_job.thread && !ui->snapshot) {
                bool wifi_disabled = saved_wifi_off(ui);
                if (!wifi_disabled) {
                    mainui_device_job_start(&ui->device_job, &ui->device_adapter, 0, NULL, NULL);
                }
                else {
                    ui->device_status.wifi = 0;
                    ui->device_status.wifi_signal = 0;
                    ui->device_status.address[0] = ui->device_status.ssid[0] = 0;
                }
            }
        }
        /* The battery and charging state every second, as Onion's own screens
         * check them (battery_hasChanged()), not only with the status poll:
         * the charging icon comes and goes within about 2 s. A frame is drawn
         * only when either changed. */
        else if (!ui->battery_override && (Sint32)(now - ui->next_battery_check) >= 0) {
            ui->next_battery_check = now + 1000;
            mainui_device_battery(&ui->device_adapter, &ui->device_status);
            ui->theme.battery_percent = ui->device_status.battery;
            ui->theme.battery_charging = ui->device_status.charging;
        }
        ui->theme.wifi_online = ui->device_status.wifi == 1;
        ui->theme.hotspot_on = ui->device_status.hotspot == 1;
        ui->theme.wifi_signal_level = ui->device_status.wifi_signal;
        snprintf(ui->theme.wifi_address, sizeof ui->theme.wifi_address, "%s",
                 ui->device_status.wifi == 1 ? ui->device_status.address : "");
        if (ui->settings_page.open) {
            snprintf(ui->settings_page.device_status, sizeof ui->settings_page.device_status,
                     "%s%s",
                     ui->device_status.wifi == 1   ? "Connected: "
                     : ui->device_status.wifi == 0 ? "Wi-Fi disconnected"
                                                   : "Wi-Fi status unavailable",
                     ui->device_status.wifi == 1 ? ui->device_status.ssid : "");
            ui->settings_page.wifi_connection = ui->device_status.wifi;
            snprintf(ui->settings_page.connected_ssid, sizeof ui->settings_page.connected_ssid,
                     "%s", ui->device_status.wifi == 1 ? ui->device_status.ssid : "");
            ui->settings_page.audio_available = mainui_audio_available();
            ui->settings_page.sleeping = ui->device_status.sleeping;
        }
        wifi_join_check(ui);
    }
    wifi_connecting_message(ui);
    return true;
}

bool mainui_reap_jobs(MainUIApp *ui)
{
    bool handled = false;
    bool carousel_shown = ui->catalog && !ui->catalog->depth && !ui->library && !ui->home &&
                          mainui_console_mode(ui) == MAINUI_CONSOLE_CAROUSEL;
    bool visible = mainui_menu_carousel_service(
        &ui->menu_view, carousel_shown ? ui->catalog : NULL, carousel_shown ? &ui->view : NULL,
        carousel_shown ? &ui->console_view : NULL, &handled);
    if (handled && carousel_shown) {
        ui->carousel_offscreen = !visible;
        if (visible) {
            ui->idle_tick = false;
        }
    }
    /* A console list's row picture: the next one read, then the page drawn
     * again once all its pictures are in, or at MAINUI_MINIATURE_WAIT_MS
     * after they were asked for, even with no other read finishing then
     * (mainui_wait_interval wakes for it); not input, so no sound and no
     * new marquee. */
    bool pictures = ui->console_view.row_icon == MAINUI_ROW_ICON_CONSOLE;
    bool listed = pictures && ui->catalog && !ui->catalog->depth && !ui->library && !ui->home &&
                  !ui->apps && mainui_console_mode(ui) == MAINUI_CONSOLE_LIST;
    if (handled && listed) {
        mainui_menu_miniatures_prepare(&ui->menu_view, ui->catalog, &ui->view,
                                       ui->console_view.thumbs, ui->config.rows, false);
        Uint32 due = mainui_menu_miniatures_due(&ui->menu_view);
        if (visible && (!ui->miniature_redraw || (Sint32)(due - ui->miniature_redraw_at) < 0)) {
            ui->miniature_redraw_at = due;
        }
        ui->miniature_redraw = ui->miniature_redraw || visible;
        ui->carousel_offscreen = true;
    }
    if (ui->miniature_redraw && (!listed || !mainui_menu_miniatures_pending(&ui->menu_view) ||
                                 (Sint32)(SDL_GetTicks() - ui->miniature_redraw_at) >= 0)) {
        /* Off the list, its own frame shows them. */
        ui->miniature_redraw = false;
        if (listed) {
            ui->carousel_offscreen = false;
            ui->idle_tick = false;
            if (!handled && mainui_menu_miniatures_pending(&ui->menu_view)) {
                /* At the deadline itself, with a read still under way. */
                Uint32 asked = ui->miniature_redraw_at - MAINUI_MINIATURE_WAIT_MS;
                mainui_count_add("miniature-late-draws", 1);
                mainui_count_add("miniature-late-ms", (int)(SDL_GetTicks() - asked));
            }
        }
    }
    if (ui->launch_pending && !ui->snapshot) {
        mainui_mark(MAINUI_MARK_HANDOFF);
        return false;
    }
    if (ui->catalog_job.thread && ui->snapshot && ui->input_script && *ui->input_script == 'C') {
        ui->input_script++;
        mainui_catalog_job_cancel(&ui->catalog_job);
        ui->catalog_generation++;
    }
    if (ui->catalog_job.thread) {
        MainUIJobKind kind = ui->catalog_job.kind;
        MainUISession completed = {0};
        MainUISearch found = {0};
        MainUIJobResult result = mainui_catalog_job_take(&ui->catalog_job, ui->catalog_generation,
                                                         &completed, &found, ui->message_body);
        /* Started again where it was: the remembered console, found, has
         * its ROM list opened next (startup.c). */
        bool enter_console = false;
        if (result == JOB_READY && kind == JOB_SEARCH) {
            if (completed.catalog) {
                MainUICatalog **target =
                    completed.section == MAINUI_MENU_EXPERT ? &ui->expert : &ui->games;
                if (*target) {
                    mainui_catalog_close(*target);
                    free(*target);
                }
                *target = ui->catalog = completed.catalog;
                completed.catalog = NULL;
            }
            mainui_search_close(&ui->search);
            ui->search = found;
            found = (MainUISearch){0};
            ui->library = ui->search.results;
            ui->view = ui->search.view;
            ui->search.release_pending = ui->search_confirm_held;
            mainui_launch_clear_search(ui->handoff_dir);
            ui->search_keyboard = false;
            mainui_name_input_close(&ui->name_input);
        }
        else if (result == JOB_READY && completed.catalog) {
            if (completed.section == MAINUI_MENU_APPS) {
                if (ui->apps) {
                    mainui_catalog_close(ui->apps);
                    free(ui->apps);
                }
                ui->apps = completed.catalog;
                ui->apps_view = completed.view;
                mainui_apps_fit(ui);
                ui->home = true;
            }
            else {
                bool expert = completed.section == MAINUI_MENU_EXPERT;
                MainUICatalog **target = expert ? &ui->expert : &ui->games;
                MainUIViewport *saved = expert ? &ui->expert_view : &ui->games_view;
                /* Opening Games or Expert reads the consoles again: select the
                 * console that was selected before, wherever it is now. Its
                 * config file names it: two emulators can share a ROM folder. */
                char previous[MAINUI_PATH_MAX] = "";
                /* First opened since MainUI started: the console remembered
                 * from before, or the first if it is gone. */
                int position = expert ? MAINUI_POSITION_EXPERT : MAINUI_POSITION_GAMES;
                bool remembered = kind == JOB_DISCOVER && ui->console_position_pending[position];
                if (remembered) {
                    snprintf(previous, sizeof previous, "%s",
                             ui->console_position.console[position]);
                    ui->console_position_pending[position] = false;
                }
                else if (kind == JOB_DISCOVER && *target && saved->selected >= 0 &&
                         saved->selected < (*target)->pages[0].count &&
                         (*target)->pages[0].entries[saved->selected].config) {
                    snprintf(previous, sizeof previous, "%s",
                             (*target)->pages[0].entries[saved->selected].config);
                }
                if (*target) {
                    mainui_catalog_close(*target);
                    free(*target);
                }
                *target = completed.catalog;
                ui->catalog = completed.catalog;
                ui->view = completed.view;
                if (kind == JOB_DISCOVER && ui->catalog->pages[0].count) {
                    int row = remembered ? 0
                              : saved->selected < ui->catalog->pages[0].count
                                  ? saved->selected
                                  : ui->catalog->pages[0].count - 1;
                    for (int i = 0; *previous && i < ui->catalog->pages[0].count; i++) {
                        const MainUIEntry *entry = &ui->catalog->pages[0].entries[i];
                        const char *config =
                            remembered ? mainui_console_position_identity(entry) : entry->config;
                        if (config && !strcmp(config, previous)) {
                            row = i;
                            /* A console gone leaves its section's grid. */
                            enter_console = remembered && ui->restore_rom_list;
                            break;
                        }
                    }
                    mainui_browser_grid_restore(ui->catalog, &ui->view, row < 0 ? 0 : row);
                }
                /* Opened again where it was: at the first entry, not at the
                 * place romwinidx.json keeps for the list. */
                if (kind == JOB_ENTER && ui->restore_first_entry && ui->catalog->depth) {
                    mainui_viewport_restore(&ui->view, mainui_browser_count(ui->catalog),
                                            ui->config.rows, 0, 0, ui->config.rows - 1);
                }
                if (expert) {
                    ui->expert_view = ui->view;
                }
                else {
                    ui->games_view = ui->view;
                }
                ui->home = false;
            }
            completed.catalog = NULL;
        }
        else if (result == JOB_READY && completed.library) {
            /* Details shows a row of the list being replaced, which may be
             * gone or moved: back to the list, at the restored selection. */
            mainui_details_close(&ui->details);
            if (ui->library) {
                mainui_library_close(ui->library);
                free(ui->library);
            }
            ui->library = completed.library;
            completed.library = NULL;
            ui->view = completed.view;
        }
        bool recovering = ui->page_recovery && (kind == JOB_RELOAD || kind == JOB_REPAIR_SYSTEM);
        if (recovering && result == JOB_CANCELLED) {
            /* Once the worker is finished, a marker it never consumed cannot
             * leak into a later visit to this console. */
            if (ui->catalog && ui->catalog->depth > 0) {
                mainui_catalog_cancel_scan_only(ui->catalog->pages[1].path);
            }
            /* Back during recovery leaves the list instead of starting the
             * next step; it reopens at its top. */
            ui->page_recovery = 0;
            if (ui->catalog && !ui->library) {
                mainui_viewport_restore(&ui->view, ui->view.total, ui->config.rows, 0, 0,
                                        ui->config.rows - 1);
                mainui_browser_back(ui->catalog, &ui->view);
            }
        }
        if (result == JOB_FAILED && recovering) {
            /* The next recovery step follows when the page is drawn again. */
            fprintf(stderr, "%s\n", ui->message_body);
            ui->message_body[0] = 0;
        }
        else if (result == JOB_FAILED) {
            if (kind == JOB_SEARCH && ui->name_input.open) {
                snprintf(ui->name_input.error, sizeof ui->name_input.error, "%.159s",
                         ui->message_body);
            }
            else {
                snprintf(ui->message_title, sizeof ui->message_title, "Catalog unavailable");
            }
        }
        if (result != JOB_WAITING) {
            ui->preview_sync_once = true;
            /* Consoles' game counts, read before a refresh, are read again:
             * the list's, and the carousel's with its names. */
            ui->console_games_catalog = NULL;
            ui->menu_view.carousel_catalog = NULL;
            ui->selected_at = SDL_GetTicks();
            ui->cached_start = -1;
            ui->menu_view.cached_start = -1;
            /* Keep the thumbnail LRU across catalog replacements and list entry. */
            if (ui->heading) {
                SDL_FreeSurface(ui->heading);
            }
            ui->heading = TTF_RenderUTF8_Blended(ui->theme.title_font,
                                                 ui->search.results ? ui->search.title
                                                 : ui->library ? mainui_library_heading(ui->library)
                                                 : ui->catalog ? mainui_catalog_heading(ui->catalog)
                                                               : "Games",
                                                 ui->heading_color);
        }
        mainui_session_close(&completed);
        mainui_search_close(&found);
        if (result != JOB_WAITING) {
            /* Once: any other result (Back while it loads, say) ends it. */
            ui->restore_rom_list = ui->restore_first_entry = false;
        }
        if (enter_console) {
            ui->restore_first_entry = mainui_screen_enter_console(ui);
        }
    }
    return true;
}

bool mainui_marquee_moving(const MainUIApp *ui, Uint32 now)
{
    Uint32 start = ui->selected_at + (Uint32)ui->config.scroll_delay;
    return ui->animate && !ui->letter_jump.active &&
           (Sint32)(now - start) >= -MAINUI_MARQUEE_FRAME_MS;
}

void mainui_marquee_hold(MainUIApp *ui, bool hold, Uint32 now)
{
    if (hold && !ui->marquee_held) {
        ui->marquee_held = true;
        ui->marquee_held_at = now;
    }
    else if (!hold && ui->marquee_held) {
        bool later = (Sint32)(ui->selected_at - ui->marquee_held_at) > 0;
        Uint32 shift = now - (later ? ui->selected_at : ui->marquee_held_at);
        /* Paced frames counted so far stay this selection's. */
        if (ui->marquee_origin == ui->selected_at) {
            ui->marquee_origin += shift;
        }
        ui->selected_at += shift;
        ui->marquee_due += shift;
        ui->marquee_held = false;
    }
}

Uint32 mainui_marquee_elapsed(const MainUIApp *ui, Uint32 now)
{
    if (ui->marquee_held) {
        Sint32 held = (Sint32)(ui->marquee_held_at - ui->selected_at);
        return held > 0 ? (Uint32)held : 0;
    }
    return now - ui->selected_at;
}

int mainui_wait_interval(const MainUIApp *ui, Uint32 now)
{
    /* Workers post completion events; only visible animation needs fast ticks.
     * Keep letter-jump responsive independently of the marquee frame rate. */
    int interval = ui->letter_jump.active           ? 17
                   : mainui_marquee_moving(ui, now) ? MAINUI_MARQUEE_FRAME_MS
                   : ui->device_enabled             ? 500
                                                    : 5000;
    /* A long title still in its scroll delay keeps normal maintenance ticks,
     * but wakes exactly when it starts to move. */
    if (ui->animate && !ui->letter_jump.active && interval > MAINUI_MARQUEE_FRAME_MS) {
        Sint32 until = (Sint32)(ui->selected_at + (Uint32)ui->config.scroll_delay - now);
        if (until > 0 && until < interval) {
            interval = (int)until;
        }
    }
    /* Wake for a queued tap even after the slide's 40 ms repaint ticks end. */
    int carousel_due = mainui_screen_carousel_due(ui, now);
    if (carousel_due >= 0 && carousel_due < interval) {
        interval = carousel_due > 0 ? carousel_due : 1;
    }
    /* A coalesced Carousel update must still repaint at its deadline even
     * if the user stops pressing keys before another input event arrives. */
    if (ui->carousel_frame_pending) {
        Sint32 due = (Sint32)(ui->last_screen_present_at + MAINUI_MARQUEE_FRAME_MS - now);
        if (due <= 0) {
            due = 1;
        }
        if (due < interval) {
            interval = due;
        }
    }
    /* The console carousel's slide, at the title's pace while it lasts. */
    if (mainui_menu_carousel_sliding(&ui->menu_view) &&
        mainui_console_mode(ui) == MAINUI_CONSOLE_CAROUSEL && interval > MAINUI_MARQUEE_FRAME_MS) {
        interval = MAINUI_MARQUEE_FRAME_MS;
    }
    /* Game Info description animates only while visible and overflowing. */
    int details_due = mainui_details_auto_due(&ui->details, now);
    if (details_due >= 0 && details_due < interval) {
        interval = details_due > 0 ? details_due : 1;
    }
    /* A playing video wakes when its next decoded frame is due; the decoder
     * posts an event for a frame decoded later. */
    int due = mainui_media_due(&ui->details.media, now);
    if (due >= 0 && due < interval) {
        interval = due > 0 ? due : 1;
    }
    /* Likewise a list's video preview, and the moment it is to start. */
    due = mainui_list_video_due(&ui->list_video, now);
    if (due >= 0 && due < interval) {
        interval = due > 0 ? due : 1;
    }
    /* Console list row pictures held for the rest of the page: drawn by
     * their deadline even if no other read finishes. */
    if (ui->miniature_redraw) {
        Sint32 until = (Sint32)(ui->miniature_redraw_at - now);
        if (until < interval) {
            interval = until > 0 ? until : 1;
        }
    }
    if (ui->catalog_job.thread) {
        Uint32 elapsed = now - ui->catalog_job.started_at;
        if (elapsed < 500 && (Uint32)interval > 500 - elapsed) {
            interval = (int)(500 - elapsed);
        }
    }
    return interval;
}

/* SDL 1.2's timer and SDL_WaitEvent both poll on the 10 ms kernel tick, so
 * marquee frames arrived 20-60 ms apart and the title moved in uneven jumps.
 * While a title scrolls, sleep to fixed deadlines 40 ms (four ticks) apart.
 * On the device every wake lands just after a tick, so the first deadline,
 * 35 ms after a wake, and all later ones sit mid-interval, clear of tick
 * boundaries: each frame then wakes exactly 40 ms after the previous one. */
static void paced_wait(MainUIApp *ui, SDL_Event *event)
{
    Uint32 now = SDL_GetTicks();
    if (ui->marquee_origin != ui->selected_at) {
        ui->marquee_origin = ui->selected_at;
        ui->marquee_steps = 0;
        ui->marquee_paced = false;
    }
    Uint32 start = ui->selected_at + (Uint32)ui->config.scroll_delay;
    if (!ui->marquee_paced || (Sint32)(now - ui->marquee_due) > MAINUI_MARQUEE_FRAME_MS) {
        ui->marquee_due = now + MAINUI_MARQUEE_FRAME_MS - 5;
        ui->marquee_paced = true;
    }
    for (;;) {
        if (SDL_PollEvent(event)) {
            /* Decoder notifications can arrive between paced marquee frames.
             * Consume them here: the next 40 ms tick advances the video and
             * title together. Otherwise each notification interrupts pacing
             * even though render.c postpones the video redraw anyway.
             * Never delay user input or other system events. */
            if (event->type == SDL_USEREVENT && event->user.code == MAINUI_VIDEO_CODE) {
                continue;
            }
            return;
        }
        Sint32 remaining = (Sint32)(ui->marquee_due - SDL_GetTicks());
        if (remaining <= 0) {
            ui->marquee_due += MAINUI_MARQUEE_FRAME_MS;
            if ((Sint32)(SDL_GetTicks() - start) >= 0) {
                ui->marquee_steps++;
            }
            memset(event, 0, sizeof *event);
            event->type = SDL_USEREVENT;
            event->user.code = MAINUI_TICK_CODE;
            return;
        }
        /* Input slices end before the deadline even on a coarse kernel tick;
         * one final sleep then targets the deadline itself. Input latency
         * stays under 30 ms. */
        SDL_Delay(remaining > 20 ? 10 : (Uint32)remaining);
    }
}

static SDL_TimerID add_timer(Uint32 interval)
{
#ifdef MAINUI_TEST_FAULTS
    if (getenv("MAINUI_TEST_TIMER_FAILURE")) {
        return NULL;
    }
#endif
    return SDL_AddTimer(interval, timer_tick, NULL);
}

/* Without the SDL timer, SDL_WaitEvent would block until input arrives and
 * battery and Wi-Fi checks and idle repaints would stop. Wait on a deadline instead
 * and post the tick ourselves; the timer is retried on the next wait. */
static void deadline_wait(MainUIApp *ui, SDL_Event *event, int interval)
{
    if (!ui->timer_failure_logged) {
        fprintf(stderr, "SDL_AddTimer failed (%s); waking on a %d ms deadline\n", SDL_GetError(),
                interval);
        ui->timer_failure_logged = true;
    }
    Uint32 deadline = SDL_GetTicks() + (Uint32)interval;
    for (;;) {
        if (SDL_PollEvent(event)) {
            return;
        }
        Sint32 remaining = (Sint32)(deadline - SDL_GetTicks());
        if (remaining <= 0) {
            memset(event, 0, sizeof *event);
            event->type = SDL_USEREVENT;
            event->user.code = MAINUI_TICK_CODE;
            return;
        }
        SDL_Delay(remaining > 10 ? 10 : (Uint32)remaining);
    }
}

bool mainui_wait_event(MainUIApp *ui, SDL_Event *event)
{
    int interval = mainui_wait_interval(ui, SDL_GetTicks());
    /* Paced frames only while the title moves; the scroll delay uses the normal
     * wait, so maintenance keeps running however long the delay is. */
    bool paced = !ui->input_script && mainui_marquee_moving(ui, SDL_GetTicks());
    if (ui->timer && (paced || ui->timer_interval != interval)) {
        SDL_RemoveTimer(ui->timer);
        ui->timer = NULL;
    }
    if (!paced) {
        ui->marquee_paced = false;
    }
    if (!ui->timer && !paced) {
        ui->timer_interval = interval;
        ui->timer = add_timer((Uint32)interval);
    }
    bool scripted_event = false;
    memset(event, 0, sizeof *event);
    if (ui->input_script &&
        ((ui->catalog_job.thread && *ui->input_script != 'C') || ui->device_job.thread)) {
        SDL_Delay(1);
        event->type = SDL_USEREVENT;
    }
    else if (ui->input_script && ui->letter_jump.active) {
        event->type = SDL_USEREVENT;
    }
    else if (ui->input_script && ui->script_release) {
        scripted_event = true;
        event->type = SDL_KEYUP;
        event->key.keysym.sym = ui->script_release;
        ui->script_release = SDLK_UNKNOWN;
    }
    else if (ui->input_script && *ui->input_script) {
        scripted_event = true;
        event->type = SDL_KEYDOWN;
        /* X, Y, Select and Start can act on release: alone they are a tap
         * (press and release); + presses them only, - releases any key. */
        bool hold = *ui->input_script == '+';
        if (*ui->input_script == '-') {
            event->type = SDL_KEYUP;
            ui->input_script++;
        }
        else if (hold) {
            ui->input_script++;
        }
        event->key.keysym.sym =
            *ui->input_script == 'C' ? SDLK_ESCAPE : mainui_input_script(*ui->input_script);
        /* A and B are the physical buttons; E (Enter) and C (cancelling a
         * job) stay what they are. */
        if (ui->config.swap_ab && (*ui->input_script == 'A' || *ui->input_script == 'B')) {
            mainui_input_swap_ab(event, SDLK_RETURN, SDLK_ESCAPE);
        }
        if (*ui->input_script) {
            ui->input_script++;
        }
        if (event->type == SDL_KEYDOWN && !hold &&
            (event->key.keysym.sym == SDLK_LALT || event->key.keysym.sym == SDLK_LSHIFT ||
             event->key.keysym.sym == SDLK_RCTRL || event->key.keysym.sym == SDLK_F2 ||
             (ui->name_input.open &&
              (event->key.keysym.sym == SDLK_RETURN || event->key.keysym.sym == SDLK_HOME ||
               event->key.keysym.sym == SDLK_END)))) {
            ui->script_release = event->key.keysym.sym;
        }
        /* A scripted A, E, B, Left or Right is a new press, as if released
         * after the last one; +A, +E, +B, +L and +R are repeats of the key
         * held down, which a press used up ignores until released. */
        if (event->type == SDL_KEYDOWN && !hold &&
            (event->key.keysym.sym == SDLK_ESCAPE || event->key.keysym.sym == SDLK_LEFT ||
             event->key.keysym.sym == SDLK_RIGHT || event->key.keysym.sym == SDLK_RETURN)) {
            ui->held[event->key.keysym.sym] = false;
            if (event->key.keysym.sym == SDLK_RETURN) {
                ui->return_latched = false;
            }
        }
        if (event->key.keysym.sym == SDLK_UNKNOWN) {
            fprintf(stderr, "Invalid --input action\n");
            ui->status = 2;
            ui->running = false;
        }
    }
    else if (paced) {
        paced_wait(ui, event);
    }
    else if (ui->input_script && !ui->snapshot && !ui->script_done) {
        /* Told once, so a test knows when to stop it (--handoff-dir). */
        ui->script_done = true;
        fprintf(stderr, "[input] done\n");
        event->type = SDL_USEREVENT;
    }
    else if (!ui->timer) {
        deadline_wait(ui, event, interval);
    }
    else if (!SDL_WaitEvent(event)) {
        ui->status = 4;
        return false;
    }
    if (!scripted_event && (ui->handheld_input || ui->real_device)) {
        mainui_input_device_event(event);
        if (ui->config.swap_ab) {
            mainui_input_swap_ab(event, SDLK_RETURN, SDLK_ESCAPE);
        }
    }
    /* A video's frames are not input: a list's preview keeps its partial
     * frames, and the gallery redraws for them anyway. */
    ui->idle_tick =
        event->type == SDL_USEREVENT &&
        (event->user.code == MAINUI_TICK_CODE || event->user.code == MAINUI_STATUS_CODE ||
         event->user.code == MAINUI_VIDEO_CODE || event->user.code == MAINUI_CAROUSEL_READY_CODE);
    ui->video_wake = event->type == SDL_USEREVENT && event->user.code == MAINUI_VIDEO_CODE;
    if (event->type != SDL_USEREVENT || event->user.code != MAINUI_CAROUSEL_READY_CODE) {
        ui->carousel_offscreen = false;
    }
    if (!ui->idle_tick &&
        !(event->type == SDL_USEREVENT && event->user.code == MAINUI_CAROUSEL_READY_CODE)) {
        ui->active_at = SDL_GetTicks();
    }
    return true;
}
