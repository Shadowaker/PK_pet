#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

/* Shared I2C bus (touch, audio codec + ADC, IMU, RTC). Pins in board_pins.h. */
esp_err_t board_i2c_init(void);

/* Bus handle for drivers that add their own device. NULL before board_i2c_init(). */
i2c_master_bus_handle_t board_i2c_bus(void);

/* Probe every 7-bit address and log what answers. Returns the number of devices found. */
int board_i2c_scan(void);
