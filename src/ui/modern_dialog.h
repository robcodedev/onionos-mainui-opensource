/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_MODERN_DIALOG_H
#define MAINUI_MODERN_DIALOG_H
#include "ui/media_text.h"
#include "ui/theme.h"
#include <stdbool.h>

/* The theme's "dialog": {"style": "modern"} layout, as RedOnion's apps draw
 * their dialogs: a rounded panel 500 px wide (a notice or message as narrow
 * as its text allows, from 240 px), the title in capitals and the text left
 * of it, and the hardware buttons as outlined boxes. Only the look changes:
 * A and B do what they did. */
typedef enum {
    MAINUI_DIALOG_CONFIRM, /* B and its cancel label left, A and its ok label right */
    MAINUI_DIALOG_MESSAGE, /* one box: A and B, CLOSE */
    MAINUI_DIALOG_NOTICE,  /* no box: nothing to press */
    MAINUI_DIALOG_LOADING  /* the body; B and cancel while cancel is set */
} MainUIDialogKind;

typedef struct {
    MainUIDialogKind kind;
    const char *title; /* NULL or "" for none */
    const char *body;  /* "\n" breaks a line */
    const char *ok, *cancel;
} MainUIDialog;

/* The theme asks for modern dialogs. */
static inline bool mainui_dialog_modern(const MainUITheme *theme)
{
    return theme->dialog.modern;
}

/* Black at dialog.overlayopacity over the whole screen, header and footer
 * too, for a modern dialog; nothing for classic or 0. Callers darken a frame
 * once, however often a dialog is drawn on it. */
void mainui_dialog_overlay(SDL_Surface *screen, MainUITheme *theme);

/* Draws dialog centred, as last drawn if nothing in it changed. False,
 * drawing nothing, when its text does not fit even as a long note (the
 * list font, nine lines) or the style is classic: the classic dialog then
 * shows it. */
bool mainui_draw_modern_dialog(SDL_Surface *screen, MainUITheme *theme, const MainUIDialog *dialog);

/* A text as a modern message: the panel at its widest, title in capitals,
 * the text wrapped at the panel's width in the font and size a short
 * message's text has, a page of as many of its lines as fit the screen from
 * text->top (page, if not NULL, set to how many), and the message's box.
 * False, drawing nothing, when the style is classic. */
bool mainui_draw_modern_text(SDL_Surface *screen, MainUITheme *theme, const char *title,
                             MainUITextReader *text, int *page);

/* text in capitals, a UTF-8 character at a time, into out (size bytes):
 * Latin, Greek and Cyrillic letters change, others are copied. */
void mainui_dialog_upper(const char *text, char *out, size_t size);

/* Frees the renderer's resources; mainui_theme_close() calls it. */
void mainui_modern_dialog_free(MainUITheme *theme);
#endif
