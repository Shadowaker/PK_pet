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

/* Backlight setting 10..100 %, saved to NVS ("screen"/"bright2"); power_screen_init's value is
 * the default until one is saved. The setting is scaled: 100 % = POWER_SCREEN_MAX_HW_PCT of the
 * real backlight (battery saving, owner 2026-12-08; see README "Power and battery"). */
#define POWER_SCREEN_MAX_HW_PCT 80
#define POWER_SCREEN_DEFAULT_PCT 44     /* x 0.8 = 35 % real backlight */
static inline int power_screen_hw_pct(int setting_pct)
{
    return (setting_pct * POWER_SCREEN_MAX_HW_PCT + 50) / 100;
}
void power_screen_set_brightness(int percent);
int power_screen_get_brightness(void);

/* Dimmed = a quarter of the real backlight level (at least 5 %); not saved. */
void power_screen_dim(bool dim);
