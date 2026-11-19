/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#include "ui/list_video.h"
#include "ui/media_viewer.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void touch(const char *root, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", root, name);
    FILE *file = fopen(path, "w");
    assert(file && !fclose(file));
}

/* Polls the finder for key until its read is done, or 2 s pass. */
static int wait_found(MainUIListVideo *preview, const char *key, char path[4096])
{
    int found = -2;
    for (int i = 0; i < 200 && found == -2; i++) {
        found = mainui_list_video_found(preview, key, path);
        if (found == -2) {
            SDL_Delay(10);
        }
    }
    return found;
}

/* A video other than the lowercase .mp4 needs the videos folder read: the
 * quick check says so without reading it, and the finder reads it on its
 * own thread. A read for a game no longer selected is dropped. */
int mainui_suite_list_video(void)
{
    char root[] = "/tmp/mainui-list-video-XXXXXX";
    assert(mkdtemp(root));
    char rom[600], path[4096], videos[600];
    snprintf(rom, sizeof rom, "%s/Game.sfc", root);
    snprintf(videos, sizeof videos, "%s/media", root);
    /* No videos folder: no video, nothing to read. */
    assert(mainui_media_video_quick(root, rom, path) == 0);
    assert(!mkdir(videos, 0700));
    snprintf(videos, sizeof videos, "%s/media/videos", root);
    assert(!mkdir(videos, 0700));
    /* The folder, without the .mp4: it must be read. */
    touch(videos, "Game.mkv");
    touch(videos, "Other.mp4");
    assert(mainui_media_video_quick(root, rom, path) == -1 && !*path);
    MainUIListVideo *preview = calloc(1, sizeof *preview);
    assert(preview);
    assert(mainui_list_video_found(preview, "game", path) == -1);
    assert(mainui_list_video_find(preview, "game", root, rom));
    assert(wait_found(preview, "game", path) == 1 && strstr(path, "/media/videos/Game.mkv"));
    assert(!preview->finder && mainui_list_video_found(preview, "game", path) == -1);
    /* Read for a game since left: dropped, and the finder is free again. */
    assert(mainui_list_video_find(preview, "left", root, rom));
    assert(!mainui_list_video_find(preview, "now", root, rom) || !preview->finder);
    for (int i = 0; i < 200 && preview->finder; i++) {
        assert(mainui_list_video_found(preview, "now", path) == -1);
        SDL_Delay(10);
    }
    assert(!preview->finder && !preview->finder_ready);
    /* A game with no video in the folder: read, and none. */
    char none[600];
    snprintf(none, sizeof none, "%s/None.sfc", root);
    assert(mainui_media_video_quick(root, none, path) == -1);
    assert(mainui_list_video_find(preview, "none", root, none));
    assert(wait_found(preview, "none", path) == 0 && !*path);
    /* The lowercase .mp4: found at once, nothing read. */
    touch(videos, "Game.mp4");
    assert(mainui_media_video_quick(root, rom, path) == 1 && strstr(path, "Game.mp4"));
    mainui_list_video_close(preview);
    free(preview);
    const char *files[] = {"Game.mkv", "Other.mp4", "Game.mp4"};
    for (unsigned i = 0; i < sizeof files / sizeof *files; i++) {
        snprintf(path, sizeof path, "%s/%s", videos, files[i]);
        unlink(path);
    }
    rmdir(videos);
    snprintf(path, sizeof path, "%s/media", root);
    rmdir(path);
    rmdir(root);
    return 0;
}
