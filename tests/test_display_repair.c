/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#include "app/display_repair.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <time.h>

static long long elapsed_ms(const struct timespec *start)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)(now.tv_sec - start->tv_sec) * 1000 +
           (now.tv_nsec - start->tv_nsec) / 1000000;
}

/* The display refresh runs RedOnion's script before SDL opens the screen,
 * so a script that never ends must not keep the screen black: it is
 * stopped at the time limit. One that ends gives its exit status. */
int mainui_suite_display_repair(void)
{
    const char *ok[] = {"/bin/sh", "-c", "exit 0", NULL};
    const char *failed[] = {"/bin/sh", "-c", "exit 3", NULL};
    const char *missing[] = {"/nonexistent/disp_csc_reset.sh", NULL};
    const char *hangs[] = {"/bin/sh", "-c", "sleep 30", NULL};
    assert(mainui_display_repair_run(ok, 2000) == 0);
    assert(mainui_display_repair_run(failed, 2000) == 3);
    assert(mainui_display_repair_run(missing, 2000) == 127);
    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    assert(mainui_display_repair_run(hangs, 300) == -2);
    long long took = elapsed_ms(&start);
    assert(took >= 300 && took < 2000);
    assert(MAINUI_DISPLAY_REPAIR_TIMEOUT_MS == 8000);
    return 0;
}
