#pragma once

#include "esp_err.h"
#include "board_buttons.h"

/* Hardware self-tests that show results on the board (Phase 1 hw_test mode grows from here). */

/* Colour bars + orientation marker, then a backlight fade. Needs board_display_init(). */
esp_err_t hw_test_display(void);

/* Runs forever: draws a magenta dot under the finger and logs press/move/release. */
void hw_test_touch(void);

/* Three rising beeps on the speaker. Needs board_audio_init(). */
esp_err_t hw_test_beep(void);

/* Start a task that shows the mic level as a bar in the bottom band and logs it. */
esp_err_t hw_test_mic_meter_start(void);

/* Start a task that logs IMU (accel g, gyro dps, temp, INT line) and battery once a second. */
esp_err_t hw_test_sensors_start(void);

/* Button handler for board_buttons_init(): logs every event; PLUS click steps the backlight. */
void hw_test_on_button(board_btn_id_t id, board_btn_event_t ev, void *ctx);
