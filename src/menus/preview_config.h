/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_PREVIEW_CONFIG_H
#define MAINUI_PREVIEW_CONFIG_H
#include <stdbool.h>
#include <stdint.h>

/* .tmp_update/config/preview.json: how a list's cover or video preview is
 * framed, the user's choice whatever the theme:
 *   {"style": "rounded", "radius": 8, "padding": 6, "color": "#000000",
 *    "opacity": 25}
 * "style" "classic" (the default) draws previews as always. "rounded"
 * rounds a cover's corners by radius (0 to 24 px) and draws a rounded,
 * semi-transparent underlay of color (#RRGGBB) at opacity (0 to 100 %)
 * padding px (0 to 16) around a cover or video. A missing or invalid value
 * keeps its default; radius and opacity both 0 is classic. "width", a whole
 * number of px from 160 to 480, whatever the style, gives the preview pane
 * that width, from the screen's right edge: covers fitted within it and
 * 360 px, and the list beside it. Missing or invalid, the pane is as
 * always, by the theme's preview background and 250 px covers.
 * "selectedontop" true draws a game list's selected row over its cover or
 * video, across the whole screen; anything else, as always. "clipselection"
 * true ends the selection bar at the pane while a cover or video shows;
 * anything else keeps the whole row. "valign", "top", "center" or
 * "bottom", places a list's cover or video in the 360 px band; anything
 * else centres it, as always. "enabled" false turns lists' covers and
 * inline videos off, and the rest with them; a full-screen video still
 * plays. Anything else, as always. */
enum {
    MAINUI_VALIGN_CENTER, /* as always */
    MAINUI_VALIGN_TOP,
    MAINUI_VALIGN_BOTTOM
};

typedef struct {
    bool rounded; /* "rounded", with corners, an underlay or both */
    int radius, padding, opacity;
    uint8_t red, green, blue;
    int width;            /* the pane's width, 160 to 480; 0 as always */
    bool selected_on_top; /* "selectedontop": true */
    bool clip_selection;  /* "clipselection": true */
    uint8_t valign;       /* "valign": MAINUI_VALIGN_* */
    bool disabled;        /* "enabled": false; zero, previews on */
} MainUIPreviewStyle;

/* Parse text (NULL: the defaults). False, with the defaults, when it is not
 * a JSON object. */
bool mainui_preview_style_parse(MainUIPreviewStyle *style, const char *text);
/* Read directory/preview.json; a malformed file logs one line. Never fails:
 * missing or unreadable is classic. */
void mainui_preview_style_load(MainUIPreviewStyle *style, const char *directory);
#endif
