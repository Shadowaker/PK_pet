#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Screen on/off to save battery: backlight off, ST7789 asleep, LVGL paused (nothing renders,
 * touch is ignored). Turning on restores everything where it was.
 * Called from the pet task (which first animates Mochi dozing off). Blocks ~100-200 ms.
 * Needs board_display_init() and ui_lvgl_init() first. */
esp_err_t power_screen_init(uint8_t brightness_percent);

void power_screen_set(bool on);
bool power_screen_is_on(void);
