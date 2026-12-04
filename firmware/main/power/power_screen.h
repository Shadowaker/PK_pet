#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Screen on/off to save battery: backlight off, ST7789 asleep, LVGL paused (nothing renders,
 * touch is ignored). Waking restores everything where it was.
 * Needs board_display_init() and ui_lvgl_init() first. */
esp_err_t power_screen_init(uint8_t brightness_percent);

/* Safe from any task or callback (does the work in its own task). */
void power_screen_toggle(void);

bool power_screen_is_on(void);
