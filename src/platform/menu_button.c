/* SPDX-License-Identifier: GPL-3.0-only */
#include "platform/menu_button.h"
#include <SDL.h>
#include <SDL_thread.h>
#include <stdatomic.h>
#include <string.h>

static atomic_int events, releases;
static atomic_int fake_held = -1;
static atomic_uint last_event; /* SDL_GetTicks() of the last one */

bool mainui_menu_button_recent(unsigned window_ms)
{
    /* In this order: the count, then the time, then the clock. record()
     * stores the time before it counts, so a counted event's time is read;
     * an event recorded after the time was read, its time a little after
     * the clock read, counts as recent rather than wrapping to long ago. */
    if (atomic_load(&events) <= 0) {
        return false;
    }
    Uint32 last = atomic_load(&last_event);
    Sint32 since = (Sint32)(SDL_GetTicks() - last);
    return since < 0 || (Uint32)since < window_ms;
}

void mainui_menu_button_record(int value)
{
    atomic_store(&last_event, SDL_GetTicks());
    atomic_fetch_add(&events, 1);
    if (value == 0) {
        atomic_fetch_add(&releases, 1);
    }
}

static bool menu_down, menu_combo;

bool mainui_menu_button_input(bool menu, int value, SDL_Event *release)
{
    if (!menu) {
        if (value == 1 && menu_down) {
            menu_combo = true;
        }
        return false;
    }
    mainui_menu_button_record(value);
    if (value == 1) {
        menu_down = true;
        menu_combo = false;
    }
    if (value != 0) {
        return false;
    }
    memset(release, 0, sizeof *release);
    release->type = SDL_USEREVENT;
    release->user.code = MAINUI_MENU_RELEASE_CODE;
    release->user.data1 = menu_combo ? &menu_combo : NULL;
    menu_down = menu_combo = false;
    return true;
}

void mainui_menu_button_fake_held(int held)
{
    atomic_store(&fake_held, held);
}

int mainui_menu_button_events(void)
{
    return atomic_load(&events);
}

int mainui_menu_button_releases(void)
{
    return atomic_load(&releases);
}
#ifdef __linux__
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int input = -1, wake[2] = {-1, -1};
/* A second open of the device, only for EVIOCGKEY: on Linux 4.9 that query
 * also drops the asking client's queued key events, which must not be the
 * reader's. */
static int state = -1;
static SDL_Thread *reader;

static int read_input(void *unused)
{
    (void)unused;
    struct pollfd fds[2] = {{.fd = input, .events = POLLIN}, {.fd = wake[0], .events = POLLIN}};
    for (;;) {
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 0;
        }
        if (fds[1].revents) {
            return 0; /* closing */
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            return 0;
        }
        struct input_event read_events[16];
        ssize_t n = read(input, read_events, sizeof read_events);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        }
        if (n <= 0) {
            return 0;
        }
        for (size_t i = 0; i < (size_t)n / sizeof *read_events; i++) {
            SDL_Event release;
            if (read_events[i].type == EV_KEY &&
                mainui_menu_button_input(read_events[i].code == KEY_ESC, read_events[i].value,
                                         &release)) {
                SDL_PushEvent(&release);
            }
        }
    }
}

bool mainui_menu_button_open(const char *device)
{
    if (reader) {
        return true;
    }
    atomic_store(&events, 0);
    menu_down = menu_combo = false;
    atomic_store(&releases, 0);
    input = open(device, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (input < 0) {
        return false;
    }
    if (pipe(wake) != 0) {
        close(input);
        input = -1;
        return false;
    }
    state = open(device, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    reader = SDL_CreateThread(read_input, NULL);
    if (!reader) {
        mainui_menu_button_close();
        return false;
    }
    return true;
}

int mainui_menu_button_held(void)
{
    int fake = atomic_load(&fake_held);
    if (fake >= 0) {
        return fake;
    }
    unsigned char keys[KEY_MAX / 8 + 1];
    memset(keys, 0, sizeof keys);
    if (state < 0 || ioctl(state, EVIOCGKEY(sizeof keys), keys) < 0) {
        return -1;
    }
    return (keys[KEY_ESC / 8] >> (KEY_ESC % 8)) & 1;
}

void mainui_menu_button_close(void)
{
    if (reader) {
        ssize_t written = write(wake[1], "x", 1);
        (void)written;
        SDL_WaitThread(reader, NULL);
        reader = NULL;
    }
    for (int i = 0; i < 2; i++) {
        if (wake[i] >= 0) {
            close(wake[i]);
            wake[i] = -1;
        }
    }
    if (input >= 0) {
        close(input);
        input = -1;
    }
    if (state >= 0) {
        close(state);
        state = -1;
    }
}
#else
bool mainui_menu_button_open(const char *device)
{
    (void)device;
    return false;
}

int mainui_menu_button_held(void)
{
    int fake = atomic_load(&fake_held);
    return fake >= 0 ? fake : -1;
}

void mainui_menu_button_close(void) {}
#endif
