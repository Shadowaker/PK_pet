#include "motion_cal.h"

#include <math.h>
#include <string.h>

/* Index of the strongest component and its sign. */
static int dominant(const float v[3], int *sign)
{
    int best = 0;
    for (int i = 1; i < 3; i++) {
        if (fabsf(v[i]) > fabsf(v[best])) {
            best = i;
        }
    }
    *sign = v[best] >= 0.0f ? 1 : -1;
    return best;
}

bool motion_cal_compute(motion_cal_t *cal, const float flat[3], const float upright[3], const float left[3],
                        const float gyro_rest[3])
{
    memset(cal, 0, sizeof(*cal));
    cal->version = MOTION_CAL_VERSION;
    int s;
    /* "up" readings: left -> +X, upright -> -Y, flat -> +Z */
    cal->axis[0] = (int8_t)dominant(left, &s);
    cal->sign[0] = (int8_t)s;
    cal->axis[1] = (int8_t)dominant(upright, &s);
    cal->sign[1] = (int8_t)-s;
    cal->axis[2] = (int8_t)dominant(flat, &s);
    cal->sign[2] = (int8_t)s;
    if (cal->axis[0] == cal->axis[1] || cal->axis[1] == cal->axis[2] || cal->axis[0] == cal->axis[2]) {
        return false;
    }
    const float g = (fabsf(flat[cal->axis[2]]) + fabsf(upright[cal->axis[1]]) + fabsf(left[cal->axis[0]])) / 3.0f;
    cal->g_scale = g > 0.5f ? 1.0f / g : 1.0f;
    for (int i = 0; i < 3; i++) {
        cal->gyro_bias[i] = gyro_rest[i];
    }
    return true;
}

void motion_cal_accel_to_screen(const motion_cal_t *cal, const float in[3], float out[3])
{
    for (int i = 0; i < 3; i++) {
        out[i] = (float)cal->sign[i] * in[cal->axis[i]] * cal->g_scale;
    }
}

void motion_cal_gyro_to_screen(const motion_cal_t *cal, const float in[3], float out[3])
{
    for (int i = 0; i < 3; i++) {
        out[i] = (float)cal->sign[i] * (in[cal->axis[i]] - cal->gyro_bias[cal->axis[i]]);
    }
}
