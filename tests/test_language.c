/* SPDX-License-Identifier: GPL-3.0-only */
#include "localization/language.h"
#include "platform/system_config.h"
#include "ui/panels.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* A confirmation's title and body, as drawn, against title and body. */
static void confirmation(int title_id, int body_id, const char *title, const char *body)
{
    const char *got_title, *got_body;
    mainui_confirmation_texts(title_id, body_id, &got_title, &got_body);
    assert(!strcmp(got_title, title) && !strcmp(got_body, body));
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    assert(!strcmp(mainui_translate(15, "Settings"), "Settings"));
    /* Without a language, each confirmation's own English: Delete ROM's is
     * never Shutdown's. */
    const char *delete_title = "Delete game from SD card?",
               *delete_body = "Confirm that you want to delete\nthis game from your SD card.",
               *shutdown_title = "Shutdown",
               *shutdown_body = "Are you sure you want to\nturn off your device?";
    confirmation(116, 117, delete_title, delete_body);
    confirmation(86, 108, shutdown_title, shutdown_body);
    MainUILanguages list = {0};
    assert(mainui_languages_open(&list, argv[1], argv[2]));
    assert(list.count == 1);
    assert(!strcmp(list.entries[0].name, "Custom test"));
    assert(mainui_language_select(&list, argv[1]));
    assert(!strcmp(mainui_translate(15, "Settings"), "Custom settings"));
    assert(!strcmp(mainui_translate(407, "Tweaks"), "Custom tweaks"));
    assert(!strcmp(mainui_translate(9999, "fallback"), "fallback"));
    /* Blanked by Onion's hidden labels: the built-in English instead. */
    assert(!strcmp(mainui_translate(16, "Built-in"), "Built-in"));
    assert(!strcmp(mainui_translate(17, "Built-in"), "Built-in"));
    assert(!strcmp(mainui_translate(18, "Built-in"), "Built-in"));
    assert(!strcmp(mainui_translate(19, "x"), " Spaced "));
    /* Delete ROM's title only spaces and its body translated, then each in
     * turn: each falls back alone, to its own English, never Shutdown's;
     * Shutdown's, missing and empty, its own. */
    confirmation(116, 117, delete_title, "Custom delete body");
    confirmation(86, 108, shutdown_title, shutdown_body);
    /* Both translated: both shown. */
    confirmation(77, 78, "Custom clear", "Custom clear body");
    cJSON *saved = mainui_system_read(argv[1]);
    assert(!strcmp(cJSON_GetObjectItemCaseSensitive(saved, "language")->valuestring, "en.lang"));
    assert(cJSON_GetObjectItemCaseSensitive(saved, "preserve")->valueint == 123);
    cJSON_Delete(saved);
    mainui_languages_close(&list);
    mainui_language_close();
    assert(!strcmp(mainui_translate(15, "Settings"), "Settings"));
    puts("On-demand language, custom IDs, fallback and settings preservation passed");
    return 0;
}
