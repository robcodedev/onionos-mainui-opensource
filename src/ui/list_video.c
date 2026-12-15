/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui/list_video.h"
#include "ui/media_viewer.h"
#include <stdio.h>
#include <string.h>

/* The cover area a video is fitted to (see mainui_preview_draw()), without
 * preview.json's "width". */
enum {
    COVER_WIDTH = 250,
    COVER_HEIGHT = 360
};

static void close_video(MainUIListVideo *preview)
{
    mainui_video_close(preview->video);
    preview->video = NULL;
    if (preview->frame) {
        preview->frame = NULL;
        preview->changed = true;
    }
}

void mainui_list_video_stop(MainUIListVideo *preview)
{
    close_video(preview);
    preview->key[0] = 0;
    preview->waiting = false;
    preview->dismissed = false;
}

static int find_video(void *data)
{
    MainUIListVideo *preview = data;
    preview->finder_found =
        mainui_media_video_scan(preview->finder_root, preview->finder_rom, preview->finder_path);
    atomic_store(&preview->finder_done, true);
    SDL_Event event = {.type = SDL_USEREVENT};
    SDL_PushEvent(&event);
    return 0;
}

bool mainui_list_video_find(MainUIListVideo *preview, const char *key, const char *root,
                            const char *rom)
{
    if (preview->finder || preview->finder_ready) {
        return !strcmp(preview->finder_key, key);
    }
    if (strlen(key) >= sizeof preview->finder_key || strlen(root) >= sizeof preview->finder_root ||
        strlen(rom) >= sizeof preview->finder_rom) {
        return false;
    }
    strcpy(preview->finder_key, key);
    strcpy(preview->finder_root, root);
    strcpy(preview->finder_rom, rom);
    preview->finder_path[0] = 0;
    preview->finder_found = false;
    atomic_store(&preview->finder_done, false);
    preview->finder = SDL_CreateThread(find_video, preview);
    if (!preview->finder) {
        /* No thread: read here, as before, its result kept for found. */
        find_video(preview);
        preview->finder_ready = true;
    }
    return true;
}

int mainui_list_video_found(MainUIListVideo *preview, const char *key, char path[4096])
{
    if (!preview->finder && !preview->finder_ready) {
        return -1;
    }
    bool mine = !strcmp(preview->finder_key, key);
    if (!atomic_load(&preview->finder_done)) {
        return mine ? -2 : -1;
    }
    if (preview->finder) {
        SDL_WaitThread(preview->finder, NULL);
    }
    preview->finder = NULL;
    preview->finder_ready = false;
    if (!mine) {
        return -1;
    }
    snprintf(path, 4096, "%s", preview->finder_found ? preview->finder_path : "");
    return preview->finder_found;
}

void mainui_list_video_close(MainUIListVideo *preview)
{
    mainui_list_video_stop(preview);
    if (preview->finder) {
        SDL_WaitThread(preview->finder, NULL);
        preview->finder = NULL;
    }
}

void mainui_list_video_dismiss(MainUIListVideo *preview)
{
    close_video(preview);
    preview->dismissed = true;
}

void mainui_list_video_hide(MainUIListVideo *preview)
{
    if (preview->dismissed) {
        close_video(preview);
    }
    else {
        mainui_list_video_stop(preview);
    }
}

void mainui_list_video_sleep(MainUIListVideo *preview)
{
    mainui_list_video_hide(preview);
}

bool mainui_list_video_fullscreen(const MainUIListVideo *preview)
{
    return preview->fullscreen && preview->frame;
}

void mainui_list_video_start(MainUIListVideo *preview, const char *key, const char *path,
                             const char *library_dir, const SDL_Surface *screen, Uint32 now,
                             bool fullscreen, bool snapshot)
{
    mainui_list_video_stop(preview);
    snprintf(preview->key, sizeof preview->key, "%s", key);
    preview->fullscreen = fullscreen;
    if (!path) {
        return;
    }
    preview->video = mainui_video_open(path, library_dir, screen,
                                       fullscreen       ? screen->w
                                       : preview->width ? preview->width
                                                        : COVER_WIDTH,
                                       fullscreen ? screen->h : COVER_HEIGHT, 0);
    preview->shown_at = now;
    preview->snapshot = snapshot;
    if (preview->video && snapshot) {
        mainui_video_wait_first(preview->video, 5000);
    }
    mainui_list_video_advance(preview, now);
}

void mainui_list_video_advance(MainUIListVideo *preview, Uint32 now)
{
    if (!preview->video) {
        return;
    }
    SDL_Surface *frame =
        mainui_video_frame(preview->video, preview->snapshot ? preview->shown_at : now);
    if (*mainui_video_error(preview->video)) {
        /* The cover stays; the reason is in the log. */
        mainui_video_close(preview->video);
        preview->video = NULL;
        frame = NULL;
    }
    if (frame != preview->frame) {
        preview->frame = frame;
        preview->changed = true;
    }
}

int mainui_list_video_due(const MainUIListVideo *preview, Uint32 now)
{
    if (preview->video) {
        return mainui_video_due(preview->video, now);
    }
    if (preview->waiting) {
        Sint32 until = (Sint32)(preview->start_at - now);
        return until > 0 ? (int)until : 0;
    }
    return -1;
}
