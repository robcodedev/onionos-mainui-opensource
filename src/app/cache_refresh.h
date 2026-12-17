/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_CACHE_REFRESH_H
#define MAINUI_CACHE_REFRESH_H
#include <stdbool.h>

/* Whether argv asks for --rebuild-cache, which runs without a screen. */
bool mainui_cache_refresh_requested(int argc, char **argv);

/* MainUI --rebuild-cache (--system ID ... | --all) [--sd-root DIR]: rebuild
 * ROM list caches and exit, without SDL, a theme, a session or any launch.
 * ID is a console's folder from the SD card's root, Emu/FC or RApp/FBNEO.
 * One JSON line a cache on stdout; diagnostics on stderr. Returns the exit
 * status: 0 all rebuilt, 1 a failure or cancellation, 2 invalid arguments
 * (nothing written), 3 only busy caches besides those rebuilt. */
int mainui_cache_refresh_main(int argc, char **argv);
#endif
