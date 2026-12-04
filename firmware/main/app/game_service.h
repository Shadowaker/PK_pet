#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Runs the "catch the snack" mini-game: LVGL timer at ~30 fps in the UI task, tilt from the
 * motion task. When the player taps the result screen, the score goes to the pet service as
 * PET_EV_GAME_OVER. Needs ui_lvgl_init() and input_motion_start(). */
esp_err_t game_service_init(void);

/* Start a round (any task). */
void game_service_begin(void);

bool game_service_is_running(void);
