/* SPDX-License-Identifier: GPL-3.0-only */
/* The theme's "dialog" section and the modern dialogs drawn from it.
 *   fixture-modern_dialog parse <theme> <fallback> [sd]
 *     prints the section as read, after a profile's overrides under sd;
 *   fixture-modern_dialog draw <modern theme> <classic theme> <fallback> <out>
 *     checks the drawing, saving each dialog in out as a BMP;
 *   fixture-modern_dialog pinned <modern theme, title.size 40> <fallback> <out>
 *     a title fitted smaller, then a body that tries every smaller size. */
#include "app/render.h"
#include "localization/language.h"
#include "support.h"
#include "ui/drawing.h"
#include "ui/modern_dialog.h"
#include "ui/panels.h"
#include "ui/theme.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static SDL_Surface *screen;
static const char *out;
static const SDL_Color FILL = {40, 80, 120, 0};

static Uint32 pixel(int x, int y)
{
    /* The unused top byte may be anything after a blit. */
    return *((Uint32 *)((Uint8 *)screen->pixels + y * screen->pitch) + x) & 0xffffff;
}

static Uint32 rgb(SDL_Color c)
{
    return SDL_MapRGB(screen->format, c.r, c.g, c.b);
}

static void fill(void)
{
    SDL_FillRect(screen, NULL, rgb(FILL));
}

static void save(const char *name)
{
    char path[4096];
    TEST_PATH(path, "%s/%s.bmp", out, name);
    assert(SDL_SaveBMP(screen, path) == 0);
}

/* The panel drawn over FILL: its box, from the first and last rows and
 * columns that changed; nothing outside it changed. */
static SDL_Rect panel(void)
{
    int left = 640, right = -1, top = 480, bottom = -1;
    for (int y = 0; y < 480; y++) {
        for (int x = 0; x < 640; x++) {
            if (pixel(x, y) != rgb(FILL)) {
                left = x < left ? x : left;
                right = x > right ? x : right;
                top = y < top ? y : top;
                bottom = y > bottom ? y : bottom;
            }
        }
    }
    assert(right >= left && bottom >= top);
    return (SDL_Rect){(Sint16)left, (Sint16)top, (Uint16)(right - left + 1),
                      (Uint16)(bottom - top + 1)};
}

static SDL_Rect draw(MainUITheme *theme, MainUIDialog dialog, const char *name)
{
    fill();
    assert(mainui_draw_modern_dialog(screen, theme, &dialog));
    save(name);
    SDL_Rect box = panel();
    /* Centred; its rounded corners leave the corner pixels as they were. */
    assert(abs(box.x + box.w / 2 - 320) <= 1 && abs(box.y + box.h / 2 - 240) <= 1);
    assert(pixel(box.x, box.y) == rgb(FILL) &&
           pixel(box.x + box.w - 1, box.y + box.h - 1) == rgb(FILL));
    assert(pixel(box.x + 2, box.y + box.h / 2) == rgb(theme->dialog.background));
    return box;
}

static void upper(void)
{
    char shown[128];
    mainui_dialog_upper("Rafraîchir ÿ ı straße αβς жёѓ 1/2 €", shown, sizeof shown);
    assert(!strcmp(shown, "RAFRAÎCHIR Ÿ I STRAßE ΑΒΣ ЖЁЃ 1/2 €"));
    /* Never past the buffer, nor in a character. */
    mainui_dialog_upper("aé", shown, 3);
    assert(!strcmp(shown, "A"));
    mainui_dialog_upper("\xff\xc3", shown, sizeof shown);
    assert(!strcmp(shown, "\xff\xc3"));
}

static void classic(const char *theme_dir, const char *fallback)
{
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    MainUITheme theme;
    assert(mainui_theme_open(&theme, theme_dir, fallback, &config) && !theme.dialog.modern);
    fill();
    mainui_dialog_overlay(screen, &theme);
    assert(pixel(5, 5) == rgb(FILL));
    MainUIDialog dialog = {MAINUI_DIALOG_MESSAGE, "Title", "Body", NULL, NULL};
    assert(!mainui_draw_modern_dialog(screen, &theme, &dialog));
    mainui_draw_confirmation(screen, &theme, 86, 108);
    mainui_draw_message(screen, &theme, "Title", "Body");
    mainui_draw_catalog_loading(screen, &theme, false);
    /* Nothing of the modern renderer is made for a classic theme. */
    assert(!theme.modern_dialog && !theme.dialog.faces[0] && !theme.dialog.faces[2]);
    mainui_theme_close(&theme);
}

static void loading(const char *theme_dir, const char *fallback, bool modern)
{
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    MainUIApp *ui = calloc(1, sizeof *ui);
    assert(ui && mainui_theme_open(&ui->theme, theme_dir, fallback, &config));
    assert(ui->theme.dialog.modern == modern);
    ui->screen = screen;
    ui->catalog_job.thread = (SDL_Thread *)ui;
    ui->catalog_job.generation = 1;
    ui->catalog_job.started_at = SDL_GetTicks() - 1000;
    fill();
    Uint32 once = 0;
    for (int i = 0; i < 3; i++) {
        mainui_draw_job_loading(ui);
        once = i ? once : pixel(5, 5);
        /* Darkened once, however often the job's frame is drawn. */
        assert(pixel(5, 5) == once);
    }
    assert((once != rgb(FILL)) == modern);
    save(modern ? "loading" : "loading-classic");
    atomic_store(&ui->catalog_job.cancel, true);
    mainui_draw_job_loading(ui);
    assert(pixel(5, 5) == once);
    save(modern ? "loading-cancelling" : "loading-classic-cancelling");
    /* Another job keeps another frame, darkened once in its turn. */
    ui->catalog_job.generation = 2;
    fill();
    mainui_draw_job_loading(ui);
    mainui_draw_job_loading(ui);
    assert(pixel(5, 5) == once);
    /* Search's keyboard stays open and repaints the whole screen each frame:
     * each gets the darkening, once, and the panel again. */
    ui->name_input.open = true;
    ui->catalog_job.generation = 3;
    atomic_store(&ui->catalog_job.cancel, false);
    for (int i = 0; i < 2; i++) {
        fill();
        mainui_draw_job_loading(ui);
        assert(pixel(5, 5) == once);
        assert(!modern || pixel(320, 240) != once);
    }
    save(modern ? "loading-keyboard" : "loading-classic-keyboard");
    atomic_store(&ui->catalog_job.cancel, true);
    fill();
    mainui_draw_job_loading(ui);
    assert(pixel(5, 5) == once && (!modern || pixel(320, 240) != once));
    ui->name_input.open = false;
    ui->catalog_job.thread = NULL;
    mainui_draw_job_loading(ui);
    assert(!ui->modern_loading);
    mainui_theme_close(&ui->theme);
    free(ui);
}

static void drawn(const char *theme_dir, const char *fallback)
{
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    MainUITheme theme;
    assert(mainui_theme_open(&theme, theme_dir, fallback, &config) && theme.dialog.modern);
    SDL_Color border = theme.dialog.border;

    /* A confirmation: 500 px, B CANCEL left and A OK right, 220 px each. */
    MainUIDialog confirm = {MAINUI_DIALOG_CONFIRM, "Shutdown",
                            "Are you sure you want to\nturn off your device?", "OK", "CANCEL"};
    SDL_Rect box = draw(&theme, confirm, "confirm");
    assert(box.x == 70 && box.w == 500);
    int row = box.y + box.h - 24 - 46;
    assert(pixel(94, row + 23) == rgb(border) && pixel(94 + 219, row + 23) == rgb(border));
    assert(pixel(326, row + 23) == rgb(border) && pixel(326 + 219, row + 23) == rgb(border));
    assert(pixel(93, row + 23) == rgb(theme.dialog.background));
    /* Drawn again unchanged, from the same panel. */
    SDL_Surface *copy = SDL_ConvertSurface(screen, screen->format, SDL_SWSURFACE);
    fill();
    assert(mainui_draw_modern_dialog(screen, &theme, &confirm));
    assert(!memcmp(copy->pixels, screen->pixels, (size_t)screen->pitch * 480));
    SDL_FreeSurface(copy);

    /* A message is as narrow as its text, with one box: A's picture, CLOSE. */
    box =
        draw(&theme,
             (MainUIDialog){MAINUI_DIALOG_MESSAGE, "Launch unavailable", "No handoff.", NULL, NULL},
             "message");
    assert(box.w >= 268 && box.w < 500);
    /* A notice alone, without a box: 240 px at least. */
    box = draw(&theme, (MainUIDialog){MAINUI_DIALOG_NOTICE, NULL, "Done", NULL, NULL}, "notice");
    assert(box.w == 240);
    /* Long words and paths break between characters, inside the panel. */
    char path[400] = "/mnt/SDCARD/Roms/";
    while (strlen(path) < 160) {
        strcat(path, "Very_Long_Folder_Name/");
    }
    box = draw(&theme, (MainUIDialog){MAINUI_DIALOG_MESSAGE, "Cannot open", path, NULL, NULL},
               "path");
    assert(box.w > 400 && box.w <= 500);
    /* A long title in capitals ends in "...". */
    box = draw(&theme,
               (MainUIDialog){MAINUI_DIALOG_CONFIRM,
                              "A title much too long to fit on one line of the dialog at all",
                              "Body", "OK", "CANCEL"},
               "title");
    assert(box.w == 500);
    /* Long labels shorten inside their boxes. */
    draw(&theme,
         (MainUIDialog){MAINUI_DIALOG_CONFIRM, "Supprimer", "Été à l'île",
                        "CONFIRMER DÉFINITIVEMENT LA SUPPRESSION", "ANNULER L'OPÉRATION EN COURS"},
         "labels");
    /* Eight lines: a long note in the list font. Twelve: the classic. */
    assert(draw(&theme,
                (MainUIDialog){MAINUI_DIALOG_MESSAGE, "Note",
                               "One\nTwo\nThree\nFour\nFive\nSix\nSeven\nEight", NULL, NULL},
                "note")
               .h > 0);
    MainUIDialog twelve = {MAINUI_DIALOG_MESSAGE, "Note", "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12",
                           NULL, NULL};
    fill();
    assert(!mainui_draw_modern_dialog(screen, &theme, &twelve));
    assert(pixel(320, 240) == rgb(FILL));
    mainui_draw_message(screen, &theme, twelve.title, twelve.body);
    assert(pixel(320, 240) != rgb(FILL));
    /* Without A and B pictures, the labels alone. */
    mainui_modern_dialog_free(&theme);
    SDL_Surface *buttons[2] = {theme.buttons[0], theme.buttons[1]};
    theme.buttons[0] = theme.buttons[1] = NULL;
    draw(&theme, confirm, "no-icons");
    theme.buttons[0] = buttons[0];
    theme.buttons[1] = buttons[1];
    mainui_modern_dialog_free(&theme);
    /* The overlay: black at the theme's 66%, over everything. */
    SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 200, 200, 200));
    mainui_dialog_overlay(screen, &theme);
    Uint8 r, g, b;
    SDL_GetRGB(pixel(5, 475), screen->format, &r, &g, &b);
    assert(abs(r - 200 * 87 / 255) <= 2 && r == g && g == b);
    theme.dialog.overlay = 100;
    mainui_modern_dialog_free(&theme);
    SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 200, 200, 200));
    mainui_dialog_overlay(screen, &theme);
    assert(pixel(5, 5) == SDL_MapRGB(screen->format, 0, 0, 0));
    theme.dialog.overlay = 0;
    mainui_modern_dialog_free(&theme);
    SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 200, 200, 200));
    mainui_dialog_overlay(screen, &theme);
    assert(pixel(5, 5) == SDL_MapRGB(screen->format, 200, 200, 200));
    theme.dialog.overlay = 66;
    /* Info's text panel is kept while its text is the same, by the hash its
     * reader made of it as it opened: another app's text, of the same length
     * under the same title, perhaps at the same address, is drawn anew. */
    MainUITextReader text = {0}, same = {0};
    assert(mainui_text_open_text(&text, "First app line one. First app line two."));
    assert(mainui_text_open_text(&same, "First app line one. First app line two."));
    assert(text.hash == same.hash && text.hash);
    mainui_text_close(&same);
    assert(mainui_text_open_text(&same, "First app line one\tFirst app line two."));
    assert(mainui_text_open_text(&text, "First app line one First app line two."));
    assert(text.hash == same.hash); /* as made safe: a tab is a space */
    mainui_text_close(&same);
    assert(mainui_text_open_text(&text, "First app line one. First app line two."));
    uint64_t first_hash = text.hash;
    int page = 0;
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, &page) && page > 1);
    SDL_Surface *first = SDL_ConvertSurface(screen, screen->format, SDL_SWSURFACE);
    assert(mainui_text_open_text(&text, "Other app line one. Other app line two."));
    assert(text.hash != first_hash);
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    SDL_Surface *second = SDL_ConvertSurface(screen, screen->format, SDL_SWSURFACE);
    mainui_modern_dialog_free(&theme);
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(memcmp(first->pixels, second->pixels, (size_t)screen->pitch * 480));
    assert(!memcmp(screen->pixels, second->pixels, (size_t)screen->pitch * 480));
    /* A redraw keeps the panel: the bytes are not read again, so changing
     * one that does not show changes nothing. */
    text.data[text.bytes - 1] = '!';
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(!memcmp(screen->pixels, second->pixels, (size_t)screen->pitch * 480));
    SDL_FreeSurface(first);
    SDL_FreeSurface(second);
    /* A long text pages: each top its own panel, the panel the same size to
     * the last page, and a top past the end moved back to the last page. */
    char long_text[4000] = "";
    for (int i = 0; i < 60; i++) {
        char numbered[64];
        snprintf(numbered, sizeof numbered, "Line %02d of a long description.\n", i);
        strcat(long_text, numbered);
    }
    assert(mainui_text_open_text(&text, long_text));
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, &page) && page > 1);
    SDL_Surface *start = SDL_ConvertSurface(screen, screen->format, SDL_SWSURFACE);
    text.top = 1;
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(text.top == 1 && memcmp(start->pixels, screen->pixels, (size_t)screen->pitch * 480));
    text.top = 1000;
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(text.complete && text.count == 60 && text.top == 60 - page);
    /* Same height: the first and last pages' outlines meet the same rows. */
    for (int y = 0; y < 480; y++) {
        bool first_edge = (((Uint32 *)((Uint8 *)start->pixels + y * start->pitch))[320] &
                           0xffffff) != pixel(5, 5);
        bool last_edge = pixel(320, y) != pixel(5, 5);
        assert(first_edge == last_edge);
    }
    SDL_FreeSurface(start);
    /* Its box's OK is the language set's as it is drawn: a language chosen
     * since, with another OK, draws it anew; back in English, as before. */
    char sd[1024], file[1100];
    snprintf(sd, sizeof sd, "%s-lang", out);
    const char *folders[] = {"", "/miyoo", "/miyoo/app", "/miyoo/app/lang"};
    for (int i = 0; i < 4; i++) {
        snprintf(file, sizeof file, "%s%s", sd, folders[i]);
        mkdir(file, 0755);
    }
    snprintf(file, sizeof file, "%s/system.json", sd);
    FILE *written = fopen(file, "w");
    assert(written && fputs("{\"language\":\"xx.lang\"}", written) >= 0 && !fclose(written));
    snprintf(file, sizeof file, "%s/miyoo/app/lang/xx.lang", sd);
    written = fopen(file, "w");
    assert(written && fputs("{\"lang\":\"Test\",\"46\":\"KLART\"}", written) >= 0 &&
           !fclose(written));
    text.top = 0;
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    SDL_Surface *english = SDL_ConvertSurface(screen, screen->format, SDL_SWSURFACE);
    assert(mainui_language_load(sd, sd) && strcmp(mainui_translate(46, "OK"), "OK"));
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(memcmp(english->pixels, screen->pixels, (size_t)screen->pitch * 480));
    mainui_language_close();
    fill();
    assert(mainui_draw_modern_text(screen, &theme, "Twin", &text, NULL));
    assert(!memcmp(english->pixels, screen->pixels, (size_t)screen->pitch * 480));
    SDL_FreeSurface(english);
    mainui_text_close(&text);
    mainui_theme_close(&theme);
    assert(!theme.modern_dialog);
}

/* The title fits only at 38, so it is drawn in a font of the renderer's
 * own; the six-line body then tries 36 down to 24 before the list font. The
 * title's font must still be open when the title is drawn (run under ASan
 * by tests/integration/case_modern_dialog.py when built so). */
static void pinned(const char *theme_dir, const char *fallback)
{
    MainUIConfig config;
    mainui_config_parse(&config, NULL, NULL, NULL, NULL);
    MainUITheme theme;
    assert(mainui_theme_open(&theme, theme_dir, fallback, &config) && theme.dialog.modern);
    assert(theme.dialog.sizes[MAINUI_DIALOG_TITLE_FONT] == 40);
    TTF_Font *at38 = mainui_theme_dialog_font(&theme, MAINUI_DIALOG_TITLE_FONT, 38);
    assert(at38);
    char title[128] = "", upper[128];
    int wide40 = 0, wide38 = 0;
    for (size_t n = 0; n < sizeof title - 2 && wide40 <= 452; n++) {
        title[n] = n % 5 == 4 ? ' ' : 'a' + (char)(n % 26);
        title[n + 1] = 0;
        mainui_dialog_upper(title, upper, sizeof upper);
        TTF_SizeUTF8(theme.title_font, upper, &wide40, NULL);
        TTF_SizeUTF8(at38, upper, &wide38, NULL);
    }
    TTF_CloseFont(at38);
    assert(wide40 > 452 && wide38 <= 452);
    fill();
    MainUIDialog dialog = {MAINUI_DIALOG_MESSAGE, title, "1\n2\n3\n4\n5\n6", NULL, NULL};
    assert(mainui_draw_modern_dialog(screen, &theme, &dialog));
    save("pinned");
    /* The title, whole, in its color. */
    SDL_Rect box = panel();
    bool titled = false;
    for (int x = box.x; x < box.x + box.w && !titled; x++) {
        for (int y = box.y + 24; y < box.y + 64 && !titled; y++) {
            titled = pixel(x, y) == rgb(theme.dialog.title);
        }
    }
    assert(titled);
    mainui_theme_close(&theme);
}

int main(int argc, char **argv)
{
    assert(SDL_Init(0) == 0 && TTF_Init() == 0);
    if (argc >= 4 && !strcmp(argv[1], "parse")) {
        MainUIConfig config;
        mainui_config_parse(&config, NULL, NULL, NULL, NULL);
        MainUITheme theme;
        assert(mainui_theme_open_sd(&theme, argv[2], argv[3], argc > 4 ? argv[4] : NULL, &config));
        SDL_Color c[] = {theme.dialog.background,
                         theme.dialog.title,
                         theme.dialog.text,
                         theme.dialog.button,
                         theme.dialog.button_background,
                         theme.dialog.border};
        printf("%s", theme.dialog.modern ? "modern" : "classic");
        for (int i = 0; i < 6; i++) {
            printf(" #%02X%02X%02X", c[i].r, c[i].g, c[i].b);
        }
        printf(" %d\n", theme.dialog.overlay);
        mainui_theme_close(&theme);
    }
    else if (argc == 5 && !strcmp(argv[1], "pinned")) {
        out = argv[4];
        screen = SDL_CreateRGBSurface(SDL_SWSURFACE, 640, 480, 32, 0xff0000, 0xff00, 0xff, 0);
        assert(screen);
        pinned(argv[2], argv[3]);
        SDL_FreeSurface(screen);
        puts("A title fitted smaller is drawn in a font still open");
    }
    else if (argc == 6 && !strcmp(argv[1], "draw")) {
        out = argv[5];
        screen = SDL_CreateRGBSurface(SDL_SWSURFACE, 640, 480, 32, 0xff0000, 0xff00, 0xff, 0);
        assert(screen);
        upper();
        classic(argv[3], argv[4]);
        drawn(argv[2], argv[4]);
        loading(argv[2], argv[4], true);
        loading(argv[3], argv[4], false);
        SDL_FreeSurface(screen);
        puts("Modern dialogs drawn as RedOnion's; classic ones untouched");
    }
    else {
        fprintf(stderr, "usage: see tests/test_modern_dialog.c\n");
        return 2;
    }
    TTF_Quit();
    SDL_Quit();
    return 0;
}
