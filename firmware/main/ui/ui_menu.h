#pragma once

#include <stdbool.h>
#include "lvgl.h"

/* Action menu that slides up over the face (pure LVGL; LVGL task or under the lock). */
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
bool ui_menu_is_open(void);
