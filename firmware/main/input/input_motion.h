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

/* Low power (screen off, board about to sleep): the IMU goes into its wake-on-motion mode
 * (low-power accel only, gyro off) and the 50 Hz sampling stops. Off: normal sampling again (~100 ms to settle).
 * Works without a calibration too (the IMU then just saves power). Pet task only. */
esp_err_t input_motion_set_low_power(bool on);
bool input_motion_low_power(void);

/* In low power: take one accel sample and run the detector on it (gyro counts as 0), so
 * "lying flat" keeps working across sleeps. Events go to the callback as usual. Pet task only. */
void input_motion_poll(void);

/* Latest screen-frame accel X in g (+ = left edge down). 0 when motion is off. Any task. */
float input_motion_tilt_x(void);
