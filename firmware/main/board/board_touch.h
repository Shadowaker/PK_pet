#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_lcd_touch.h"

/* CST816S capacitive touch on the shared I2C bus. Needs board_i2c_init() first. */
esp_err_t board_touch_init(void);

esp_lcd_touch_handle_t board_touch_handle(void);

/* Read the controller now. Returns true and fills x/y (screen pixels) while a finger is down. */
bool board_touch_read(uint16_t *x, uint16_t *y);

/* Block until the touch interrupt fires or timeout_ms passes. Returns true on interrupt. */
bool board_touch_wait(uint32_t timeout_ms);

/* Number of touch interrupts seen since boot. Keeps counting while the screen is off, so it
 * can wake the screen on a tap. */
uint32_t board_touch_irq_count(void);

/* Call after another component (esp_lvgl_port) installed its own touch interrupt handler:
 * our counter runs first, then that handler, unchanged. */
esp_err_t board_touch_chain_irq(void);
