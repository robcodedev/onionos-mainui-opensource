/* SPDX-License-Identifier: GPL-3.0-only */
#include "app/wifi_power.h"
#include "app/loop.h"
#include "app/screen_events.h"
#include "localization/language.h"
#include <stdio.h>
#include <string.h>

int mainui_wifi_power_pending(const MainUIApp *ui)
{
    const MainUIDeviceJob *job = &ui->device_job;
    if (job->queued_operation == 5 || job->queued_operation == 6) {
        return job->queued_operation;
    }
    /* operation stays set after its job ends: only a running one counts. */
    return job->thread && (job->operation == 5 || job->operation == 6) ? job->operation : 0;
}

/* A failed change still applies only while system.json keeps the value it
 * asked for: once another program saved something else, however MainUI
 * learnt of it (a poll, or Settings loaded again), it is past. */
static bool failure_current(const MainUIApp *ui)
{
    return ui->wifi_power_failed && ui->settings.values[SET_WIFI] == ui->wifi_failed_value;
}

static bool page_shown(const MainUIApp *ui)
{
    return ui->settings_page.open && ui->settings_page.kind == SET_WIFI;
}

/* Where Wi-Fi is shown: on the Wi-Fi page, its held message; on Settings, a
 * message. Elsewhere the log has it (loop.c), and Settings' row shows the
 * status as it is when it is opened again. */
static void report(MainUIApp *ui, const char *page_text, const char *text)
{
    if (page_shown(ui)) {
        MainUISettingsPage *page = &ui->settings_page;
        snprintf(page->message, sizeof page->message, "%s", page_text ? page_text : text);
        page->message_held = true;
    }
    else if (ui->settings_open && !ui->settings_page.open && !ui->language_open) {
        snprintf(ui->message_title, sizeof ui->message_title, "%s",
                 mainui_stock_setting_label(SET_WIFI));
        snprintf(ui->message_body, sizeof ui->message_body, "%s", text);
    }
}

/* After a change that did not happen, the page's switch shows again what it
 * showed before; system.json keeps the change asked for, and the same key
 * asks again. Not when a later change is already asked for. */
static void show_unchanged(MainUIApp *ui, bool before)
{
    if (page_shown(ui) && !mainui_wifi_power_pending(ui)) {
        ui->settings_page.wifi = before;
    }
}

void mainui_wifi_request(MainUIApp *ui, bool enable)
{
    int operation = enable ? 5 : 6;
    int pending = mainui_wifi_power_pending(ui);
    if (pending == operation ||
        (!pending && !failure_current(ui) && ui->settings.values[SET_WIFI] == enable)) {
        return;
    }
    cJSON *value = cJSON_CreateNumber(enable);
    bool saved = value && mainui_system_write(ui->sd, "wifi", value);
    cJSON_Delete(value);
    MainUISettingsPage *page = &ui->settings_page;
    bool before = page->wifi;
    if (!saved) {
        /* Not saved: the switch stays, and nothing is started. */
        if (page_shown(ui)) {
            snprintf(page->message, sizeof page->message, "Could not save system.json.");
            page->message_held = true;
        }
        else {
            mainui_settings_save_failed(ui, MAINUI_SETTINGS_NOT_SAVED);
        }
        return;
    }
    ui->settings.values[SET_WIFI] = enable;
    ui->wifi_power_failed = false;
    if (page_shown(ui)) {
        page->wifi = enable;
        page->network_count = 0;
        page->selected = page->start = 0;
        page->message[0] = 0;
        page->message_held = false;
    }
    if (!ui->device_enabled) {
        return;
    }
    mainui_device_settings_changed(&ui->device_adapter);
    /* Behind a running change, the latest request waits its turn. */
    if (!mainui_device_job_start(&ui->device_job, &ui->device_adapter, operation, NULL, NULL)) {
        /* Saved, so it is asked for, but it is not being made. */
        ui->wifi_power_failed = true;
        ui->wifi_failed_value = enable;
        show_unchanged(ui, before);
        report(ui, NULL,
               enable ? "Could not start turning Wi-Fi on." : "Could not start turning Wi-Fi off.");
        return;
    }
    if (enable && page_shown(ui)) {
        snprintf(page->message, sizeof page->message, "Scanning...");
    }
}

void mainui_wifi_page_opened(MainUIApp *ui)
{
    /* system.json has the change asked for; after it failed, the switch
     * shows what it showed before, as it did when the page stayed open. */
    int saved = ui->settings.values[SET_WIFI];
    if (page_shown(ui) && failure_current(ui) && !mainui_wifi_power_pending(ui) && saved >= 0) {
        ui->settings_page.wifi = saved != 1;
    }
}

void mainui_wifi_external(MainUIApp *ui, int value)
{
    /* MainUI's own save read back, or nothing changed: the page keeps what
     * it shows, such as the switch and message after a failed change. */
    int known = ui->settings.values[SET_WIFI];
    ui->settings.values[SET_WIFI] = value;
    if (value != known) {
        /* A change from elsewhere: a failure of MainUI's own is past. */
        ui->wifi_power_failed = false;
    }
    MainUISettingsPage *page = &ui->settings_page;
    if (value < 0 || value == known || !page_shown(ui) || mainui_wifi_power_pending(ui) ||
        page->wifi == (value == 1)) {
        return;
    }
    page->wifi = value == 1;
    page->network_count = 0;
    page->selected = page->start = 0;
    page->message[0] = 0;
    page->message_held = false;
    if (page->wifi) {
        ui->next_wifi_scan = SDL_GetTicks();
    }
}

void mainui_wifi_power_done(MainUIApp *ui, int operation, bool completed)
{
    ui->wifi_joining = false;
    ui->wifi_power_failed = !completed;
    ui->wifi_failed_value = operation == 5;
    if (completed) {
        /* Until a status is read after it, the last one may be stale. */
        ui->wifi_status_stale = true;
        /* Turned on, it takes a few seconds to join a network. */
        ui->wifi_joining = operation == 5;
        ui->wifi_join_by = SDL_GetTicks() + MAINUI_WIFI_JOIN_MS;
        return;
    }
    if (ui->settings_page.wifi == (operation == 5)) {
        show_unchanged(ui, operation != 5);
    }
    const char *error = ui->device_job.adapter.error;
    const char *text = *error           ? error
                       : operation == 5 ? "Could not turn Wi-Fi on."
                                        : "Could not turn Wi-Fi off.";
    /* The Wi-Fi page keeps stock's notice for a failure to turn it on. */
    report(ui, operation == 5 && !*error ? mainui_translate(154, MAINUI_WIFI_FAILED) : NULL, text);
}

void mainui_wifi_status_text(const MainUIApp *ui, char out[64])
{
    int pending = mainui_wifi_power_pending(ui);
    int configured = ui->settings.values[SET_WIFI];
    const MainUIDeviceStatus *status = &ui->device_status;
    if (pending) {
        snprintf(out, 64, "%s...",
                 pending == 5 ? mainui_translate(104, "ON") : mainui_translate(105, "OFF"));
    }
    else if (configured == 0 && !failure_current(ui)) {
        snprintf(out, 64, "%s", mainui_translate(105, "OFF"));
    }
    else if (ui->wifi_status_stale && configured == 1 && !failure_current(ui)) {
        snprintf(out, 64, "%s", mainui_translate(104, "ON"));
    }
    else if (ui->wifi_joining && configured == 1 && !failure_current(ui) && status->wifi != 1 &&
             (Sint32)(ui->wifi_join_by - SDL_GetTicks()) > 0) {
        /* Not Disconnected while it is still joining. */
        snprintf(out, 64, "%s", mainui_translate(104, "ON"));
    }
    else if (status->wifi == 1) {
        snprintf(out, 64, "%s",
                 *status->address ? status->address : mainui_translate(147, "Connected"));
    }
    else {
        snprintf(out, 64, "%s",
                 status->wifi == 0 ? mainui_translate(42, "Disconnected")
                                   : mainui_translate(74, "unknown"));
    }
    if (!out[strspn(out, " \t")]) {
        /* Never a blank value: the status reads as unknown. */
        snprintf(out, 64, "%s", mainui_translate(74, "unknown"));
    }
}
