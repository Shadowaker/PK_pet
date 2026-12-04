#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

/* ST7789 240x240 over SPI, plus LEDC backlight. Pins and settings in board_pins.h. */

/* Bring up SPI bus, panel IO and panel. Backlight stays off until board_display_set_brightness(). */
esp_err_t board_display_init(void);

esp_lcd_panel_handle_t board_display_panel(void);
esp_lcd_panel_io_handle_t board_display_io(void);

/* Backlight 0..100 %. */
esp_err_t board_display_set_brightness(uint8_t percent);
uint8_t board_display_get_brightness(void);

/* Blocking draw of an RGB565 area (x1/y1 exclusive), pixels already byte-swapped for the panel
 * (see board_display_rgb565). For tests only: esp_lvgl_port installs its own completion callback,
 * after which this must not be used. */
esp_err_t board_display_draw_blocking(int x0, int y0, int x1, int y1, const uint16_t *pixels);

/* 8-bit R,G,B to the RGB565 word the panel expects (big-endian on the wire). */
static inline uint16_t board_display_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((c >> 8) | (c << 8));
}
