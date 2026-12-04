#include "hw_test.h"
#include "board_display.h"
#include "board_touch.h"
#include "board_pins.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "hw_test";

#define BAND_H   (BOARD_LCD_V_RES / 6)  /* 6 bands of 40 px */
#define MARK_SZ  30                     /* yellow square in the top-left corner */

/* Pixel colour for (x, band row) of the test pattern. */
static uint16_t pattern_pixel(int band, int x, int y)
{
    if (x < MARK_SZ && band == 0 && y < MARK_SZ) {
        return board_display_rgb565(255, 255, 0);           /* yellow: top-left marker */
    }
    switch (band) {
    case 0:  return board_display_rgb565(255, 0, 0);        /* red */
    case 1:  return board_display_rgb565(0, 255, 0);        /* green */
    case 2:  return board_display_rgb565(0, 0, 255);        /* blue */
    case 3:  return board_display_rgb565(255, 255, 255);    /* white */
    case 4: {                                                /* grey ramp: black left -> white right */
        uint8_t v = (uint8_t)(x * 255 / (BOARD_LCD_H_RES - 1));
        return board_display_rgb565(v, v, v);
    }
    default: return board_display_rgb565(0, 0, 0);          /* black */
    }
}

esp_err_t hw_test_display(void)
{
    const size_t band_px = (size_t)BOARD_LCD_H_RES * BAND_H;
    uint16_t *buf = heap_caps_malloc(band_px * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_OK;
    for (int band = 0; band < 6 && err == ESP_OK; band++) {
        for (int y = 0; y < BAND_H; y++) {
            for (int x = 0; x < BOARD_LCD_H_RES; x++) {
                buf[y * BOARD_LCD_H_RES + x] = pattern_pixel(band, x, y);
            }
        }
        err = board_display_draw_blocking(0, band * BAND_H, BOARD_LCD_H_RES, (band + 1) * BAND_H, buf);
    }
    heap_caps_free(buf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "draw failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "pattern drawn: red(+yellow square top-left), green, blue, white, grey ramp, black");

    /* Backlight: on, then two slow fades down and back up, then stay at 80 %. */
    board_display_set_brightness(100);
    vTaskDelay(pdMS_TO_TICKS(1500));
    for (int round = 0; round < 2; round++) {
        ESP_LOGI(TAG, "backlight fade %d", round + 1);
        for (int p = 100; p >= 5; p -= 5) {
            board_display_set_brightness((uint8_t)p);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        for (int p = 5; p <= 100; p += 5) {
            board_display_set_brightness((uint8_t)p);
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
    board_display_set_brightness(80);
    ESP_LOGI(TAG, "backlight at 80%%");
    return ESP_OK;
}

#define DOT 6

static void draw_dot(uint16_t x, uint16_t y)
{
    static DMA_ATTR uint16_t dot[DOT * DOT];
    const uint16_t magenta = board_display_rgb565(255, 0, 255);
    for (int i = 0; i < DOT * DOT; i++) {
        dot[i] = magenta;
    }
    int x0 = x - DOT / 2;
    int y0 = y - DOT / 2;
    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x0 > BOARD_LCD_H_RES - DOT) {
        x0 = BOARD_LCD_H_RES - DOT;
    }
    if (y0 > BOARD_LCD_V_RES - DOT) {
        y0 = BOARD_LCD_V_RES - DOT;
    }
    board_display_draw_blocking(x0, y0, x0 + DOT, y0 + DOT, dot);
}

void hw_test_touch(void)
{
    ESP_LOGI(TAG, "touch test: draw on the screen");
    bool was_down = false;
    uint16_t x = 0;
    uint16_t y = 0;
    TickType_t last_log = 0;

    for (;;) {
        /* Wake on the touch interrupt, or every 50 ms to notice a release. */
        board_touch_wait(50);
        bool down = board_touch_read(&x, &y);
        if (down) {
            draw_dot(x, y);
            TickType_t now = xTaskGetTickCount();
            if (!was_down) {
                ESP_LOGI(TAG, "press   x=%3u y=%3u", x, y);
                last_log = now;
            } else if (now - last_log >= pdMS_TO_TICKS(250)) {
                ESP_LOGI(TAG, "move    x=%3u y=%3u", x, y);
                last_log = now;
            }
        } else if (was_down) {
            ESP_LOGI(TAG, "release x=%3u y=%3u  (touch interrupts so far: %lu)", x, y,
                     (unsigned long)board_touch_irq_count());
        }
        was_down = down;
    }
}
