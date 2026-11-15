/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_DISPLAY_REPAIR_H
#define MAINUI_DISPLAY_REPAIR_H
#include <stdbool.h>

/* A failed DISP SDK call with missing CSC can be refreshed. */
bool mainui_display_repair_needed(void);
/* Check the script only after the user confirms, not before showing the dialog. */
bool mainui_display_repair_script_available(const char *sd);
/* One-shot restart request, consumed before SDL video initialization. */
bool mainui_display_repair_request(int selected);
/* How long the refresh may take before MainUI goes on without it. */
#define MAINUI_DISPLAY_REPAIR_TIMEOUT_MS 8000
/* Runs argv[0] with argv and waits up to timeout_ms: its exit status, -1
 * when it could not run or did not exit normally, or -2 when it took too
 * long and was stopped. Only the process itself is stopped. */
int mainui_display_repair_run(const char *const argv[], int timeout_ms);
/* -1 = no request, 0 = repair failed or timed out, 1 = CSC restored.
 * Takes at most MAINUI_DISPLAY_REPAIR_TIMEOUT_MS. */
int mainui_display_repair_startup(const char *sd, int *selected);
#endif
