/* SPDX-License-Identifier: GPL-3.0-only */
#include "app/loop.h"
#include "app/render.h"
#include "app/screen_events.h"
#include "app/wifi_power.h"
#include "platform/input.h"
#include "platform/menu_button.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void reset(MainUIApp *ui)
{
    memset(ui, 0, sizeof *ui);
    ui->running = true;
    ui->home = true;
    ui->confirmation = -1;
    ui->config.rows = 6;
    ui->home_view = (MainUIViewport){5, 1, 0, 3};
    ui->view = (MainUIViewport){3, 1, 0, 2};
}

static bool key_event(MainUIApp *ui, Uint8 type, SDLKey key, Uint16 unicode)
{
    SDL_Event event = {0};
    event.type = type;
    event.key.keysym.sym = key;
    event.key.keysym.unicode = unicode;
    return mainui_dispatch_event(ui, &event);
}

/* Select and Start act when released. */
static bool tap(MainUIApp *ui, SDLKey key)
{
    return key_event(ui, SDL_KEYDOWN, key, 0) && key_event(ui, SDL_KEYUP, key, 0);
}

static void home_and_popups(MainUIApp *ui)
{
    reset(ui);
    assert(tap(ui, SDLK_ESCAPE));
    assert(ui->running && ui->home && ui->home_view.selected == 1);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LCTRL, 0));
    assert(ui->running && ui->home);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(ui->home_view.selected == 2);

    /* SELECT closes an existing popup. It must not reopen the home popup. */
    const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
    mainui_context_rows(&ui->home_context, actions, 1);
    ui->context = ui->home_context;
    ui->context_open = true;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RCTRL, 0));
    assert(ui->context_open); /* not before the release */
    assert(key_event(ui, SDL_KEYUP, SDLK_RCTRL, 0));
    assert(!ui->context_open && ui->confirmation == -1);
    assert(ui->home_view.selected == 2 && ui->running);
    /* A release after focus was lost is no press: SDL may have lost
     * either event. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RCTRL, 0));
    SDL_Event lost = {0};
    lost.type = SDL_ACTIVEEVENT;
    lost.active.state = SDL_APPINPUTFOCUS;
    assert(mainui_dispatch_event(ui, &lost));
    assert(key_event(ui, SDL_KEYUP, SDLK_RCTRL, 0));
    assert(!ui->context_open);
    assert(tap(ui, SDLK_RCTRL));
    assert(ui->context_open);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(!ui->context_open && ui->confirmation == CONTEXT_SHUTDOWN);
    assert(!ui->launch_pending);
    assert(tap(ui, SDLK_ESCAPE));
    assert(ui->confirmation == -1 && ui->home && ui->running);

    /* Messages consume input before home/list navigation. */
    strcpy(ui->message_title, "Message");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(ui->home_view.selected == 2 && *ui->message_title);
    assert(tap(ui, SDLK_ESCAPE));
    assert(!*ui->message_title && ui->running);
    /* B acts once per press: held, its repeats close nothing more. */
    strcpy(ui->message_title, "Message");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_ESCAPE, 0) && !*ui->message_title);
    strcpy(ui->message_title, "Message");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_ESCAPE, 0) && *ui->message_title);
    assert(key_event(ui, SDL_KEYUP, SDLK_ESCAPE, 0) && *ui->message_title);
    assert(tap(ui, SDLK_ESCAPE) && !*ui->message_title && ui->running);
}

static void start_is_consumed(MainUIApp *ui)
{
    /* START is silent when no reload/submission action is available. Check
     * each modal route so it cannot leak into the underlying home/list. */
    for (int screen = 0; screen < 6; ++screen) {
        reset(ui);
        switch (screen) {
        case 1:
            ui->settings_open = true;
            break;
        case 2:
            ui->language_open = true;
            break;
        case 3:
            ui->context_open = true;
            break;
        case 4:
            strcpy(ui->message_title, "Message");
            break;
        case 5:
            ui->home = false;
            break;
        default:
            break;
        }
        assert(tap(ui, SDLK_F2));
        assert(ui->running && !ui->launch_pending && !ui->catalog_job.thread);
        assert(ui->home_view.selected == 1 && ui->view.selected == 1);
        assert(ui->context_open == (screen == 3));
        assert(ui->settings_open == (screen == 1));
        assert(ui->language_open == (screen == 2));
        assert((bool)*ui->message_title == (screen == 4));
    }
}

static void keyboard_priority(MainUIApp *ui)
{
    reset(ui);
    ui->settings_open = ui->settings_page.open = true;
    ui->settings_keyboard = 1;
    ui->name_input.open = true;
    /* Host SELECT alias remains printable text while the keyboard is open. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_s, 's'));
    assert(!strcmp(ui->name_input.text, "s") && !ui->context_open);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
    assert(!ui->name_input.open && !ui->settings_keyboard);
    assert(!strcmp(ui->settings_page.ssid, "s"));
    assert(ui->settings_open && ui->settings_page.open);
    assert(key_event(ui, SDL_KEYUP, SDLK_F2, 0));

    /* The keyboard owns Select's release, including a keymon chord. A
     * selected control does not toggle on SDL repeat. */
    ui->settings_keyboard = 1;
    mainui_name_input_open(&ui->name_input, &ui->theme, 151, "ABC");
    assert(tap(ui, SDLK_PAGEDOWN) && !ui->name_input.all_selected);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RCTRL, 0));
    assert(tap(ui, SDLK_HOME));
    assert(key_event(ui, SDL_KEYUP, SDLK_RCTRL, 0));
    assert(!ui->name_input.all_selected && !ui->name_input.shift);
    assert(tap(ui, SDLK_RCTRL) && ui->name_input.all_selected);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_HOME, 0));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_HOME, 0));
    assert(ui->name_input.shift == 1);
    assert(key_event(ui, SDL_KEYUP, SDLK_HOME, 0));
    assert(tap(ui, SDLK_RETURN) && !strcmp(ui->name_input.text, "!"));
    ui->name_input.selected = 48; /* OK, not a launch on the screen beneath */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(!ui->name_input.open && ui->return_latched);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(ui->return_latched && !ui->name_input.open);
    assert(key_event(ui, SDL_KEYUP, SDLK_RETURN, 0));
    assert(!ui->return_latched && !ui->context_open);

    ui->settings_keyboard = 2;
    ui->name_input.open = true;
    ui->settings_page.connect_after_password = true;
    strcpy(ui->name_input.text, "short");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
    assert(ui->name_input.open && ui->settings_keyboard == 2 && *ui->name_input.error);
    assert(!*ui->settings_page.password && !ui->device_job.thread);
    /* Nor an empty one, for a network the scan found protected. */
    ui->name_input.text[0] = ui->name_input.error[0] = 0;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
    assert(ui->name_input.open && ui->settings_keyboard == 2 && *ui->name_input.error);
    assert(!*ui->settings_page.password && !ui->device_job.thread);
    assert(tap(ui, SDLK_ESCAPE));
    assert(!ui->name_input.open && !ui->settings_keyboard);
    assert(!ui->settings_page.connect_after_password && ui->settings_page.open);

    /* While another connection runs, a submitted password is not accepted:
     * the keyboard stays open with it and says why (F5). */
    ui->device_enabled = true;
    ui->settings_page.wifi = 1;
    ui->settings_keyboard = 2;
    ui->name_input.open = true;
    ui->settings_page.connect_after_password = true;
    strcpy(ui->name_input.text, "password123");
    ui->device_job.thread = (SDL_Thread *)ui;
    ui->device_job.operation = 3;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
    assert(ui->name_input.open && ui->settings_keyboard == 2);
    assert(ui->settings_page.connect_after_password &&
           strstr(ui->name_input.error, "Connection in progress"));
    assert(!strcmp(ui->name_input.text, "password123") && !ui->device_job.queued_operation);
    ui->device_job.thread = NULL;
    ui->device_job.operation = 0;
    ui->device_enabled = false;
    assert(tap(ui, SDLK_ESCAPE));
    assert(!ui->name_input.open && !ui->settings_keyboard);
}

/* On the device keymon answers a Select release with a Menu press, which
 * is ignored, except after Select with L2 or R2 where that is its
 * brightness combo (not the Plus or Flip, and not with .altBrightness; an
 * unknown model counts as a Mini, as in keymon): there it sends none, and a
 * real Menu soon after must open the menu. */
static void select_menu_after_combo(MainUIApp *ui)
{
    char config[] = "/tmp/mainui-alt-brightness-XXXXXX", flag[64];
    assert(mkdtemp(config));
    snprintf(flag, sizeof flag, "%s/.altBrightness", config);
    const int models[] = {283, 0, 354, 285};
    for (int alt = 0; alt < 2; ++alt) {
        if (alt) {
            FILE *file = fopen(flag, "w");
            assert(file && !fclose(file));
        }
        for (int model = 0; model < 4; ++model) {
            /* Select alone, with R2, with Start and R2, with L2. */
            for (int combo = 0; combo < 4; ++combo) {
                reset(ui);
                ui->real_device = true;
                ui->device_status.model.id = models[model];
                snprintf(ui->default_config, sizeof ui->default_config, "%s", config);
                SDLKey shoulder = combo == 3 ? SDLK_HOME : SDLK_END;
                assert(key_event(ui, SDL_KEYDOWN, SDLK_RCTRL, 0));
                if (combo == 2) { /* Start makes R2 keymon's volume */
                    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
                }
                if (combo) {
                    assert(key_event(ui, SDL_KEYDOWN, shoulder, 0));
                    assert(key_event(ui, SDL_KEYUP, shoulder, 0));
                }
                if (combo == 2) {
                    assert(key_event(ui, SDL_KEYUP, SDLK_F2, 0));
                }
                assert(key_event(ui, SDL_KEYUP, SDLK_RCTRL, 0));
                bool brightness = model < 2 && !alt && (combo == 1 || combo == 3);
                assert(ui->select_menu_pending == !brightness);
                assert(!ui->select_brightness);
            }
        }
    }
    assert(!unlink(flag) && !rmdir(config));
}

/* Holding A after it opened a confirmation never confirms: only a release
 * and a new press do, once. Focus loss cancels it (interaction review F1). */
static void held_confirmation(MainUIApp *ui)
{
    reset(ui);
    const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
    mainui_context_rows(&ui->home_context, actions, 1);
    ui->context = ui->home_context;
    ui->context_open = true;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(ui->confirmation == CONTEXT_SHUTDOWN);
    for (int repeat = 0; repeat < 3; repeat++) {
        assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
        assert(ui->confirmation == CONTEXT_SHUTDOWN && !*ui->message_title);
    }
    assert(key_event(ui, SDL_KEYUP, SDLK_RETURN, 0));
    assert(ui->confirmation == CONTEXT_SHUTDOWN && !ui->launch_pending);
    /* The new press confirms: without the runtime, shutdown reports why. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(ui->confirmation == -1 && *ui->message_title);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0)); /* its repeat */
    assert(*ui->message_title);
    assert(key_event(ui, SDL_KEYUP, SDLK_RETURN, 0));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(!*ui->message_title);
    assert(key_event(ui, SDL_KEYUP, SDLK_RETURN, 0));

    ui->context = ui->home_context;
    ui->context_open = true;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(ui->confirmation == CONTEXT_SHUTDOWN);
    SDL_Event event = {0};
    event.type = SDL_ACTIVEEVENT;
    event.active.state = SDL_APPINPUTFOCUS;
    assert(mainui_dispatch_event(ui, &event));
    assert(ui->confirmation == -1 && !ui->return_latched);
}

/* A message drawn over Details takes the keys first: A or Back dismisses
 * it, nothing reaches Details, and A held on goes no further (F3). */
static void message_over_details(MainUIApp *ui)
{
    reset(ui);
    ui->home = false;
    ui->details.open = true;
    ui->handoff_dir = "/nonexistent/mainui-handoff";
    strcpy(ui->message_title, "Catalog unavailable");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_DOWN, 0));
    assert(*ui->message_title && ui->details.open && ui->view.selected == 1);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(!*ui->message_title && ui->details.open && !ui->launch_pending);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0)); /* held: no launch */
    assert(!*ui->message_title && ui->details.open && !ui->launch_pending);
    assert(key_event(ui, SDL_KEYUP, SDLK_RETURN, 0));
    strcpy(ui->message_title, "Catalog unavailable");
    assert(tap(ui, SDLK_ESCAPE));
    assert(!*ui->message_title && ui->details.open);
    ui->details.open = false;
    ui->handoff_dir = NULL;
}

static void releases_and_focus(MainUIApp *ui)
{
    reset(ui);
    ui->search.release_pending = true;
    ui->held[SDLK_RETURN] = true;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0));
    assert(ui->search.release_pending && ui->home_view.selected == 1);
    assert(key_event(ui, SDL_KEYUP, SDLK_SPACE, 0));
    assert(!ui->search.release_pending && !ui->held[SDLK_RETURN]);

    ui->held[SDLK_HOME] = true;
    ui->letter_jump.active = true;
    SDL_Event event = {0};
    event.type = SDL_ACTIVEEVENT;
    event.active.state = SDL_APPINPUTFOCUS;
    assert(mainui_dispatch_event(ui, &event));
    assert(!ui->held[SDLK_HOME] && !ui->letter_jump.active);
    event.active.gain = 1;
    assert(mainui_dispatch_event(ui, &event));
    event.type = SDL_QUIT;
    assert(mainui_dispatch_event(ui, &event));
    assert(!ui->running);
}

static void put_runtime(const char *runtime, const char *name, const char *text)
{
    char path[128];
    snprintf(path, sizeof path, "%s/%s", runtime, name);
    FILE *file = fopen(path, "w");
    assert(file && fputs(text, file) >= 0 && !fclose(file));
}

/* Polls until no device job runs, or 2 s pass. */
static void settle(MainUIApp *ui)
{
    for (int i = 0; i < 200 && ui->device_job.thread; ++i) {
        assert(mainui_poll_jobs(ui));
        SDL_Delay(10);
    }
    assert(!ui->device_job.thread);
}

/* No scan runs or is queued. */
static bool no_scan(const MainUIApp *ui)
{
    return !ui->device_job.thread ||
           (ui->device_job.operation != 4 && ui->device_job.queued_operation != 4);
}

/* The Wi-Fi page says "Connect..." from the password's A until the
 * network is joined ("Connected") or not joined in time (stock's notice),
 * whatever clears the message meanwhile. No scan starts while the keyboard
 * is open or the connection is under way; choosing the network again while
 * it is awaited asks for its password. */
static void wifi_connecting(MainUIApp *ui)
{
    char runtime[] = "/tmp/mainui-wifi-XXXXXX";
    assert(mkdtemp(runtime));
    put_runtime(runtime, "deviceModel", "354\n");
    reset(ui);
    assert(mainui_device_adapter_open(&ui->device_adapter, DEVICE_SIMULATED, runtime));
    /* A device: status refreshes run, which tell the network was joined. */
    ui->device_enabled = ui->real_device = ui->home = ui->settings_open = true;
    ui->sd = runtime;
    mainui_settings_page_open(&ui->settings_page, SET_WIFI, NULL, runtime);
    ui->settings_page.wifi = 1;
    ui->settings_page.managed_device = true;
    ui->next_device_check = SDL_GetTicks() + 60000;
    /* The keyboard open: no scan, though one is due. */
    ui->settings_keyboard = 2;
    ui->name_input.open = true;
    ui->settings_page.connect_after_password = true;
    strcpy(ui->settings_page.ssid, "Home");
    strcpy(ui->name_input.text, "password123");
    ui->next_wifi_scan = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && no_scan(ui));
    settle(ui);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0));
    assert(!ui->name_input.open && ui->device_job.thread && ui->device_job.operation == 3);
    assert(ui->wifi_connecting && !strcmp(ui->settings_page.message, "Connect..."));
    settle(ui);
    /* Connected to the network, now awaiting it: still connecting, and no
     * scan though one is due. A cleared message comes back. */
    assert(ui->wifi_join_watch && ui->wifi_connecting);
    assert(!strcmp(ui->settings_page.message, "Connect..."));
    ui->settings_page.message[0] = 0;
    ui->next_wifi_scan = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && no_scan(ui));
    assert(!strcmp(ui->settings_page.message, "Connect..."));
    settle(ui);
    /* Choosing it again now asks for its password; B goes back. */
    assert(!strcmp(ui->settings_page.retry_ssid, "Home"));
    MainUISettingsPage *page = &ui->settings_page;
    strcpy(page->networks[0], "Home");
    strcpy(page->networks[1], "Work");
    page->network_secure[0] = page->network_secure[1] = true;
    page->network_saved[0] = page->network_saved[1] = true;
    page->network_count = 2;
    page->selected = 1;
    assert(mainui_screen_settings_page_key(ui, SDLK_RETURN));
    assert(ui->name_input.open && ui->settings_keyboard == 2 && no_scan(ui));
    assert(tap(ui, SDLK_ESCAPE) && !ui->name_input.open);
    /* Joined: stock's Connected, and scans go on. */
    put_runtime(runtime, "wifi-status.txt", "wpa_state=COMPLETED\nssid=Home\n");
    ui->next_device_check = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && ui->device_job.thread && !ui->device_job.operation);
    settle(ui);
    ui->next_device_check = SDL_GetTicks() + 60000;
    assert(mainui_poll_jobs(ui));
    assert(!ui->wifi_connecting && !ui->wifi_join_watch && !*ui->settings_page.retry_ssid);
    assert(!strcmp(ui->settings_page.message, "Connected") && ui->settings_page.message_held);
    ui->next_wifi_scan = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && !no_scan(ui));
    settle(ui);
    /* A saved network that cannot be selected: stock's notice at once. */
    put_runtime(runtime, "wifi-status.txt", "wpa_state=SCANNING\n");
    page->selected = 2;
    settle(ui);
    assert(mainui_screen_settings_page_key(ui, SDLK_RETURN));
    assert(ui->device_job.thread && ui->device_job.operation == 7 && ui->wifi_connecting);
    assert(!strcmp(page->message, "Connect..."));
    settle(ui);
    assert(!ui->wifi_connecting && !ui->wifi_join_watch);
    assert(strstr(page->message, "Check your password") && page->message_held);
    /* A network not joined in time: stock's notice, and scans go on. The
     * simulated device takes one request at a time. */
    char request[128];
    snprintf(request, sizeof request, "%s/mainui-wifi-request.sh", runtime);
    unlink(request);
    ui->settings_keyboard = 2;
    ui->name_input.open = true;
    page->connect_after_password = true;
    strcpy(page->ssid, "Work");
    strcpy(ui->name_input.text, "password456");
    assert(key_event(ui, SDL_KEYDOWN, SDLK_F2, 0) && ui->wifi_connecting);
    assert(!strcmp(page->message, "Connect..."));
    settle(ui);
    assert(ui->wifi_join_watch && ui->wifi_connecting);
    ui->wifi_join_until = SDL_GetTicks() - 1;
    assert(mainui_poll_jobs(ui));
    assert(!ui->wifi_connecting && ui->wifi_join_failed);
    assert(strstr(page->message, "Check your password") && !strcmp(page->retry_ssid, "Work"));
    settle(ui);
    ui->next_wifi_scan = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && !no_scan(ui));
    settle(ui);
    mainui_device_job_close(&ui->device_job);
    char path[128];
    const char *files[] = {"deviceModel", "wifi-status.txt", "mainui-wifi-request.sh"};
    for (unsigned i = 0; i < sizeof files / sizeof *files; ++i) {
        snprintf(path, sizeof path, "%s/%s", runtime, files[i]);
        unlink(path);
    }
    rmdir(runtime);
    reset(ui);
}

static bool status_is(const MainUIApp *ui, const char *expected)
{
    char text[64];
    mainui_wifi_status_text(ui, text);
    if (strcmp(text, expected)) {
        fprintf(stderr, "Wi-Fi status \"%s\", not \"%s\"\n", text, expected);
    }
    return !strcmp(text, expected);
}

static int saved_wifi(const char *sd)
{
    cJSON *system = mainui_system_read(sd);
    int wifi = mainui_system_wifi(system);
    cJSON_Delete(system);
    return wifi;
}

static bool press(MainUIApp *ui, SDLKey key)
{
    return key_event(ui, SDL_KEYDOWN, key, 0) && key_event(ui, SDL_KEYUP, key, 0);
}

/* Settings' Wi-Fi row and the Wi-Fi page's switch: Left off, Right on, each
 * saved before the change starts, once per press, the latest one made last.
 * The row says ON... or OFF... meanwhile, then what the status says; a
 * failure says so where Wi-Fi is shown, and the same can be asked again. */
static void wifi_switch(MainUIApp *ui)
{
    char runtime[] = "/tmp/mainui-wifi-XXXXXX";
    assert(mkdtemp(runtime));
    put_runtime(runtime, "deviceModel", "354\n");
    put_runtime(runtime, "wifi-status.txt", "wpa_state=DISCONNECTED\n");
    put_runtime(runtime, "system.json", "{\"wifi\":0}\n");
    reset(ui);
    assert(mainui_device_adapter_open(&ui->device_adapter, DEVICE_SIMULATED, runtime));
    ui->device_enabled = ui->real_device = ui->home = ui->settings_open = true;
    ui->sd = runtime;
    ui->next_device_check = SDL_GetTicks() + 60000;
    ui->device_status.wifi = -1;
    ui->settings.count = 1;
    ui->settings.rows[0] = SET_WIFI;
    ui->settings.values[SET_WIFI] = 0;
    assert(status_is(ui, "OFF"));
    /* Off already: Left asks nothing. */
    assert(press(ui, SDLK_LEFT) && !ui->device_job.thread && saved_wifi(runtime) == 0);
    /* Right: saved, then turned on; a held Right's repeats ask nothing more. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(ui->settings.values[SET_WIFI] == 1 && saved_wifi(runtime) == 1);
    assert(mainui_wifi_power_pending(ui) == 5 && status_is(ui, "ON..."));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0) && !ui->device_job.queued_operation);
    assert(key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0));
    /* Left and Right again meanwhile: each waits its turn, the latest last. */
    assert(press(ui, SDLK_LEFT) && ui->device_job.queued_operation == 6);
    assert(saved_wifi(runtime) == 0 && status_is(ui, "OFF..."));
    assert(press(ui, SDLK_RIGHT) && ui->device_job.queued_operation == 5);
    assert(saved_wifi(runtime) == 1 && status_is(ui, "ON..."));
    settle(ui);
    /* On: ON until a status read after it, then the address. */
    assert(!ui->wifi_power_failed && ui->wifi_status_stale && status_is(ui, "ON"));
    put_runtime(runtime, "wifi-status.txt",
                "wpa_state=COMPLETED\nssid=Home\nip_address=10.0.0.2\n");
    ui->next_device_check = SDL_GetTicks();
    assert(mainui_poll_jobs(ui));
    settle(ui);
    ui->next_device_check = SDL_GetTicks() + 60000;
    assert(mainui_poll_jobs(ui) && !ui->wifi_status_stale && status_is(ui, "10.0.0.2"));
    /* An address of only spaces is none: Connected. Spaces around one go. */
    const char *addresses[][2] = {{"   \r", "Connected"},
                                  {"", "Connected"},
                                  {" 10.0.0.4 ", "10.0.0.4"},
                                  {"10.0.0.2", "10.0.0.2"}};
    for (unsigned i = 0; i < sizeof addresses / sizeof *addresses; ++i) {
        char reply[128];
        snprintf(reply, sizeof reply, "wpa_state=COMPLETED\nssid=Home\nip_address=%s\n",
                 addresses[i][0]);
        put_runtime(runtime, "wifi-status.txt", reply);
        ui->next_device_check = SDL_GetTicks();
        assert(mainui_poll_jobs(ui));
        settle(ui);
        ui->next_device_check = SDL_GetTicks() + 60000;
        assert(mainui_poll_jobs(ui) && status_is(ui, addresses[i][1]));
    }
    /* Turning it off failed: Settings says so, the row shows the status as
     * it is, and Left asks again though off is saved. */
    ui->settings.values[SET_WIFI] = 0;
    mainui_wifi_power_done(ui, 6, false);
    assert(ui->wifi_power_failed && !strcmp(ui->message_title, "Wi-Fi"));
    assert(!strcmp(ui->message_body, "Could not turn Wi-Fi off.") && status_is(ui, "10.0.0.2"));
    ui->message_title[0] = ui->message_body[0] = 0;
    assert(press(ui, SDLK_LEFT) && mainui_wifi_power_pending(ui) == 6);
    settle(ui);
    assert(!ui->wifi_power_failed && status_is(ui, "OFF"));
    /* Not saved: nothing changes or starts, and Settings says so. */
    char missing[128];
    snprintf(missing, sizeof missing, "%s/no-such-card", runtime);
    ui->sd = missing;
    assert(press(ui, SDLK_RIGHT) && !ui->device_job.thread);
    assert(ui->settings.values[SET_WIFI] == 0);
    assert(!strcmp(ui->message_body, "Could not save system.json."));
    ui->message_title[0] = ui->message_body[0] = 0;
    ui->sd = runtime;
    /* The Wi-Fi page's switch asks the same way, and shows ON... or OFF.... */
    put_runtime(runtime, "system.json", "{\"wifi\":0}\n");
    ui->settings_page =
        (MainUISettingsPage){.open = true, .kind = SET_WIFI, .managed_device = true};
    assert(press(ui, SDLK_RIGHT) && ui->settings_page.wifi == 1 && saved_wifi(runtime) == 1);
    assert(ui->settings.values[SET_WIFI] == 1 && mainui_wifi_power_pending(ui) == 5);
    assert(!strcmp(ui->settings_page.message, "Scanning..."));
    assert(press(ui, SDLK_RETURN) && ui->settings_page.wifi == 0 && saved_wifi(runtime) == 0);
    assert(mainui_wifi_power_pending(ui) == 6);
    settle(ui);
    assert(!ui->wifi_power_failed && ui->settings_page.wifi == 0);
    /* A failure there: stock's notice for turning on, a reason for off. */
    mainui_wifi_power_done(ui, 5, false);
    assert(strstr(ui->settings_page.message, "Check your password"));
    assert(ui->settings_page.message_held && !*ui->message_title);
    /* A failed Off shows the switch ON again, with its message; off stays
     * saved, and Left asks again. */
    ui->settings_page.wifi = 0;
    mainui_wifi_power_done(ui, 6, false);
    assert(!strcmp(ui->settings_page.message, "Could not turn Wi-Fi off."));
    assert(ui->settings_page.wifi == 1 && saved_wifi(runtime) == 0);
    /* A failure while Left is held: its repeats do not ask again, nor clear
     * the failure shown, nor does the release; a fresh Left asks again. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LEFT, 0) && mainui_wifi_power_pending(ui) == 6);
    settle(ui);
    mainui_wifi_power_done(ui, 6, false);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LEFT, 0) && !ui->device_job.thread);
    assert(!strcmp(ui->settings_page.message, "Could not turn Wi-Fi off.") &&
           ui->settings_page.message_held);
    assert(key_event(ui, SDL_KEYUP, SDLK_LEFT, 0));
    assert(!strcmp(ui->settings_page.message, "Could not turn Wi-Fi off.") &&
           ui->settings_page.message_held);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LEFT, 0) && mainui_wifi_power_pending(ui) == 6);
    settle(ui);
    mainui_wifi_power_done(ui, 6, false);
    assert(key_event(ui, SDL_KEYUP, SDLK_LEFT, 0));
    /* A failed On shows it OFF again. */
    ui->settings_page.wifi = 1;
    mainui_wifi_power_done(ui, 5, false);
    assert(ui->settings_page.wifi == 0);
    /* A local Off that fails: polls then read back MainUI's own save, and
     * the page keeps its switch ON and its message; no scan starts while off
     * is saved, though the switch shows ON; Left asks again. */
    mainui_device_job_close(&ui->device_job);
    ui->wifi_power_failed = false;
    put_runtime(runtime, "system.json", "{\"wifi\":1}\n");
    ui->settings.values[SET_WIFI] = 1;
    ui->settings_page =
        (MainUISettingsPage){.open = true, .kind = SET_WIFI, .managed_device = true, .wifi = true};
    assert(press(ui, SDLK_LEFT) && mainui_wifi_power_pending(ui) == 6 && saved_wifi(runtime) == 0);
    settle(ui);
    mainui_wifi_power_done(ui, 6, false);
    assert(ui->settings_page.wifi == 1 && ui->settings_page.message_held);
    for (int poll = 0; poll < 2; poll++) {
        ui->next_device_check = ui->next_wifi_scan = SDL_GetTicks();
        mainui_poll_jobs(ui);
        assert(!ui->device_job.thread || ui->device_job.operation != 4);
        settle(ui);
    }
    assert(ui->settings_page.wifi == 1 && ui->settings_page.message_held);
    assert(!strcmp(ui->settings_page.message, "Could not turn Wi-Fi off."));
    /* Left and opened again before a retry, the page still shows ON, though
     * system.json says off. */
    ui->settings_page.open = false;
    ui->settings.selected = 0;
    assert(press(ui, SDLK_RETURN) && ui->settings_page.open && ui->settings_page.kind == SET_WIFI);
    assert(ui->settings_page.wifi == 1 && saved_wifi(runtime) == 0);
    assert(press(ui, SDLK_LEFT) && mainui_wifi_power_pending(ui) == 6);
    settle(ui);
    /* Off fails again; the page and Settings are left, another program saves
     * On, and Settings is loaded again before a poll. The failure is past:
     * the page opens ON, as saved, a due scan may start, and Left asks for Off
     * again. */
    mainui_wifi_power_done(ui, 6, false);
    ui->settings_page.open = false;
    ui->settings_open = false;
    put_runtime(runtime, "system.json", "{\"wifi\": 1, \"changed\": \"elsewhere\"}\n");
    mainui_stock_settings_load(&ui->settings, NULL, ui->sd, ui->device_status.model.id);
    ui->settings_open = true;
    assert(ui->settings.values[SET_WIFI] == 1);
    for (int row = 0; row < ui->settings.count; row++) {
        if (ui->settings.rows[row] == SET_WIFI) {
            ui->settings.selected = row;
        }
    }
    ui->next_device_check = SDL_GetTicks();
    ui->next_wifi_scan = SDL_GetTicks() + 60000;
    mainui_poll_jobs(ui);
    settle(ui);
    assert(press(ui, SDLK_RETURN) && ui->settings_page.open && ui->settings_page.kind == SET_WIFI);
    assert(ui->settings_page.wifi == 1 && saved_wifi(runtime) == 1);
    assert(press(ui, SDLK_LEFT) && mainui_wifi_power_pending(ui) == 6 && saved_wifi(runtime) == 0);
    settle(ui);
    ui->settings.count = 1;
    ui->settings.rows[0] = SET_WIFI;
    ui->settings.selected = 0;
    /* Another program turns Wi-Fi off while the page is open and on: the
     * page shows it off, forgets its networks and scans no more, and Left
     * there asks nothing. */
    ui->wifi_power_failed = false;
    mainui_device_job_close(&ui->device_job);
    ui->settings_page = (MainUISettingsPage){.open = true,
                                             .kind = SET_WIFI,
                                             .managed_device = true,
                                             .wifi = true,
                                             .network_count = 2,
                                             .selected = 2};
    ui->settings.values[SET_WIFI] = 1;
    put_runtime(runtime, "system.json", "{\"wifi\": 0, \"changed\": \"elsewhere\"}\n");
    ui->next_device_check = SDL_GetTicks();
    /* The scan and the status poll are both due: no scan starts, which on
     * the device would turn Wi-Fi on again. */
    ui->next_wifi_scan = SDL_GetTicks();
    mainui_poll_jobs(ui);
    assert(!ui->device_job.thread || ui->device_job.operation != 4);
    settle(ui);
    assert(ui->settings.values[SET_WIFI] == 0 && !ui->settings_page.wifi);
    assert(!ui->settings_page.network_count && !ui->settings_page.selected);
    ui->next_wifi_scan = SDL_GetTicks();
    ui->next_device_check = SDL_GetTicks() + 60000;
    mainui_poll_jobs(ui);
    assert(!ui->device_job.thread);
    assert(press(ui, SDLK_LEFT) && !ui->device_job.thread && saved_wifi(runtime) == 0);
    /* Turned on, Wi-Fi shows ON while it joins a network, not Disconnected,
     * for MAINUI_WIFI_JOIN_MS, then the status as read; once connected, its
     * address. */
    mainui_device_job_close(&ui->device_job);
    ui->wifi_power_failed = false;
    ui->settings.values[SET_WIFI] = 1;
    ui->device_status.wifi = 0;
    ui->device_status.address[0] = 0;
    mainui_wifi_power_done(ui, 5, true);
    ui->wifi_status_stale = false;
    assert(status_is(ui, "ON"));
    snprintf(ui->device_status.address, sizeof ui->device_status.address, "10.0.0.9");
    ui->device_status.wifi = 1;
    assert(status_is(ui, "10.0.0.9"));
    /* Once a status read has shown it connected, a disconnect read soon
     * after shows at once, within the 15 s. */
    put_runtime(runtime, "system.json", "{\"wifi\": 1}\n");
    put_runtime(runtime, "wifi-status.txt",
                "wpa_state=COMPLETED\nssid=Home\nip_address=10.0.0.3\n");
    ui->next_wifi_scan = SDL_GetTicks() + 60000;
    ui->next_device_check = SDL_GetTicks();
    mainui_poll_jobs(ui);
    settle(ui);
    ui->next_device_check = SDL_GetTicks() + 60000;
    mainui_poll_jobs(ui);
    assert(status_is(ui, "10.0.0.3"));
    put_runtime(runtime, "wifi-status.txt", "wpa_state=DISCONNECTED\n");
    ui->next_device_check = SDL_GetTicks();
    mainui_poll_jobs(ui);
    settle(ui);
    ui->next_device_check = SDL_GetTicks() + 60000;
    mainui_poll_jobs(ui);
    assert((Sint32)(ui->wifi_join_by - SDL_GetTicks()) > 0 && status_is(ui, "Disconnected"));
    /* Never connected, it shows Disconnected once the 15 s are past. */
    mainui_wifi_power_done(ui, 5, true);
    ui->wifi_status_stale = false;
    ui->device_status.wifi = 0;
    ui->device_status.address[0] = 0;
    assert(status_is(ui, "ON"));
    ui->wifi_join_by = SDL_GetTicks() - 1;
    assert(status_is(ui, "Disconnected"));
    mainui_wifi_power_done(ui, 6, true);
    ui->wifi_status_stale = false;
    ui->settings.values[SET_WIFI] = 0;
    assert(status_is(ui, "OFF"));
    /* Nothing saved and no status: unknown. */
    ui->wifi_power_failed = false;
    ui->settings.values[SET_WIFI] = -1;
    ui->device_status.wifi = -1;
    assert(status_is(ui, "unknown"));
    mainui_device_job_close(&ui->device_job);
    const char *files[] = {"deviceModel", "wifi-status.txt", "system.json",
                           "mainui-wifi-request.sh", "settings_changed"};
    for (unsigned i = 0; i < sizeof files / sizeof *files; ++i) {
        char path[128];
        snprintf(path, sizeof path, "%s/%s", runtime, files[i]);
        unlink(path);
    }
    assert(!rmdir(runtime));
    reset(ui);
}

/* Sleep forgets Y, Select and Start held before it: a release after waking
 * acts as nothing, as after focus loss. */
static void releases_after_sleep(MainUIApp *ui)
{
    char runtime[] = "/tmp/mainui-sleep-XXXXXX", file[64];
    assert(mkdtemp(runtime));
    snprintf(file, sizeof file, "%s/sleeping", runtime);
    FILE *sleeping = fopen(file, "w");
    assert(sleeping && fputs("1\n", sleeping) >= 0 && !fclose(sleeping));
    reset(ui);
    const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
    mainui_context_rows(&ui->home_context, actions, 1);
    assert(mainui_device_adapter_open(&ui->device_adapter, DEVICE_SIMULATED, runtime));
    ui->device_enabled = true;
    /* Select armed by its press; Y and Start set directly, as pressing them
     * with Select held would be a keymon combo that clears Select. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RCTRL, 0));
    ui->y_armed = ui->start_armed = ui->select_brightness = true;
    assert(ui->select_armed && ui->y_armed && ui->start_armed);
    /* SDL_GetTicks() is not guaranteed to start at zero before SDL_Init. */
    ui->next_device_check = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && ui->device_status.sleeping == 1);
    assert(!ui->y_armed && !ui->select_armed && !ui->start_armed && !ui->select_brightness);
    /* Wake, then release. */
    sleeping = fopen(file, "w");
    assert(sleeping && fputs("0\n", sleeping) >= 0 && !fclose(sleeping));
    ui->next_device_check = SDL_GetTicks();
    assert(mainui_poll_jobs(ui) && ui->device_status.sleeping == 0);
    assert(key_event(ui, SDL_KEYUP, SDLK_RCTRL, 0));
    assert(!ui->context_open && ui->running);
    unlink(file);
    rmdir(runtime);
}

static void wake_intervals(MainUIApp *ui)
{
    reset(ui);
    assert(mainui_wait_interval(ui, 1000) == 5000);
    ui->device_enabled = true;
    assert(mainui_wait_interval(ui, 1000) == 500);
    /* Worker handles are only inspected for presence by these functions. */
    ui->device_job.thread = (SDL_Thread *)ui;
    ui->preview.thread = (SDL_Thread *)ui;
    ui->preview.pending = true;
    mainui_prepare_frame(ui);
    assert(!ui->animate);
    assert(mainui_wait_interval(ui, 1000) == 500);
    ui->catalog_job.thread = (SDL_Thread *)ui;
    ui->catalog_job.started_at = 900;
    mainui_prepare_frame(ui);
    assert(!ui->animate);
    assert(mainui_wait_interval(ui, 1000) == 400);
    assert(mainui_wait_interval(ui, 1399) == 1);
    assert(mainui_wait_interval(ui, 1400) == 500);
    ui->device_enabled = false;
    assert(mainui_wait_interval(ui, 1400) == 5000);
    /* mainui_prepare_frame() stamped the selection with SDL_GetTicks(), which
     * before SDL_Init can be any value; pin it for the checks below. */
    ui->selected_at = 1000;
    ui->animate = true;
    assert(mainui_wait_interval(ui, 1400) == MAINUI_MARQUEE_FRAME_MS);
    /* A long title in its scroll delay keeps maintenance ticks, capped to wake
     * when it starts moving; 30 s is a valid delay (review of v7). */
    ui->device_enabled = true;
    ui->selected_at = 1000;
    ui->config.scroll_delay = 30000;
    assert(!mainui_marquee_moving(ui, 1400) && mainui_wait_interval(ui, 1400) == 500);
    assert(mainui_wait_interval(ui, 30800) == 200);
    assert(!mainui_marquee_moving(ui, 30959) && mainui_marquee_moving(ui, 30960));
    assert(mainui_wait_interval(ui, 30960) == MAINUI_MARQUEE_FRAME_MS);
    assert(mainui_wait_interval(ui, 90000) == MAINUI_MARQUEE_FRAME_MS);
    ui->device_enabled = false;
    ui->config.scroll_delay = 0;
    assert(mainui_wait_interval(ui, 1400) == MAINUI_MARQUEE_FRAME_MS);
    ui->letter_jump.active = true;
    assert(!mainui_marquee_moving(ui, 1400));
    assert(mainui_wait_interval(ui, 1400) == 17);
    ui->letter_jump.active = ui->animate = false;
    ui->catalog_job.started_at = (Uint32)-100;
    assert(mainui_wait_interval(ui, 100) == 300);
    reset(ui);
    /* A deferred carousel frame wakes at the next 40ms deadline, even
     * without another key press. Pending redraws are never skipped as idle. */
    ui->last_screen_present_at = 1000;
    ui->carousel_frame_pending = true;
    assert(mainui_wait_interval(ui, 1010) == 30);
    assert(mainui_wait_interval(ui, 1039) == 1);
    assert(mainui_wait_interval(ui, 1040) == 1);
    assert(!mainui_frame_current(ui, 1040));
    ui->carousel_frame_pending = false;
    reset(ui);
}

/* SDL_GetTicks() wraps after 49.7 days. Deadlines and intervals that cross
 * the wrap must behave as they do anywhere else. */
static void tick_wraparound(MainUIApp *ui)
{
    const Uint32 before = 0xFFFFF000u; /* 4096 ms before the wrap */
    reset(ui);
    ui->device_enabled = true;
    ui->animate = true;
    ui->selected_at = before;
    ui->config.scroll_delay = 30000;
    assert(!mainui_marquee_moving(ui, before + 1000));
    assert(mainui_wait_interval(ui, before + 1000) == 500);
    assert(mainui_wait_interval(ui, before + 29800) == 200);
    assert(!mainui_marquee_moving(ui, before + 29959));
    assert(mainui_marquee_moving(ui, before + 29960));
    assert(mainui_wait_interval(ui, before + 29960) == MAINUI_MARQUEE_FRAME_MS);
    ui->animate = false;
    ui->catalog_job.thread = (SDL_Thread *)ui;
    ui->catalog_job.started_at = (Uint32)-50;
    assert(mainui_wait_interval(ui, 50) == 400);
    ui->catalog_job.thread = NULL;

    ui->device_enabled = false;
    ui->idle_tick = true;
    ui->active_at = (Uint32)-2000;
    ui->presented_at = (Uint32)-100;
    assert(mainui_frame_current(ui, 100));
    assert(!mainui_frame_current(ui, (Uint32)-100 + 5000));
    ui->active_at = (Uint32)-500;
    assert(!mainui_frame_current(ui, 100));

    reset(ui);
}

/* Idle ticks skip the repaint only when the presented frame is still exact (#9). */
static void idle_frame(MainUIApp *ui)
{
    reset(ui);
    ui->idle_tick = true;
    ui->active_at = 1000;
    ui->presented_at = 2000;
    ui->theme.battery_percent = ui->presented_battery = 80;
    assert(mainui_frame_current(ui, 2500));
    /* The settle period and the periodic repaint bound what is skipped. */
    ui->active_at = 2000;
    assert(!mainui_frame_current(ui, 2500));
    ui->active_at = 1000;
    assert(!mainui_frame_current(ui, 7000));
    /* Every other wake, and anything live on screen, repaints. */
    ui->idle_tick = false;
    assert(!mainui_frame_current(ui, 2500));
    ui->idle_tick = true;
    ui->presented_animating = true;
    assert(!mainui_frame_current(ui, 2500));
    ui->presented_animating = false;
    ui->preview.pending = true;
    assert(!mainui_frame_current(ui, 2500));
    ui->preview.pending = false;
    ui->catalog_job.thread = (SDL_Thread *)ui;
    assert(!mainui_frame_current(ui, 2500));
    ui->catalog_job.thread = NULL;
    /* The periodic status refresh changes only the header; other Wi-Fi work repaints. */
    ui->device_job.thread = (SDL_Thread *)ui;
    ui->device_job.operation = 0;
    assert(mainui_frame_current(ui, 2500));
    ui->device_job.queued_operation = 5;
    assert(!mainui_frame_current(ui, 2500));
    ui->device_job.queued_operation = 0;
    ui->device_job.operation = 4;
    assert(!mainui_frame_current(ui, 2500));
    ui->device_job.thread = NULL;
    ui->device_job.operation = 0;
    ui->settings_page.open = true;
    assert(!mainui_frame_current(ui, 2500));
    ui->settings_page.open = false;
    ui->confirmation = 0;
    assert(!mainui_frame_current(ui, 2500));
    ui->confirmation = -1;
    /* Header status changes repaint. */
    ui->theme.battery_percent = 79;
    assert(!mainui_frame_current(ui, 2500));
    ui->theme.battery_percent = 80;
    ui->theme.wifi_online = true;
    assert(!mainui_frame_current(ui, 2500));
    ui->theme.wifi_online = false;
    snprintf(ui->theme.wifi_address, sizeof ui->theme.wifi_address, "10.0.0.2");
    assert(!mainui_frame_current(ui, 2500));
    ui->theme.wifi_address[0] = 0;
    assert(mainui_frame_current(ui, 2500));
    /* A scrolling title keeps row-only frames for 30 s; idle repaints every 5 s. */
    ui->home = false;
    ui->catalog = (MainUICatalog *)calloc(1, sizeof *ui->catalog);
    assert(ui->catalog);
    ui->catalog->depth = 1;
    ui->config.row_height = 60;
    ui->view = (MainUIViewport){3, 1, 0, 2};
    ui->presented_animating = true;
    assert(mainui_frame_marquee_only(ui, 2500) && mainui_frame_marquee_only(ui, 20000));
    assert(!mainui_frame_marquee_only(ui, 32000));
    /* Held, as asleep: a full frame, which stops the title. */
    ui->marquee_held = true;
    assert(!mainui_frame_marquee_only(ui, 2500));
    ui->marquee_held = false;
    /* A video frame then waits for the title's next paced frame. */
    assert(!mainui_frame_current(ui, 2500));
    ui->video_wake = ui->marquee_paced = true;
    assert(mainui_frame_current(ui, 2500));
    ui->marquee_paced = false;
    assert(!mainui_frame_current(ui, 2500));
    ui->marquee_paced = true;
    ui->presented_animating = false;
    ui->list_video.changed = true;
    assert(!mainui_frame_current(ui, 2500));
    ui->presented_animating = true;
    ui->video_wake = ui->marquee_paced = ui->list_video.changed = false;
    ui->idle_tick = false;
    assert(!mainui_frame_marquee_only(ui, 2500));
    free(ui->catalog);
    reset(ui);
}

static void selection_identity(MainUIApp *ui)
{
    reset(ui);
    ui->home = false;
    MainUICatalog *catalog = calloc(1, sizeof *catalog);
    assert(catalog);
    MainUIEntry entry = {.label = "Game", .path = "/Roms/Game.zip"};
    catalog->depth = 1;
    catalog->pages[1].entries = &entry;
    catalog->pages[1].count = catalog->pages[1].loaded = 1;
    ui->catalog = catalog;
    ui->view.selected = 0;
    mainui_prepare_frame(ui);
    ui->selected_at = (Uint32)-10000;
    mainui_prepare_frame(ui);
    assert(ui->selected_at == (Uint32)-10000);
    entry.path = "/Roms/Game.7z";
    mainui_prepare_frame(ui);
    assert(ui->selected_at != (Uint32)-10000);
    /* A confirmation or the context menu over the row is not another
     * selection: its clock is held, not restarted, and goes on after. */
    for (int over = 0; over < 2; over++) {
        char before[sizeof ui->selected_identity];
        strcpy(before, ui->selected_identity);
        /* 10 s ago by SDL's clock, which need not start at zero: a fixed
         * value can be after now once the ticks pass 2^31. */
        Uint32 start = SDL_GetTicks() - 10000;
        ui->selected_at = start;
        ui->confirmation = over ? -1 : CONTEXT_DELETE_ROM;
        ui->context_open = over;
        mainui_prepare_frame(ui);
        mainui_prepare_frame(ui);
        assert(ui->marquee_held && ui->selected_at == start);
        assert(!strcmp(before, ui->selected_identity));
        ui->confirmation = -1;
        ui->context_open = false;
        mainui_prepare_frame(ui);
        assert(!ui->marquee_held && !strcmp(before, ui->selected_identity));
        assert((Sint32)(ui->selected_at - start) >= 0);
    }
    /* The same row, 3 s into its scrolling, under its menu, then Info, then
     * Game Info: still 3 s into it after, as long as they were open. */
    ui->selected_at = SDL_GetTicks() - 3000;
    for (int step = 0; step < 4; step++) {
        ui->context_open = step == 0;
        ui->app_info.open = step == 1;
        ui->details.open = step == 2;
        mainui_prepare_frame(ui);
        SDL_Delay(30);
    }
    Uint32 elapsed = mainui_marquee_elapsed(ui, SDL_GetTicks());
    assert(elapsed >= 3000 && elapsed < 3080);
    MainUILibrary *library = calloc(1, sizeof *library);
    assert(library);
    MainUILibraryItem item = {.label = "Game", .identity = "first"};
    library->current = -1;
    library->items = &item;
    library->count = library->visible_count = 1;
    ui->library = library;
    mainui_prepare_frame(ui);
    ui->selected_at = (Uint32)-10000;
    item.identity = "replacement";
    mainui_prepare_frame(ui);
    assert(ui->selected_at != (Uint32)-10000);
    /* A console Search's rows have no identity; two with one title are told
     * apart by their ROM, so a move between them is a new selection. */
    MainUILibraryItem same[2] = {{.label = "Game", .rom = "/Roms/Game (A).zip"},
                                 {.label = "Game", .rom = "/Roms/Game (B).zip"}};
    library->items = same;
    library->count = library->visible_count = 2;
    library->visible[1] = 1;
    mainui_prepare_frame(ui);
    char first[sizeof ui->selected_identity];
    strcpy(first, ui->selected_identity);
    ui->view.selected = 1;
    mainui_prepare_frame(ui);
    assert(strcmp(first, ui->selected_identity));
    ui->view.selected = 0;
    free(library);
    free(catalog);
    reset(ui);
}

static void settings_windows(MainUIApp *ui)
{
    reset(ui);
    ui->settings_open = true;
    ui->settings.count = 10;
    for (int i = 0; i < 7; ++i) {
        mainui_screen_settings_open(ui, SDLK_DOWN);
    }
    mainui_screen_settings_open(ui, SDLK_UP);
    assert(ui->settings.selected == 6 && ui->settings.start == 2);
    ui->settings.selected = ui->settings.start = 0;
    mainui_screen_settings_open(ui, SDLK_UP);
    assert(ui->settings.selected == 9 && ui->settings.start == 4);
    mainui_screen_settings_open(ui, SDLK_DOWN);
    assert(ui->settings.selected == 0 && ui->settings.start == 0);

    ui->language_open = true;
    ui->languages.count = 10;
    for (int i = 0; i < 7; ++i) {
        mainui_screen_language_open(ui, SDLK_DOWN);
    }
    mainui_screen_language_open(ui, SDLK_UP);
    assert(ui->languages.selected == 6 && ui->languages.start == 2);
    ui->languages.selected = ui->languages.start = 0;
    mainui_screen_language_open(ui, SDLK_UP);
    assert(ui->languages.selected == 9 && ui->languages.start == 4);
    mainui_screen_language_open(ui, SDLK_DOWN);
    assert(ui->languages.selected == 0 && ui->languages.start == 0);

    MainUISettingsPage page = {.kind = SET_WIFI, .wifi = 1, .network_count = 10};
    for (int i = 0; i < 6; ++i) {
        mainui_settings_page_key(&page, SDLK_DOWN, NULL, NULL);
    }
    mainui_settings_page_key(&page, SDLK_UP, NULL, NULL);
    assert(page.selected == 5 && page.start == 2);
    page.selected = page.start = 0;
    mainui_settings_page_key(&page, SDLK_UP, NULL, NULL);
    assert(page.selected == 10 && page.start == 6);
    mainui_settings_page_key(&page, SDLK_DOWN, NULL, NULL);
    assert(page.selected == 0 && page.start == 0);
    reset(ui);
}

/* Keymon's L1s after its Menu release, after each repeat of Menu and after
 * the physical release are ignored with their repeats and releases, however
 * late within 3 s; an L1 after another key is not. A key that is not ignored
 * is recorded as held. */
static void keymon_quiet_l1(MainUIApp *ui)
{
    reset(ui);
    mainui_menu_button_record(0);           /* keymon's release */
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0); /* Menu's own keys do not disarm */
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    SDL_Delay(600);
    key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0);
    assert(!ui->held[SDLK_PAGEUP] && ui->quiet_l1_held);
    key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0); /* a repeat */
    assert(!ui->held[SDLK_PAGEUP]);
    key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
    assert(!ui->quiet_l1_held);
    for (int value = 2; value >= 0; value -= 2) { /* a repeat of Menu, its release */
        mainui_menu_button_record(value);
        key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0);
        assert(!ui->held[SDLK_PAGEUP] && ui->quiet_l1_held);
        key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
        assert(!ui->quiet_l1_held);
    }
    /* Another key after them: the next L1 is the user's. */
    key_event(ui, SDL_KEYDOWN, SDLK_DOWN, 0);
    key_event(ui, SDL_KEYUP, SDLK_DOWN, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0);
    assert(ui->held[SDLK_PAGEUP] && !ui->quiet_l1_held);
    key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
}

/* A button pressed with Menu is a keymon combo (Menu with B turns on the
 * blue light filter); here Right, which moves the home selection. It is
 * ignored with its repeats and release, even after Menu is up, and Menu's
 * release then opens no context menu, on the device or off it. A lone Menu
 * release still does. */
static void menu_combo(MainUIApp *ui)
{
    for (int device = 0; device < 2; ++device) {
        reset(ui);
        ui->real_device = device;
        const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
        mainui_context_rows(&ui->home_context, actions, 1);
        SDL_Event release;
        assert(!mainui_menu_button_input(true, 1, &release));
        key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
        assert(!mainui_menu_button_input(false, 1, &release));
        key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
        key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);  /* a repeat */
        key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0); /* keymon's L1 */
        key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
        assert(mainui_menu_button_input(true, 0, &release) && release.user.data1);
        if (device) {
            assert(mainui_dispatch_event(ui, &release));
        }
        key_event(ui, SDL_KEYUP, SDLK_F1, 0);
        key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0); /* keymon's L1 after it */
        key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
        key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0); /* Right still held */
        assert(ui->home_view.selected == 1 && !ui->context_open);
        key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
        assert(!ui->held[SDLK_RIGHT] && !ui->held[SDLK_PAGEUP]);
        /* After it, a Right is the user's. */
        key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
        key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
        assert(ui->home_view.selected == 2 && !ui->context_open);
        /* A lone press and release of Menu opens the context menu. */
        assert(!mainui_menu_button_input(true, 1, &release));
        key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
        assert(mainui_menu_button_input(true, 0, &release) && !release.user.data1);
        if (device) {
            assert(mainui_dispatch_event(ui, &release));
        }
        key_event(ui, SDL_KEYUP, SDLK_F1, 0);
        assert(ui->context_open);
    }
    reset(ui);
}

/* Menu with A, the combo released before Menu, and B already down before
 * Menu, which is no combo. A long press of Menu, for which keymon sends a
 * release alone, still opens the context menu, and a focus loss clears a
 * Menu whose release SDL lost. */
static void menu_combo_orders(MainUIApp *ui)
{
    reset(ui);
    ui->real_device = true;
    const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
    mainui_context_rows(&ui->home_context, actions, 1);
    SDL_Event release;
    assert(!mainui_menu_button_input(true, 1, &release));
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    assert(!mainui_menu_button_input(false, 1, &release));
    key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RETURN, 0); /* a repeat */
    key_event(ui, SDL_KEYUP, SDLK_RETURN, 0);   /* before Menu's */
    assert(mainui_menu_button_input(true, 0, &release) && release.user.data1);
    assert(mainui_dispatch_event(ui, &release));
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    assert(ui->home && !ui->context_open && !ui->held[SDLK_RETURN]);
    /* Right down before Menu is no combo: its repeat still moves. */
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 3);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    /* Long press: keymon's release alone while Menu is still held. */
    assert(!mainui_menu_button_input(true, 1, &release));
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    assert(mainui_menu_button_input(true, 0, &release) && !release.user.data1);
    assert(mainui_dispatch_event(ui, &release));
    assert(ui->context_open);
    assert(mainui_menu_button_input(true, 0, &release)); /* the physical one */
    assert(mainui_dispatch_event(ui, &release));
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    assert(ui->context_open);
    ui->context_open = false;
    /* SDL loses Menu's release: a focus loss clears it. */
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    SDL_Event focus = {0};
    focus.type = SDL_ACTIVEEVENT;
    focus.active.state = SDL_APPINPUTFOCUS;
    assert(mainui_dispatch_event(ui, &focus));
    assert(!ui->menu_down);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 4);
    reset(ui);
}

/* SDL's event queue, for cases that look into it. */
static bool event_queue(void)
{
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    return SDL_InitSubSystem(SDL_INIT_VIDEO) == 0;
}

/* With a single-press Menu action keymon grabs the device on Menu's
 * press, so after Menu with Power (a screenshot) SDL never gets Menu's
 * release. Buttons act again at once: the kernel has Menu up. While the
 * kernel has Menu down, a press is still a combo, also on the next press
 * of Menu, whose keydown SDL drops. */
static void menu_release_grabbed(MainUIApp *ui)
{
    assert(event_queue());
    reset(ui);
    ui->real_device = true;
    mainui_menu_button_fake_held(1);
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 1 && ui->menu_combo);
    mainui_menu_button_fake_held(0);            /* released, unseen by SDL */
    key_event(ui, SDL_KEYDOWN, SDLK_PAGEUP, 0); /* keymon's quiet L1 */
    key_event(ui, SDL_KEYUP, SDLK_PAGEUP, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 2);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 3);
    /* The next press of Menu: SDL drops its keydown and sends its keyup. */
    mainui_menu_button_fake_held(1);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 3);
    mainui_menu_button_fake_held(0);
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 4 && !ui->menu_down);
    mainui_menu_button_fake_held(-1);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    reset(ui);
}

/* After the screenshot's lost release, the next Menu with B is handled only
 * after both are let go: SDL dropped that press's Menu keydown, the kernel
 * has Menu up, and its keyup waits in SDL's queue. B is still part of the
 * combo, and the press after it acts. */
static void menu_chord_queued_after_lost(MainUIApp *ui)
{
    assert(event_queue());
    reset(ui);
    ui->real_device = true;
    mainui_menu_button_fake_held(1);
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    mainui_menu_button_fake_held(0); /* released, unseen by SDL */
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 3 && ui->menu_down);
    /* The next Menu with Right, all of it let go before it is handled. */
    SDL_Event later[2] = {{0}, {0}};
    later[0].type = later[1].type = SDL_KEYUP;
    later[0].key.keysym.sym = SDLK_ESCAPE; /* the device's raw Menu */
    later[1].key.keysym.sym = SDLK_RIGHT;
    assert(SDL_PushEvent(&later[0]) == 0 && SDL_PushEvent(&later[1]) == 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 3);
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        mainui_input_device_event(&event);
        mainui_dispatch_event(ui, &event);
    }
    assert(ui->home_view.selected == 3 && !ui->menu_down && !ui->held[SDLK_RIGHT]);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 4);
    mainui_menu_button_fake_held(-1);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    reset(ui);
}

/* MainUI may handle a whole Menu with B after both are let go, so the
 * kernel has Menu up while Menu's keyup still waits in SDL's queue: that
 * is no lost release, and B is still part of the combo. */
static void menu_chord_queued(MainUIApp *ui)
{
    assert(event_queue());
    reset(ui);
    ui->real_device = true;
    mainui_menu_button_fake_held(0);
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    SDL_Event later[2] = {{0}, {0}};
    later[0].type = later[1].type = SDL_KEYUP;
    later[0].key.keysym.sym = SDLK_ESCAPE; /* the device's raw Menu */
    later[1].key.keysym.sym = SDLK_RIGHT;
    assert(SDL_PushEvent(&later[0]) == 0 && SDL_PushEvent(&later[1]) == 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 1 && ui->menu_combo);
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        mainui_input_device_event(&event);
        mainui_dispatch_event(ui, &event);
    }
    assert(ui->home_view.selected == 1 && !ui->menu_down && !ui->held[SDLK_RIGHT]);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(ui->home_view.selected == 2);
    mainui_menu_button_fake_held(-1);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    reset(ui);
}

/* SDL and the reader read the device apart, so either may be behind. A
 * reader that reads Menu's press after SDL hands over Menu and the next
 * button, or catches up between them, does not let that button act; nor
 * does a reader that has read a later press and release before SDL hands
 * over the earlier ones. */
static void menu_reader_order(MainUIApp *ui)
{
    for (int late = 0; late < 2; ++late) {
        reset(ui);
        ui->real_device = true;
        SDL_Event release;
        /* An earlier press, read by both: between presses now. */
        assert(!mainui_menu_button_input(true, 1, &release));
        key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
        key_event(ui, SDL_KEYUP, SDLK_F1, 0);
        assert(mainui_menu_button_input(true, 0, &release));
        ui->context_open = false;
        key_event(ui, SDL_KEYDOWN, SDLK_F1, 0); /* before the reader */
        if (late) {
            assert(!mainui_menu_button_input(true, 1, &release));
            assert(!mainui_menu_button_input(false, 1, &release));
        }
        key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
        key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
        assert(ui->home_view.selected == 1 && ui->menu_combo);
        if (!late) {
            assert(!mainui_menu_button_input(true, 1, &release));
            assert(!mainui_menu_button_input(false, 1, &release));
        }
        assert(mainui_menu_button_input(true, 0, &release) && release.user.data1);
        key_event(ui, SDL_KEYUP, SDLK_F1, 0);
        assert(mainui_dispatch_event(ui, &release));
        assert(!ui->context_open);
    }
    /* The reader ahead by two presses. */
    reset(ui);
    ui->real_device = true;
    const MainUIContextAction actions[] = {CONTEXT_SHUTDOWN};
    mainui_context_rows(&ui->home_context, actions, 1);
    SDL_Event first, second;
    assert(!mainui_menu_button_input(true, 1, &first));
    assert(mainui_menu_button_input(true, 0, &first) && !first.user.data1);
    assert(!mainui_menu_button_input(true, 1, &second));
    assert(!mainui_menu_button_input(false, 1, &second));
    assert(mainui_menu_button_input(true, 0, &second) && second.user.data1);
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    assert(mainui_dispatch_event(ui, &first));
    assert(ui->context_open);
    ui->context_open = false;
    key_event(ui, SDL_KEYDOWN, SDLK_F1, 0);
    key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0);
    key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0);
    assert(mainui_dispatch_event(ui, &second));
    key_event(ui, SDL_KEYUP, SDLK_F1, 0);
    assert(ui->home_view.selected == 1 && !ui->context_open);
    reset(ui);
}

/* Before the carousel's first pictures are ready the frame before stays,
 * but never over a menu, confirmation, keyboard or message, which take the
 * buttons and so show at once. */
static void carousel_hold_frame(MainUIApp *ui)
{
    reset(ui);
    ui->home = false;
    ui->catalog = calloc(1, sizeof *ui->catalog);
    assert(ui->catalog);
    ui->view = (MainUIViewport){.total = 3, .selected = 0};
    ui->console_view.games = MAINUI_CONSOLE_CAROUSEL;
    ui->systems_drawn = true;
    assert(mainui_carousel_hold_frame(ui));
    ui->context_open = true;
    assert(!mainui_carousel_hold_frame(ui));
    ui->context_open = false;
    ui->confirmation = 0;
    assert(!mainui_carousel_hold_frame(ui));
    ui->confirmation = -1;
    ui->name_input.open = true;
    assert(!mainui_carousel_hold_frame(ui));
    ui->name_input.open = false;
    snprintf(ui->message_title, sizeof ui->message_title, "Message");
    assert(!mainui_carousel_hold_frame(ui));
    ui->message_title[0] = 0;
    assert(mainui_carousel_hold_frame(ui));
    ui->menu_view.carousel_revealed = true;
    assert(!mainui_carousel_hold_frame(ui));
    ui->menu_view.carousel_revealed = false;
    ui->console_view.games = MAINUI_CONSOLE_LIST;
    assert(!mainui_carousel_hold_frame(ui));
    free(ui->catalog);
    ui->catalog = NULL;
}

/* One queued tap survives release; held repeats do not leave a tail of
 * moves after release. The queue is drained on a frame tick, not a key event. */
static void carousel_repeat_pacing(MainUIApp *ui)
{
    reset(ui);
    ui->home = false;
    ui->catalog = calloc(1, sizeof *ui->catalog);
    assert(ui->catalog);
    ui->view = (MainUIViewport){.total = 8, .selected = 2};
    ui->console_view.games = MAINUI_CONSOLE_CAROUSEL;
    ui->console_view.slide = true;
    ui->console_view.duration_ms = 300;
    ui->console_view.repeat_ms = 200;
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->view.selected == 3 && ui->carousel_direction_paced);
    Uint32 accepted = ui->carousel_last_direction_at;
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->view.selected == 3 && ui->carousel_pending_direction == 1 &&
           ui->carousel_pending_tap);
    assert(mainui_screen_carousel_due(ui, accepted + 200) > 0);
    mainui_screen_carousel_step(ui, accepted + 200);
    assert(ui->view.selected == 3);
    mainui_screen_carousel_step(ui, accepted + 301);
    assert(ui->view.selected == 4 && !ui->carousel_pending_direction);
    /* A reversed tap replaces the pending direction, including after keyup. */
    assert(tap(ui, SDLK_RIGHT));
    assert(tap(ui, SDLK_LEFT));
    assert(ui->carousel_pending_direction == -1 && ui->carousel_pending_tap);
    mainui_screen_carousel_step(ui, ui->carousel_last_direction_at + 301);
    assert(ui->view.selected == 3);
    /* A held repeat can be queued but is cancelled when the key is released:
     * the press itself moves at once, its repeat waits for the slide. */
    ui->carousel_last_direction_at = SDL_GetTicks() - 1000;
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(ui->view.selected == 4 && !ui->carousel_pending_direction);
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(ui->carousel_pending_direction == 1 && !ui->carousel_pending_tap);
    assert(key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0));
    assert(!ui->carousel_pending_direction && ui->view.selected == 4);
    /* The first press of a hold made while a slide runs is a press, and
     * waits for it as a tap does. */
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LEFT, 0));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_LEFT, 0));
    assert(key_event(ui, SDL_KEYUP, SDLK_LEFT, 0));
    assert(ui->carousel_pending_direction == -1 && ui->carousel_pending_tap);
    mainui_screen_carousel_step(ui, ui->carousel_last_direction_at + 301);
    assert(ui->view.selected == 3 && !ui->carousel_pending_direction);
    /* A held repeat must not cancel an already queued deliberate tap. */
    assert(tap(ui, SDLK_RIGHT));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(key_event(ui, SDL_KEYDOWN, SDLK_RIGHT, 0));
    assert(key_event(ui, SDL_KEYUP, SDLK_RIGHT, 0));
    assert(ui->carousel_pending_direction == 1 && ui->carousel_pending_tap);
    /* The real animation starts at its first rendered frame, not keydown. */
    ui->menu_view.cached_start = MAINUI_MENU_VIEW_CAROUSEL;
    ui->menu_view.slid_to = ui->view.selected;
    ui->menu_view.sliding = true;
    ui->menu_view.slide_start = ui->carousel_last_direction_at + 40;
    assert(mainui_screen_carousel_due(ui, ui->carousel_last_direction_at + 301) > 0);
    mainui_screen_carousel_step(ui, ui->carousel_last_direction_at + 301);
    assert(ui->view.selected == 3);
    mainui_screen_carousel_step(ui, ui->carousel_last_direction_at + 341);
    assert(ui->view.selected == 4);
    ui->menu_view.sliding = false;
    ui->menu_view.cached_start = 0;
    /* No slide: repeat_ms alone applies. */
    ui->console_view.slide = false;
    ui->console_view.repeat_ms = 100;
    ui->carousel_last_direction_at = SDL_GetTicks() - 50;
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->carousel_pending_direction == 1);
    mainui_screen_carousel_step(ui, ui->carousel_last_direction_at + 101);
    assert(ui->view.selected == 5);
    /* A shoulder action cancels a pending tap. */
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->carousel_pending_direction == 1);
    assert(tap(ui, SDLK_TAB));
    assert(!ui->carousel_pending_direction);
    /* Leaving Carousel cancels pending input and resets the first-move latch. */
    assert(tap(ui, SDLK_ESCAPE));
    assert(ui->home && !ui->carousel_direction_paced);
    ui->home = false;
    ui->view.selected = 2;
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->view.selected == 3);
    /* Grid mode remains unpaced. */
    ui->console_view.games = MAINUI_CONSOLE_GRID;
    assert(tap(ui, SDLK_LEFT));
    assert(tap(ui, SDLK_LEFT));
    assert(ui->view.selected == 1);
    free(ui->catalog);
    reset(ui);
}

/* A shoulder jump is a snap, not a slide through now-invisible artwork.
 * Ordinary Left/Right movement must keep its slide. */
static void carousel_shoulder_snap(MainUIApp *ui)
{
    reset(ui);
    ui->home = false;
    ui->catalog = calloc(1, sizeof *ui->catalog);
    assert(ui->catalog);
    ui->view = (MainUIViewport){.total = 20, .selected = 5};
    ui->console_view.games = MAINUI_CONSOLE_CAROUSEL;
    assert(tap(ui, SDLK_TAB));
    assert(ui->view.selected == 2 && ui->menu_view.carousel_snap);
    ui->menu_view.carousel_snap = false; /* A draw consumes the one-shot flag. */
    assert(tap(ui, SDLK_RIGHT));
    assert(ui->view.selected == 3 && !ui->menu_view.carousel_snap);
    assert(tap(ui, SDLK_PAGEDOWN));
    assert(ui->view.selected != 3 && ui->menu_view.carousel_snap);
    free(ui->catalog);
    reset(ui);
}

/* B and unbound X dismiss a fullscreen list preview without running the
 * list's normal Back action. Repeats are swallowed until that physical key
 * is released; Menu also dismisses before opening its context menu. */
static void fullscreen_video_back(MainUIApp *ui)
{
    const SDLKey back[] = {SDLK_ESCAPE, SDLK_LSHIFT};
    for (unsigned i = 0; i < sizeof back / sizeof back[0]; i++) {
        reset(ui);
        ui->list_video.fullscreen = true;
        ui->list_video.frame = (SDL_Surface *)ui; /* no decoder to close */
        assert(key_event(ui, SDL_KEYDOWN, back[i], 0));
        assert(ui->list_video.dismissed && !ui->list_video.frame);
        assert(ui->list_video.swallow && ui->list_video.swallow_key == back[i]);
        assert(ui->held[back[i]] && ui->home_view.selected == 1);
        assert(key_event(ui, SDL_KEYDOWN, back[i], 0));
        assert(ui->home_view.selected == 1); /* repeat didn't Back */
        assert(key_event(ui, SDL_KEYUP, back[i], 0));
        assert(!ui->list_video.swallow && !ui->held[back[i]]);
        assert(ui->list_video.swallow_key == SDLK_UNKNOWN);
    }
    reset(ui);
    ui->list_video.fullscreen = true;
    ui->list_video.frame = (SDL_Surface *)ui;
    SDL_Event menu = {0};
    menu.type = SDL_USEREVENT;
    menu.user.code = MAINUI_MENU_RELEASE_CODE;
    assert(mainui_dispatch_event(ui, &menu));
    assert(ui->list_video.dismissed && !ui->list_video.frame);
    reset(ui);
}

/* Frame coalescing must not discard the movement already presented. A new
 * selection, however, must not inherit the previous title's animation. */
static void coalesced_marquee(MainUIApp *ui)
{
    reset(ui);
    /* Give the home viewport real entries: a bare reset() has no menu,
     * so changing selected would not change the selection identity. */
    ui->menu.count = 3;
    ui->menu.sections[1] = MAINUI_MENU_FAVORITES;
    ui->menu.sections[2] = MAINUI_MENU_GAMES;
    mainui_prepare_frame(ui); /* establish the selection identity */
    ui->presented_animating = true;
    ui->animate = false;
    mainui_prepare_frame(ui);
    assert(ui->animate);
    ui->config.scroll_delay = 0;
    ui->selected_at = SDL_GetTicks() - 1000;
    assert(mainui_marquee_moving(ui, SDL_GetTicks()));
    ui->home_view.selected++;
    mainui_prepare_frame(ui);
    assert(!ui->animate);
    reset(ui);
}

/* Left in Apps restarts the selected description's scroll, as in a ROM
 * list, and moves nothing. */
static void apps_left(MainUIApp *ui)
{
    MainUICatalog apps = {0};
    ui->apps = &apps;
    ui->apps_view = (MainUIViewport){.selected = 2};
    ui->selected_at = SDL_GetTicks() - 10000;
    assert(mainui_screen_apps(ui, SDLK_LEFT));
    assert(SDL_GetTicks() - ui->selected_at < 1000 && ui->apps_view.selected == 2);
    ui->apps = NULL;
    ui->apps_view = (MainUIViewport){0};
}

/* Scrolling text held while something is open over the list or Apps: its
 * time stops and goes on from there, delay and paced frames alike. */
static void marquee_hold(MainUIApp *ui)
{
    reset(ui);
    ui->config.scroll_delay = 1000;
    ui->selected_at = ui->marquee_origin = 5000;
    ui->marquee_steps = 7;
    ui->marquee_due = 5600;
    assert(mainui_marquee_elapsed(ui, 5400) == 400);
    /* Opened 400 ms in, still in the delay; open for 10 s. */
    mainui_marquee_hold(ui, true, 5400);
    mainui_marquee_hold(ui, true, 9000);
    assert(ui->marquee_held && mainui_marquee_elapsed(ui, 15400) == 400);
    mainui_marquee_hold(ui, false, 15400);
    assert(!ui->marquee_held && mainui_marquee_elapsed(ui, 15400) == 400);
    assert(ui->selected_at == 15000 && ui->marquee_origin == 15000);
    assert(ui->marquee_steps == 7 && ui->marquee_due == 15600);
    assert(!mainui_marquee_moving(ui, 15400));
    /* Scrolling, 3 s in: it goes on 3 s in, with the frames it had. */
    mainui_marquee_hold(ui, true, 18000);
    assert(mainui_marquee_elapsed(ui, 30000) == 3000);
    mainui_marquee_hold(ui, false, 30000);
    assert(mainui_marquee_elapsed(ui, 30000) == 3000 && ui->marquee_steps == 7);
    assert(ui->marquee_origin == ui->selected_at);
    /* Another selection while held (Up in Game Info): its time starts when
     * the hold ends, its frames counted afresh. */
    mainui_marquee_hold(ui, true, 31000);
    ui->selected_at = 32000;
    assert(mainui_marquee_elapsed(ui, 40000) == 0);
    mainui_marquee_hold(ui, false, 40000);
    assert(ui->selected_at == 40000 && ui->marquee_origin != ui->selected_at);
    assert(mainui_marquee_elapsed(ui, 40500) == 500);
    /* A frame with the context menu, Info or Game Info open holds it, and
     * nothing animates for it then. */
    reset(ui);
    ui->context_open = true;
    mainui_prepare_frame(ui);
    assert(ui->marquee_held);
    ui->context_open = false;
    ui->app_info.open = true;
    mainui_prepare_frame(ui);
    assert(ui->marquee_held);
    ui->app_info.open = false;
    mainui_prepare_frame(ui);
    assert(!ui->marquee_held);
}

/* A full frame that asks the preview cache for no cover (Home, the
 * console grid, a list without previews; here a list's full-screen video,
 * which needs no theme): a cover a list or Game Info left wanted is
 * forgotten, so idle frames are skipped again. Under Game Info, which asks
 * for its own, it is kept. The frame ends at its snapshot, never shown. */
static void preview_settled_off_lists(MainUIApp *ui)
{
    char target[] = "/tmp/mainui-settle-XXXXXX";
    int file = mkstemp(target);
    assert(file >= 0);
    close(file);
    for (int details = 0; details < 2; details++) {
        reset(ui);
        ui->screen = SDL_CreateRGBSurface(SDL_SWSURFACE, 640, 480, 32, 0xff0000, 0xff00, 0xff, 0);
        ui->list_video.frame =
            SDL_CreateRGBSurface(SDL_SWSURFACE, 64, 48, 32, 0xff0000, 0xff00, 0xff, 0);
        assert(ui->screen && ui->list_video.frame && !ui->display);
        ui->list_video.fullscreen = true;
        ui->snapshot = target;
        ui->details.open = details;
        ui->preview.pending = true;
        snprintf(ui->preview.key, sizeof ui->preview.key, "/Roms/Imgs/Game.png");
        assert(!mainui_draw_frame(ui) && !ui->running);
        assert(details ? ui->preview.pending && *ui->preview.key
                       : !ui->preview.pending && !*ui->preview.key);
        SDL_FreeSurface(ui->list_video.frame);
        SDL_FreeSurface(ui->screen);
        reset(ui);
    }
    unlink(target);
}

int mainui_suite_screen_events(void)
{
    MainUIApp *ui = calloc(1, sizeof *ui);
    assert(ui);
    settings_windows(ui);
    apps_left(ui);
    selection_identity(ui);
    carousel_hold_frame(ui);
    carousel_repeat_pacing(ui);
    carousel_shoulder_snap(ui);
    wake_intervals(ui);
    marquee_hold(ui);
    tick_wraparound(ui);
    idle_frame(ui);
    home_and_popups(ui);
    fullscreen_video_back(ui);
    coalesced_marquee(ui);
    start_is_consumed(ui);
    keyboard_priority(ui);
    held_confirmation(ui);
    select_menu_after_combo(ui);
    message_over_details(ui);
    releases_and_focus(ui);
    releases_after_sleep(ui);
    wifi_connecting(ui);
    wifi_switch(ui);
    keymon_quiet_l1(ui);
    menu_combo(ui);
    menu_combo_orders(ui);
    menu_release_grabbed(ui);
    menu_chord_queued(ui);
    menu_chord_queued_after_lost(ui);
    menu_reader_order(ui);
    preview_settled_off_lists(ui);
    free(ui);
    return 0;
}
