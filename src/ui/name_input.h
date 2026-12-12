/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MAINUI_NAME_INPUT_H
#define MAINUI_NAME_INPUT_H
#include "ui/theme.h"

typedef enum {
    NAME_EDITING,
    NAME_CANCEL,
    NAME_SUBMIT
} MainUINameResult;

/* The single shared keyboard. It owns the theme's keyboard pictures and its
 * rendered text until close. The cursor is a UTF-8 byte boundary; the
 * existing 127-byte limit and caller-side validation are unchanged. */
typedef struct {
    bool open, symbols, secret, all_selected, field_selected;
    bool a_down, shift_down, symbols_down, shift_tapped, select_down, select_combo;
    unsigned shift; /* 0: lower, 1: one-shot, 2: caps lock */
    Uint32 shift_at;
    int selected, title_id, field_offset;
    size_t cursor;
    char text[128], error[160];
    SDL_Surface *normal, *focused, *wide_normal, *wide_focused, *field;
    SDL_Surface *caps, *caps_active, *symbols_icon, *abc, *space, *erase, *accept, *hints[5];
    SDL_Surface *select_button; /* the footer's Select, beside "ALL" */
    SDL_Surface *glyphs[128], *labels[17], *field_text;
    char shown[128]; /* only masked text for a secret field */
} MainUINameInput;

void mainui_name_input_open(MainUINameInput *input, const MainUITheme *theme, int title_id,
                            const char *initial);
void mainui_name_input_close(MainUINameInput *input);
/* Pass raw SDL keys before host action aliases so typing S/X/Y/M stays text. */
MainUINameResult mainui_name_input_key(MainUINameInput *input, const SDL_keysym *key);
void mainui_name_input_release(MainUINameInput *input, SDLKey key);
void mainui_name_input_reset_keys(MainUINameInput *input);
void mainui_name_input_draw(MainUINameInput *input, SDL_Surface *screen, MainUITheme *theme);
#endif
