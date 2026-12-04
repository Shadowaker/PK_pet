#pragma once

#include "esp_err.h"
#include "lvgl.h"

/* LVGL 9 through esp_lvgl_port on the ST7789 + CST816S.
 * Needs board_display_init() and board_touch_init() first.
 * After this, LVGL owns the panel: do not use board_display_draw_blocking() any more.
 * Touch LVGL objects only from LVGL callbacks/timers or between lvgl_port_lock()/unlock(). */
esp_err_t ui_lvgl_init(void);

lv_display_t *ui_lvgl_display(void);
lv_indev_t *ui_lvgl_touch(void);
