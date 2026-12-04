#pragma once

#include "esp_err.h"

/* Hardware self-tests that show results on the board (Phase 1 hw_test mode grows from here). */

/* Colour bars + orientation marker, then a backlight fade. Needs board_display_init(). */
esp_err_t hw_test_display(void);

/* Runs forever: draws a magenta dot under the finger and logs press/move/release. */
void hw_test_touch(void);
