#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "motion_cal.h"

/* Motion calibration in NVS (namespace "motion", key "cal"). Needs nvs_flash_init(). */
bool motion_store_load(motion_cal_t *cal);
esp_err_t motion_store_save(const motion_cal_t *cal);
void motion_store_log(const motion_cal_t *cal);
