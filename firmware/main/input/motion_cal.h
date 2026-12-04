#pragma once

/* IMU orientation and gyro offset, worked out from a guided calibration. Pure C (host tests).
 *
 * Screen frame: +X = towards the screen's right edge, +Y = towards its bottom edge,
 * +Z = out of the screen towards the viewer. At rest the accelerometer reads +1 g pointing UP
 * (away from the ground), which is what the calibration steps rely on. */

#include <stdbool.h>
#include <stdint.h>

#define MOTION_CAL_VERSION 1

typedef struct {
    uint16_t version;
    int8_t axis[3];        /* screen X/Y/Z <- sensor axis index (0..2) */
    int8_t sign[3];        /* ... times +1 or -1 */
    float gyro_bias[3];    /* sensor frame, deg/s, subtract before use */
    float g_scale;         /* 1 / measured gravity magnitude (sensor reads ~1.1 g at rest) */
} motion_cal_t;

/* Accelerometer readings (sensor frame, g) averaged while the board rested:
 *   flat:    lying flat, screen up            -> "up" is screen +Z
 *   upright: standing, screen's top edge up   -> "up" is screen -Y
 *   left:    on its left edge (left side down)-> "up" is screen +X
 * Returns false if the three don't point along three different axes. */
bool motion_cal_compute(motion_cal_t *cal, const float flat[3], const float upright[3], const float left[3],
                        const float gyro_rest[3]);

/* Sensor-frame vector -> screen frame (applies axis map; for accel also gravity scale). */
void motion_cal_accel_to_screen(const motion_cal_t *cal, const float in[3], float out[3]);
void motion_cal_gyro_to_screen(const motion_cal_t *cal, const float in[3], float out[3]);
