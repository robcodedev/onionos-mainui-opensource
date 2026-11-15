/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#include "app/display_repair.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static long long now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int mainui_display_repair_run(const char *const argv[], int timeout_ms)
{
    pid_t child = fork();
    if (child < 0) {
        fprintf(stderr, "[display-repair] fork failed: %s\n", strerror(errno));
        return -1;
    }
    if (!child) {
        execv(argv[0], (char *const *)argv);
        _exit(127);
    }
    long long deadline = now_ms() + timeout_ms;
    const struct timespec pause = {0, 50000000L};
    int status = 0;
    for (;;) {
        pid_t waited = waitpid(child, &status, WNOHANG);
        if (waited == child) {
            return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
        if (waited < 0 && errno != EINTR) {
            return -1;
        }
        if (now_ms() >= deadline) {
            break;
        }
        nanosleep(&pause, NULL);
    }
    /* Too long: stop the script itself and reap it. What it started in the
     * background, such as a legacy script's /dev/l, is left running. */
    kill(child, SIGKILL);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    return -2;
}

#ifdef MAINUI_ONION
#include <fcntl.h>
#include <sys/stat.h>

#define MAINUI_DISPLAY_REPAIR_MARKER "/tmp/mainui-display-repair.request"
#define MAINUI_CSC_NODE "/proc/mi_modules/mi_disp/mi_disp0"

static bool csc_present(void)
{
    FILE *file = fopen(MAINUI_CSC_NODE, "r");
    if (!file) {
        return false;
    }
    char line[512];
    bool present = false;
    while (fgets(line, sizeof line, file)) {
        if (strstr(line, "CscMatrix")) {
            present = true;
            break;
        }
    }
    fclose(file);
    return present;
}

/* Prefer the standard RedOnion script location used by DisplayCal.
 * Newer scripts provide --repair; older ones apply saved CSC without options.
 * Keep both paths available without changing RedOnion's runtime. */
typedef enum {
    REPAIR_SCRIPT_NONE,
    REPAIR_SCRIPT_LEGACY,
    REPAIR_SCRIPT_MODERN
} RepairScriptMode;

static RepairScriptMode repair_script(const char *sd, char path[4096])
{
    if (!sd || !*sd) {
        return REPAIR_SCRIPT_NONE;
    }
    static const char *locations[] = {".tmp_update/script/disp_csc_reset.sh",
                                      ".tmp_update/bin/disp_csc_reset.sh"};
    for (unsigned i = 0; i < sizeof locations / sizeof locations[0]; i++) {
        int n = snprintf(path, 4096, "%s/%s", sd, locations[i]);
        if (n <= 0 || n >= 4096) {
            continue;
        }
        FILE *file = fopen(path, "rb");
        if (!file) {
            continue;
        }
        /* Static: 8 KB is too much stack; MainUI checks on one thread. */
        static char chunk[8193];
        size_t count = fread(chunk, 1, sizeof chunk - 1, file);
        fclose(file);
        chunk[count] = 0;
        if (strstr(chunk, "\"$1\" = \"--repair\"")) {
            return REPAIR_SCRIPT_MODERN;
        }
        /* A classic disp_csc_reset.sh can still apply saved CSC settings.
         * It has no --repair argument, so invoke it without one. */
        if (strstr(chunk, "mi_disp0") && strstr(chunk, "csc ")) {
            return REPAIR_SCRIPT_LEGACY;
        }
    }
    return REPAIR_SCRIPT_NONE;
}

bool mainui_display_repair_needed(void)
{
    bool missing = !csc_present();
    fprintf(stderr, "[display-repair] SDK failure: CSC=%s, recovery=%s\n",
            missing ? "missing" : "present", missing ? "eligible" : "not needed");
    return missing;
}

bool mainui_display_repair_script_available(const char *sd)
{
    char path[4096];
    RepairScriptMode mode = repair_script(sd, path);
    fprintf(stderr, "[display-repair] script %s%s%s%s\n", mode ? "found" : "not found/unsupported",
            mode ? ": " : "", mode ? path : "",
            mode == REPAIR_SCRIPT_MODERN   ? " (--repair)"
            : mode == REPAIR_SCRIPT_LEGACY ? " (legacy; no options)"
                                           : "");
    return mode != REPAIR_SCRIPT_NONE;
}

bool mainui_display_repair_request(int selected)
{
    if (selected < 0 || selected > 3) {
        return false;
    }
    int fd = open(MAINUI_DISPLAY_REPAIR_MARKER, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) {
        fprintf(stderr, "[display-repair] cannot create request: %s\n", strerror(errno));
        return false;
    }
    char text[8];
    int n = snprintf(text, sizeof text, "%d\n", selected);
    bool ok = n > 0 && n < (int)sizeof text && write(fd, text, (size_t)n) == n;
    if (close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        unlink(MAINUI_DISPLAY_REPAIR_MARKER);
    }
    return ok;
}

int mainui_display_repair_startup(const char *sd, int *selected)
{
    int fd = open(MAINUI_DISPLAY_REPAIR_MARKER, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        return -1;
    }
    char text[8] = "";
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    /* Consume first, before attempting anything that might fail or block.
     * There is no second attempt or restart loop. */
    unlink(MAINUI_DISPLAY_REPAIR_MARKER);
    if (n != 2 || text[0] < '0' || text[0] > '3' || text[1] != '\n') {
        fprintf(stderr, "[display-repair] invalid one-shot request\n");
        return -1;
    }
    *selected = text[0] - '0';
    char script[4096];
    RepairScriptMode mode = repair_script(sd, script);
    if (mode == REPAIR_SCRIPT_NONE) {
        fprintf(stderr, "[display-repair] script unavailable\n");
        return 0;
    }
    fprintf(stderr, "[display-repair] starting %s%s before SDL\n", script,
            mode == REPAIR_SCRIPT_MODERN ? " --repair" : " (legacy)");
    fflush(stderr);
    long long start = now_ms();
    const char *args[] = {"/bin/sh", script, mode == REPAIR_SCRIPT_MODERN ? "--repair" : NULL,
                          NULL};
    int code = mainui_display_repair_run(args, MAINUI_DISPLAY_REPAIR_TIMEOUT_MS);
    bool script_ok = code == 0;
    bool ok = script_ok && csc_present();
    /* Legacy scripts can start /dev/l in the background. Allow that display
     * process to finish creating the CSC section before re-opening SDL, for
     * up to 3 s and within the same time limit as the script. */
    if (script_ok && !ok && mode == REPAIR_SCRIPT_LEGACY) {
        const struct timespec pause = {0, 100000000L};
        for (int i = 0; i < 30 && !ok && now_ms() - start < MAINUI_DISPLAY_REPAIR_TIMEOUT_MS; i++) {
            nanosleep(&pause, NULL);
            ok = csc_present();
        }
    }
    if (code == -2) {
        fprintf(stderr, "[display-repair] script stopped after %d ms\n",
                MAINUI_DISPLAY_REPAIR_TIMEOUT_MS);
    }
    fprintf(stderr, "[display-repair] exit=%d CSC=%s\n", code, ok ? "ready" : "not restored");
    return ok ? 1 : 0;
}
#else
bool mainui_display_repair_needed(void)
{
    return false;
}

bool mainui_display_repair_script_available(const char *sd)
{
    (void)sd;
    return false;
}

bool mainui_display_repair_request(int selected)
{
    (void)selected;
    return false;
}

int mainui_display_repair_startup(const char *sd, int *selected)
{
    (void)sd;
    (void)selected;
    return -1;
}
#endif
