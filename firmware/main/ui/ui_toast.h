#pragma once

#include <stdint.h>

/* A short message at the bottom of the screen (pure LVGL; LVGL task or under the lock). */
void ui_toast_show(const char *text, uint32_t ms);
