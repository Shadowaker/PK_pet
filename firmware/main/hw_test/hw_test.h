#pragma once

#include "esp_err.h"

/* Hardware test mode (Kconfig PET_HW_TEST). Needs every board_* module initialised
 * except buttons (hw_test registers its own button handler).
 * Order: colour bars + backlight fade (raw panel), three beeps, then the LVGL test screen
 * with live readouts. Returns once everything is running. */
esp_err_t hw_test_run(void);
