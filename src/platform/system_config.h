/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_SYSTEM_CONFIG_H
#define MAINUI_SYSTEM_CONFIG_H
#include "cJSON.h"
#include <stdbool.h>
/* Preserve unknown system.json members. Failed saves leave the old file intact. */
/* Caller owns the object. A missing file yields an empty object; malformed or
 * unreadable input returns NULL, so it cannot be overwritten as an empty file. */
cJSON *mainui_system_read(const char *sd);

/* What X or Y on a game does, from its shortcut in .tmp_update/config/
 * keymap.json (mainui_button_x, mainui_button_y), which keymon reads too
 * (Tweaks: Button shortcuts > MainUI: X button, Y button). */
typedef enum {
    MAINUI_SHORTCUT_NONE,         /* no shortcut: no file, no text value; X is B, Y is A */
    MAINUI_SHORTCUT_GAME_OPTIONS, /* "glo": Onion's Game List Options */
    MAINUI_SHORTCUT_FAVORITE,     /* "fav": add the game to Favorites or remove it */
    MAINUI_SHORTCUT_KEYMON,       /* keymon's (an app or tool) or unknown: the file
                                   * cannot be read or parsed, or another value */
    MAINUI_SHORTCUT_DISABLED      /* false or "disable": the button does nothing in
                                   * MainUI, but on the on-screen keyboard */
} MainUIShortcut;

/* button is 'X' or 'Y'. `why` (when not NULL) says why for
 * MAINUI_SHORTCUT_KEYMON. */
MainUIShortcut mainui_button_shortcut(const char *sd, char button, char why[160]);
bool mainui_system_write(const char *sd, const char *key, const cJSON *value);
/* Numeric values also go to the live copy keymon keeps (the monitor), before
 * the file, since keymon writes that copy back to the file. When the file
 * cannot be replaced, the save fails and the live values it changed are put
 * back, unless something else changed them meanwhile. Nothing that can fail
 * without side effects is left until after the live values change. */
bool mainui_system_patch(const char *sd, const cJSON *values);

typedef enum {
    MAINUI_SETTINGS_SAVED,     /* the file was replaced (perhaps not flushed) */
    MAINUI_SETTINGS_NOT_SAVED, /* nothing changed: the old values are in effect */
    MAINUI_SETTINGS_PARTLY     /* not saved, but a live value could not be put
                                * back or was changed meanwhile: it may differ
                                * from the file; read it with
                                * mainui_system_live_value() */
} MainUISettingsResult;

MainUISettingsResult mainui_system_patch_result(const char *sd, const cJSON *values);
MainUISettingsResult mainui_system_write_result(const char *sd, const char *key,
                                                const cJSON *value);
/* The live value of `key` (keymon's copy); false when none is kept. */
bool mainui_system_live_value(const char *sd, const char *key, int *value);

/* The live copy: get is false for a key it does not keep or cannot read; set
 * is true for a key it does not keep, and only when a kept value was
 * confirmed. NULL restores the default: keymon on the device's own card. */
typedef struct {
    bool (*get)(void *context, const char *key, int *value);
    bool (*set)(void *context, const char *key, int value);
    void *context;
} MainUISettingsMonitor;

void mainui_system_set_monitor(const MainUISettingsMonitor *monitor);
/* Stock hands system.json's "keymap" to the button driver when it starts
 * (mainui_keymap_apply); the driver then remaps the buttons for every
 * program reading them. The value to hand over: the configured string when
 * it is eight comma-separated names from the default, otherwise stock's
 * default "L2,L,R2,R,X,A,B,Y". Stock writes any string unchecked; a bad one
 * could leave the buttons unusable until MainUI starts again. */
#define MAINUI_DEFAULT_KEYMAP "L2,L,R2,R,X,A,B,Y"
const char *mainui_keymap_value(const cJSON *settings);
/* Write that value for the system.json of `sd` to `target`, the driver's
 * button_config parameter on the device. False when it cannot be written. */
bool mainui_keymap_apply(const char *sd, const char *target);
/* Stock MainUI fills keymon's live copy from system.json on every start
 * (mainui_device_settings_load): the value it writes for `key` (vol,
 * brightness, mute, bgmvol, hibernate, lumination, hue, saturation,
 * contrast, audiofix). A number is taken as it is, except that lumination,
 * hue, saturation and contrast must be 0 to 20; otherwise stock's default,
 * lumination's for `model` (mainui_system_default_lumination). */
int mainui_system_monitor_value(const cJSON *settings, const char *key, int model);
/* Lumination without a value in system.json, as Onion sets it: 10 on the
 * Mini+ (354) and Mini Flip (285), 7 on the Mini (283) and any other model.
 * Brightness 7 and hue, saturation and contrast 10 are the same on all. */
int mainui_system_default_lumination(int model);
/* The saved Wi-Fi switch in system.json: 1 on, 0 off, -1 for no value or
 * another one. */
int mainui_system_wifi(const cJSON *settings);
/* system.json exists but its content cannot be used (not a JSON object, NUL
 * bytes, too large), as opposed to missing, blank or an I/O error. Nothing
 * resets or rewrites it: it holds settings other programs share. */
bool mainui_system_damaged(const char *sd);
#endif
