/* SPDX-License-Identifier: GPL-3.0-only */
#include "menus/preview_config.h"
#include "cJSON.h"
#include "platform/files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An integer from low to high, else fallback. */
static int number(const cJSON *object, const char *name, int low, int high, int fallback)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    /* In range first, which also rules out NaN and infinities: only then is
     * converting to int defined. */
    if (!cJSON_IsNumber(item) || !(item->valuedouble >= low && item->valuedouble <= high) ||
        item->valuedouble != (double)(int)item->valuedouble) {
        return fallback;
    }
    return (int)item->valuedouble;
}

static int hex(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

bool mainui_preview_style_parse(MainUIPreviewStyle *style, const char *text)
{
    *style = (MainUIPreviewStyle){.radius = 8, .padding = 6, .opacity = 25};
    if (!text) {
        return true;
    }
    cJSON *root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    const cJSON *kind = cJSON_GetObjectItemCaseSensitive(root, "style");
    bool rounded = cJSON_IsString(kind) && !strcmp(kind->valuestring, "rounded");
    style->radius = number(root, "radius", 0, 24, 8);
    style->padding = number(root, "padding", 0, 16, 6);
    style->opacity = number(root, "opacity", 0, 100, 25);
    style->width = number(root, "width", 160, 480, 0);
    style->selected_on_top = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "selectedontop"));
    style->clip_selection = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "clipselection"));
    style->disabled = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "enabled"));
    const cJSON *valign = cJSON_GetObjectItemCaseSensitive(root, "valign");
    if (cJSON_IsString(valign)) {
        style->valign = !strcmp(valign->valuestring, "top")      ? MAINUI_VALIGN_TOP
                        : !strcmp(valign->valuestring, "bottom") ? MAINUI_VALIGN_BOTTOM
                                                                 : MAINUI_VALIGN_CENTER;
    }
    const cJSON *color = cJSON_GetObjectItemCaseSensitive(root, "color");
    if (cJSON_IsString(color) && strlen(color->valuestring) == 7 && color->valuestring[0] == '#') {
        int digits[6];
        bool valid = true;
        for (int i = 0; i < 6; i++) {
            digits[i] = hex(color->valuestring[1 + i]);
            valid = valid && digits[i] >= 0;
        }
        if (valid) {
            style->red = (uint8_t)(digits[0] * 16 + digits[1]);
            style->green = (uint8_t)(digits[2] * 16 + digits[3]);
            style->blue = (uint8_t)(digits[4] * 16 + digits[5]);
        }
    }
    style->rounded = rounded && (style->radius > 0 || style->opacity > 0);
    cJSON_Delete(root);
    return true;
}

void mainui_preview_style_load(MainUIPreviewStyle *style, const char *directory)
{
    char path[4096];
    int n = directory ? snprintf(path, sizeof path, "%s/preview.json", directory) : -1;
    char *text = n > 0 && n < (int)sizeof path ? mainui_read_text(path, 64 * 1024) : NULL;
    if (!mainui_preview_style_parse(style, text)) {
        fprintf(stderr, "[menu] %s is not a JSON object; previews stay classic\n", path);
    }
    free(text);
}
