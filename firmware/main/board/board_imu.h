#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* QMI8658 6-axis IMU on the shared I2C bus. Needs board_i2c_init() first. */
typedef struct {
    float ax, ay, az;   /* acceleration, g */
    float gx, gy, gz;   /* rotation, degrees/s */
    float temp_c;       /* chip temperature */
} board_imu_sample_t;

esp_err_t board_imu_init(void);
esp_err_t board_imu_read(board_imu_sample_t *out);

/* Raw level of the IMU interrupt line (GPIO6). The chip's interrupt sources are not
 * configured yet (needs the QMI8658 datasheet; done when motion events are added). */
int board_imu_int_level(void);
