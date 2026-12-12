/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_WIFI_POWER_H
#define MAINUI_WIFI_POWER_H
#include "app/app_context.h"

/* Wi-Fi's switch, the same from Settings' Wi-Fi row and the Wi-Fi page. */

/* The power change Wi-Fi is making, or will make next, which is the one
 * asked for last: 5 turning on, 6 turning off, 0 none. */
int mainui_wifi_power_pending(const MainUIApp *ui);
/* Turn Wi-Fi on or off: save it in system.json, tell keymon, and on a
 * managed device start the change as a device job. Nothing for the state
 * already being made, or made; after a failure the same can be tried again.
 * A failure to save or start says so on the screen that asked. */
void mainui_wifi_request(MainUIApp *ui, bool enable);
/* A power change finished (completed) or failed; a failure says so where
 * Wi-Fi is shown. A later change that superseded it does not come here. */
void mainui_wifi_power_done(MainUIApp *ui, int operation, bool completed);
/* system.json's Wi-Fi switch as read (1, 0 or -1 for none), maybe changed
 * by another program. Settings shows it; an open Wi-Fi page turned off
 * that way forgets its networks and stops scanning, and one turned on
 * scans. Not while a change MainUI asked for is under way. */
void mainui_wifi_external(MainUIApp *ui, int value);
/* After Wi-Fi is turned on, how long its row shows ON rather than
 * Disconnected while it joins a network. */
#define MAINUI_WIFI_JOIN_MS 15000
/* The Wi-Fi page just opened from system.json: after a failed change, its
 * switch shows the state before it instead. */
void mainui_wifi_page_opened(MainUIApp *ui);
/* Settings' Wi-Fi value: ON... or OFF... during a change, OFF when off, ON
 * until a status after turning on is read, then the address, Connected,
 * Disconnected or unknown. After a failure, the status as it is read. */
void mainui_wifi_status_text(const MainUIApp *ui, char out[64]);
#endif
