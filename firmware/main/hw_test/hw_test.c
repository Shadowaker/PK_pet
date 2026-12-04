#include "hw_test.h"
#include "board_audio.h"
#include "board_battery.h"
#include "board_display.h"
#include "board_imu.h"
#include "board_touch.h"
#include "board_pins.h"

#include <math.h>
#include <stdlib.h>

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

/* ------------------------------------------------------------------ audio */

#define BEEP_MS      250
#define BEEP_VOLUME  50

esp_err_t hw_test_beep(void)
{
    const int n = BOARD_AUDIO_SAMPLE_RATE * BEEP_MS / 1000;
    int16_t *pcm = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    if (pcm == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const float freqs[] = { 523.25f, 659.25f, 783.99f }; /* C5, E5, G5 */
    esp_err_t err = board_audio_set_volume(BEEP_VOLUME);
    for (size_t f = 0; f < sizeof(freqs) / sizeof(freqs[0]) && err == ESP_OK; f++) {
        for (int i = 0; i < n; i++) {
            /* 10 ms fade in/out so the beeps don't click */
            float env = 1.0f;
            const int fade = BOARD_AUDIO_SAMPLE_RATE / 100;
            if (i < fade) {
                env = (float)i / fade;
            } else if (i > n - fade) {
                env = (float)(n - i) / fade;
            }
            pcm[i] = (int16_t)(12000.0f * env * sinf(2.0f * (float)M_PI * freqs[f] * i / BOARD_AUDIO_SAMPLE_RATE));
        }
        ESP_LOGI(TAG, "beep %.0f Hz", freqs[f]);
        err = board_audio_write(pcm, n * sizeof(int16_t));
    }
    heap_caps_free(pcm);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "beep failed");
    }
    return err;
}

#define METER_CHUNK   (BOARD_AUDIO_SAMPLE_RATE / 10)   /* 100 ms of samples */
#define METER_Y0      208
#define METER_H       24
#define METER_MIN_DB  (-70.0f)

static void draw_meter(float dbfs)
{
    static DMA_ATTR uint16_t row[BOARD_LCD_H_RES * METER_H];
    float frac = (dbfs - METER_MIN_DB) / -METER_MIN_DB;
    if (frac < 0.0f) {
        frac = 0.0f;
    } else if (frac > 1.0f) {
        frac = 1.0f;
    }
    const int w = (int)(frac * BOARD_LCD_H_RES);
    const uint16_t on = board_display_rgb565(0, 220, 0);
    const uint16_t off = board_display_rgb565(0, 0, 0);
    for (int y = 0; y < METER_H; y++) {
        for (int x = 0; x < BOARD_LCD_H_RES; x++) {
            row[y * BOARD_LCD_H_RES + x] = x < w ? on : off;
        }
    }
    board_display_draw_blocking(0, METER_Y0, BOARD_LCD_H_RES, METER_Y0 + METER_H, row);
}

static void mic_meter_task(void *arg)
{
    (void)arg;
    int16_t *buf = heap_caps_malloc(METER_CHUNK * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    if (buf == NULL) {
        ESP_LOGE(TAG, "mic meter: no memory");
        vTaskDelete(NULL);
        return;
    }
    int tick = 0;
    for (;;) {
        if (board_audio_read(buf, METER_CHUNK * sizeof(int16_t)) != ESP_OK) {
            ESP_LOGE(TAG, "mic read failed");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        double sum = 0;
        int peak = 0;
        for (int i = 0; i < METER_CHUNK; i++) {
            const int v = buf[i];
            sum += (double)v * v;
            if (abs(v) > peak) {
                peak = abs(v);
            }
        }
        const float rms = (float)sqrt(sum / METER_CHUNK);
        const float dbfs = rms > 0.5f ? 20.0f * log10f(rms / 32768.0f) : -96.0f;
        draw_meter(dbfs);
        if (++tick % 5 == 0) {
            ESP_LOGI(TAG, "mic level %6.1f dBFS  peak %5d", dbfs, peak);
        }
    }
}

esp_err_t hw_test_mic_meter_start(void)
{
    /* Core 1: audio side (PLAN.md architecture rules). */
    BaseType_t ok = xTaskCreatePinnedToCore(mic_meter_task, "mic_meter", 4096, NULL, 5, NULL, 1);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ------------------------------------------------------------------ IMU, battery, buttons */

static void sensors_task(void *arg)
{
    (void)arg;
    for (;;) {
        board_imu_sample_t m;
        esp_err_t err = board_imu_read(&m);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "imu  acc g x=%+5.2f y=%+5.2f z=%+5.2f | gyro dps x=%+7.1f y=%+7.1f z=%+7.1f | %4.1f C | INT=%d",
                     m.ax, m.ay, m.az, m.gx, m.gy, m.gz, m.temp_c, board_imu_int_level());
        } else {
            ESP_LOGE(TAG, "imu read: %s", esp_err_to_name(err));
        }

        float v = 0.0f;
        err = board_battery_voltage(&v);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "batt %.2f V (%d %%), charging pin: %s", v, board_battery_percent(v),
                     board_battery_is_charging() ? "LOW (charging)" : "high");
        } else {
            ESP_LOGW(TAG, "batt read: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

esp_err_t hw_test_sensors_start(void)
{
    BaseType_t ok = xTaskCreatePinnedToCore(sensors_task, "sensors", 4096, NULL, 4, NULL, 1);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void hw_test_on_button(board_btn_id_t id, board_btn_event_t ev, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "button %-4s %s", board_btn_name(id), board_btn_event_name(ev));
    if (id == BOARD_BTN_ID_PLUS && ev == BOARD_BTN_EV_CLICK) {
        static const uint8_t steps[] = { 100, 60, 25, 80 };
        static int i;
        i = (i + 1) % (int)(sizeof(steps) / sizeof(steps[0]));
        board_display_set_brightness(steps[i]);
        ESP_LOGI(TAG, "backlight %u%%", steps[i]);
    }
}
