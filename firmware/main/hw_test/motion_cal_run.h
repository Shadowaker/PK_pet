#pragma once

#include "esp_err.h"

/* Guided motion calibration (Kconfig PET_IMU_CAL): on-screen steps, each confirmed with a tap,
 * result saved to NVS. Needs board_imu_init(), ui_lvgl_init() and nvs_flash_init(). Blocks. */
esp_err_t motion_cal_run(void);
