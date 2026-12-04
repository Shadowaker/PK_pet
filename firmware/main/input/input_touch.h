#pragma once

#include "esp_err.h"
#include "gesture.h"

/* Touch gestures on the face (touches on the bare screen, not on menus or panels).
 * The callback runs in the LVGL task: keep it short (post an event). Needs ui_lvgl_init(). */
typedef void (*input_touch_cb_t)(gesture_t g);

esp_err_t input_touch_start(input_touch_cb_t cb);
