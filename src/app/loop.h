/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_LOOP_H
#define MAINUI_LOOP_H
#include "app/app_context.h"

/* False ends the loop. Poll handles device shutdown; reap handles launch;
 * wait reports SDL event failures through ui->status. */
bool mainui_poll_jobs(MainUIApp *ui);
bool mainui_reap_jobs(MainUIApp *ui);
/* Next status/animation wake, including the delayed Loading panel. */
int mainui_wait_interval(const MainUIApp *ui, Uint32 now);
/* A scrolling title is past (or within one frame of) its scroll delay. */
bool mainui_marquee_moving(const MainUIApp *ui, Uint32 now);
/* hold: something is open over the list or Apps (the context menu, Info,
 * Game Info, a message or a confirmation). Its scrolling text, or the
 * delay before it scrolls, stops where it is, and when nothing is open any
 * more goes on from there: the time held is not counted. A selection made
 * while held starts its time when the hold ends. */
void mainui_marquee_hold(MainUIApp *ui, bool hold, Uint32 now);
/* The time since the selection that counts for its scrolling text at now:
 * while held, the time up to the hold. */
Uint32 mainui_marquee_elapsed(const MainUIApp *ui, Uint32 now);
bool mainui_wait_event(MainUIApp *ui, SDL_Event *event);
/* The Wi-Fi page's message while a connection is under way: stock's
 * Connect (ID 133) in the language set, and "...", as stock has no text of
 * its own for it. The same text each call while the language is. */
const char *mainui_wifi_connecting(void);
/* Stock's notice (ID 154) for a connection, or turning Wi-Fi on, that failed. */
#define MAINUI_WIFI_FAILED "Fail to connect\nCheck your password\nOr reboot router"
/* SDL_USEREVENT code of the periodic tick; workers post code 0. */
#define MAINUI_TICK_CODE 1
#endif
