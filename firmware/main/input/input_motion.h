#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "motion.h"

/* Motion events from the IMU (50 Hz task on core 1). Needs board_imu_init() and a saved motion
 * calibration (else motion stays off: we don't guess the axes). Callback runs in that task. */
typedef void (*input_motion_cb_t)(motion_event_t e);

esp_err_t input_motion_start(input_motion_cb_t cb);

/* True once motion runs (a calibration was found). */
bool input_motion_available(void);

/* Latest screen-frame accel X in g (+ = left edge down). 0 when motion is off. Any task. */
float input_motion_tilt_x(void);
