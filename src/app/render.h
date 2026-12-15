/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_RENDER_H
#define MAINUI_RENDER_H
#include "app/app_context.h"

/* JSON objects own the label strings; labels[] merely borrows them until
 * close_list. The source buffer and all parsed records belong to this list.
 */
struct MainUIPreviewList {
    char *data;
    cJSON *records[10000];
    const char *labels[10000];
    int count;
};

bool mainui_load_list(MainUIPreviewList *list, const char *path);
void mainui_close_list(MainUIPreviewList *list);
const char *mainui_list_label_at(void *context, int index);
const char *mainui_library_heading(const MainUILibrary *library);
const char *mainui_catalog_heading(const MainUICatalog *catalog);
/* How the console page in front shows its consoles (MAINUI_CONSOLE_*), or -1
 * when no console page is. */
int mainui_console_mode(const MainUIApp *ui);
/* Apps are shown as the grid ("apps": "grid" in console-view.json). */
bool mainui_apps_grid(const MainUIApp *ui);
/* Apps' view fitted to how they are shown: in the grid, the page of the
 * selected app, which a list's view (a return, a discovery) gives as rows. */
void mainui_apps_fit(MainUIApp *ui);
/* The slot of a listed console's picture ("row_icon": "console"): as wide
 * as the theme's folder icon, else 48. */
int mainui_console_slot(const MainUIApp *ui);
/* Entering the console list with row pictures, the frame just composed is
 * not shown while its visible pictures are read, for at most
 * MAINUI_MINIATURE_WAIT_MS, as the carousel holds its first frame. */
bool mainui_list_hold_frame(MainUIApp *ui);
/* The carousel's first pictures are not ready and nothing is open over it:
 * the frame is not presented, keeping the one before. */
bool mainui_carousel_hold_frame(const MainUIApp *ui);
void mainui_prepare_frame(MainUIApp *ui);
/* Show the whole of ui->screen at once, rotated on the device as a frame is:
 * for a panel drawn outside the frame loop. */
void mainui_present_whole(MainUIApp *ui);
/* A running catalog job's Loading panel, from 500 ms or once cancelled, on
 * the frame kept while it runs: classic, drawn each time; modern, the frame
 * darkened once per job and the panel drawn again only when its cancel box
 * goes, or on each frame under the keyboard, which repaints it all. */
void mainui_draw_job_loading(MainUIApp *ui);
/* False skips the wait/dispatch phase. Snapshot completion or a fatal render
 * error also clears running; starting a catalog reload leaves it set. */
bool mainui_draw_frame(MainUIApp *ui);
/* True when an idle tick would repaint exactly the presented frame, so the
 * draw, rotation and flip can be skipped. Conservative: see render.c. */
bool mainui_frame_current(const MainUIApp *ui, Uint32 now);
/* Defer a Carousel-only repaint until the previous frame is at least 40ms old.
 * Input is processed normally; a timed wake draws the latest selection. */
bool mainui_carousel_frame_deferred(MainUIApp *ui, Uint32 now);
/* After a frame of the console grid, while no input waits, decode the
 * selected icons the page left for later, one at a time. True when the
 * selected console's icon changed and the frame must be drawn again. */
bool mainui_load_deferred_icons(MainUIApp *ui);
/* True when only the selected row's marquee moved since the presented frame,
 * so a frame can recompose just that row. */
bool mainui_frame_marquee_only(const MainUIApp *ui, Uint32 now);
#endif
