#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Battery voltage (ADC), charge status and the battery power latch. */

/* Drives the power latch on (keeps the board alive on battery), sets up ADC and charge pin. */
esp_err_t board_battery_init(void);

/* Battery voltage in volts (averaged). Returns ESP_ERR_NOT_SUPPORTED if the ADC is uncalibrated. */
esp_err_t board_battery_voltage(float *volts);

/* 0..100 in Waveshare's 20 % steps (see board_battery.c). */
int board_battery_percent(float volts);

bool board_battery_is_charging(void);

/* Cuts battery power (board stays on while USB powers it). */
void board_battery_power_off(void);
