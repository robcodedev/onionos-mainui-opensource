/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_SETTINGS_PAGE_H
#define MAINUI_SETTINGS_PAGE_H
#include "platform/device_info.h"
#include "ui/panels.h"
#include <stdatomic.h>

typedef struct {
    bool open, managed_device, audio_available;
    int sleeping, wifi_connection;
    char device_status[128], connected_ssid[33];
    MainUISettingKind kind;
    int selected, start, values[4], wifi, network_count;
    char ssid[33], password[64], version[128], firmware[128], model[64];
    char device_name[64], max_resolution[32], website[128];
    /* Fresh native or simulated readings; missing fields remain unavailable. */
    char serial[128], cpu[64], memory[64], storage[128];
    char networks[32][33], message[256];
    int network_signal[32];
    bool network_secure[32], connect_after_password;
    /* wpa_supplicant has the network saved: choosing it connects without a
     * password, unless it is retry_ssid, whose last attempt failed. */
    bool network_saved[32];
    char retry_ssid[33];
    /* A Wi-Fi failure in message stays until the next button press. */
    bool message_held;
    /* The Wi-Fi power change being made, set before each draw: 5 turning on,
     * 6 turning off, 0 none (mainui_wifi_power_pending()). */
    int power_pending;
    /* One failed hardware adjustment with CSC absent may offer refresh. */
    bool display_sdk_failed, display_repair_offer;
} MainUISettingsPage;

typedef struct {
    SDL_Thread *thread;
    atomic_bool done;
    bool ready, visible;
    MainUIDeviceAdapter adapter;
    char sd[4096];
    MainUISettingsPage cached, pending;
} MainUIAboutJob;

/* File/kernel probes run off the UI thread; cached fields display immediately. */
void mainui_about_start(MainUIAboutJob *, const MainUIDeviceAdapter *, const char *sd);
void mainui_about_update(MainUIAboutJob *, MainUISettingsPage *);
void mainui_about_close(MainUIAboutJob *);

void mainui_settings_page_open(MainUISettingsPage *page, MainUISettingKind kind, const char *sd,
                               const char *runtime);
void mainui_settings_page_device_info(MainUISettingsPage *, const MainUIDeviceAdapter *,
                                      const char *sd);
void mainui_settings_page_scan_results(MainUISettingsPage *, const char *runtime);
/* Whether key works the Wi-Fi page's switch: Left, Right or A on its row. */
bool mainui_settings_page_switch_key(const MainUISettingsPage *page, SDLKey key);
/* Managed adapters return 3=connect, 4=scan, 7=connect to a saved network to
 * the asynchronous dispatcher.
 * 1 requests the SSID keyboard; 2 requests the password keyboard.
 * The Wi-Fi switch returns 5 to turn Wi-Fi on (Right, or A while off) and 6
 * to turn it off (Left, or A while on), saving nothing: the caller does,
 * with mainui_wifi_request(). */
int mainui_settings_page_key(MainUISettingsPage *page, SDLKey key, const char *sd,
                             const char *runtime);
void mainui_settings_page_draw(const MainUISettingsPage *page, SDL_Surface *screen,
                               MainUITheme *theme);
#endif
