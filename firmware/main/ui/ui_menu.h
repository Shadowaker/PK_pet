#pragma once

#include <stdbool.h>
#include "lvgl.h"

/* Full-screen action menu that slides up over the face: two pages of 2 x 2 tiles, swipe
 * left/right between them, swipe down closes (pure LVGL; LVGL task or under the lock).
 * Page 1: Feed, Play, Clean, Sleep. Page 2: Game, Medicine, Stats, Settings. */
typedef enum {
    UI_MENU_FEED,
    UI_MENU_PLAY,
    UI_MENU_GAME,
    UI_MENU_CLEAN,
    UI_MENU_MEDICINE,
    UI_MENU_SLEEP,   /* shows "Wake" when the pet is asleep */
    UI_MENU_STATS,
    UI_MENU_SETTINGS,
    UI_MENU_CLOSED,  /* closed by a swipe down on the menu */
    UI_MENU_COUNT,
} ui_menu_item_t;

typedef void (*ui_menu_cb_t)(ui_menu_item_t item);

void ui_menu_create(ui_menu_cb_t cb);
void ui_menu_open(bool pet_asleep);
void ui_menu_close(void);
void ui_menu_set_page(int page);   /* 0..1, without animation (opening always shows page 0) */
bool ui_menu_is_open(void);
