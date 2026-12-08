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

/* Raw level of the IMU interrupt line (GPIO6 = QMI8658 INT1). */
int board_imu_int_level(void);

/* Wake on Motion (QMI8658C datasheet Rev 0.6, section 9): gyro off, accelerometer in its
 * low-power 21 Hz mode, and INT1 (GPIO6) toggles on every motion above threshold_mg.
 * After enabling, INT1 is low (it would wake a host on HIGH; the pet only uses this mode as the
 * low-power accelerometer, owner 2026-12-08). board_imu_read() still works
 * (accel only, gyro reads 0). Not thread-safe against board_imu_read(): the caller serialises. */
esp_err_t board_imu_wom_enable(uint8_t threshold_mg);
/* Back to the normal configuration (8 g, 512 dps, 125 Hz, both sensors on). */
esp_err_t board_imu_wom_disable(void);
bool board_imu_wom_active(void);
