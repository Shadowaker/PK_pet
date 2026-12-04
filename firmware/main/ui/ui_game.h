#pragma once

#include <stdbool.h>
#include "snack_game.h"

/* Full-screen view of the "catch the snack" game (pure LVGL; LVGL task or under the lock). */
typedef void (*ui_game_done_cb_t)(void);

void ui_game_create(ui_game_done_cb_t on_done);   /* on_done: tap on the result screen */
void ui_game_show(bool show);
bool ui_game_is_shown(void);
void ui_game_render(const snack_game_t *g);
