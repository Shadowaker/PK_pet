#include "hw_test.h"
#include "board_audio.h"
#include "board_battery.h"
#include "board_buttons.h"
#include "board_display.h"
#include "board_imu.h"
#include "board_pins.h"
#include "ui_lvgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "hw_test";

/* ------------------------------------------------------------------ shared readings
 * Written by the mic task, the sensor task and the button callback; read by the LVGL timer. */
typedef struct {
    float mic_db;
    board_imu_sample_t imu;
    bool imu_ok;
    float batt_v;
    bool batt_ok;
    bool charging;
    board_btn_id_t btn_id;
    board_btn_event_t btn_ev;
    uint32_t btn_count;
} readings_t;

static readings_t s_rd = { .mic_db = -96.0f };
static portMUX_TYPE s_rd_lock = portMUX_INITIALIZER_UNLOCKED;

/* ------------------------------------------------------------------ 1. colour bars (raw panel) */

#define BAND_H   (BOARD_LCD_V_RES / 6)  /* 6 bands of 40 px */
#define MARK_SZ  30                     /* yellow square in the top-left corner */

static uint16_t pattern_pixel(int band, int x, int y)
{
    if (x < MARK_SZ && band == 0 && y < MARK_SZ) {
        return board_display_rgb565(255, 255, 0);           /* yellow: top-left marker */
    }
    switch (band) {
    case 0:  return board_display_rgb565(255, 0, 0);
    case 1:  return board_display_rgb565(0, 255, 0);
    case 2:  return board_display_rgb565(0, 0, 255);
    case 3:  return board_display_rgb565(255, 255, 255);
    case 4: {                                                /* grey ramp: black left -> white right */
        uint8_t v = (uint8_t)(x * 255 / (BOARD_LCD_H_RES - 1));
        return board_display_rgb565(v, v, v);
    }
    default: return board_display_rgb565(0, 0, 0);
    }
}

static esp_err_t test_display(void)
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
    ESP_LOGI(TAG, "colour bars drawn");

    board_display_set_brightness(100);
    vTaskDelay(pdMS_TO_TICKS(1000));
    for (int p = 100; p >= 5; p -= 5) {
        board_display_set_brightness((uint8_t)p);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    for (int p = 5; p <= 80; p += 5) {
        board_display_set_brightness((uint8_t)p);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------ 2. beeps */

#define BEEP_MS      250
#define BEEP_VOLUME  50

static esp_err_t test_beep(void)
{
    const int n = BOARD_AUDIO_SAMPLE_RATE * BEEP_MS / 1000;
    const int fade = BOARD_AUDIO_SAMPLE_RATE / 100; /* 10 ms fade in/out, no clicks */
    int16_t *pcm = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    if (pcm == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const float freqs[] = { 523.25f, 659.25f, 783.99f }; /* C5, E5, G5 */
    esp_err_t err = board_audio_set_volume(BEEP_VOLUME);
    for (size_t f = 0; f < sizeof(freqs) / sizeof(freqs[0]) && err == ESP_OK; f++) {
        for (int i = 0; i < n; i++) {
            float env = 1.0f;
            if (i < fade) {
                env = (float)i / fade;
            } else if (i > n - fade) {
                env = (float)(n - i) / fade;
            }
            pcm[i] = (int16_t)(12000.0f * env * sinf(2.0f * (float)M_PI * freqs[f] * i / BOARD_AUDIO_SAMPLE_RATE));
        }
        err = board_audio_write(pcm, n * sizeof(int16_t));
    }
    heap_caps_free(pcm);
    ESP_LOGI(TAG, "beeps %s", err == ESP_OK ? "played" : "FAILED");
    return err;
}

/* ------------------------------------------------------------------ background readers */

#define MIC_CHUNK (BOARD_AUDIO_SAMPLE_RATE / 10) /* 100 ms */

static void mic_task(void *arg)
{
    (void)arg;
    int16_t *buf = heap_caps_malloc(MIC_CHUNK * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    if (buf == NULL) {
        ESP_LOGE(TAG, "mic: no memory");
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        if (board_audio_read(buf, MIC_CHUNK * sizeof(int16_t)) != ESP_OK) {
            ESP_LOGE(TAG, "mic read failed");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        double sum = 0;
        for (int i = 0; i < MIC_CHUNK; i++) {
            sum += (double)buf[i] * buf[i];
        }
        const float rms = (float)sqrt(sum / MIC_CHUNK);
        const float db = rms > 0.5f ? 20.0f * log10f(rms / 32768.0f) : -96.0f;
        taskENTER_CRITICAL(&s_rd_lock);
        s_rd.mic_db = db;
        taskEXIT_CRITICAL(&s_rd_lock);
    }
}

static void sensors_task(void *arg)
{
    (void)arg;
    int n = 0;
    for (;;) {
        board_imu_sample_t m;
        const bool imu_ok = board_imu_read(&m) == ESP_OK;
        float v = 0.0f;
        const bool batt_ok = board_battery_voltage(&v) == ESP_OK;
        const bool chg = board_battery_is_charging();

        taskENTER_CRITICAL(&s_rd_lock);
        if (imu_ok) {
            s_rd.imu = m;
        }
        s_rd.imu_ok = imu_ok;
        s_rd.batt_v = v;
        s_rd.batt_ok = batt_ok;
        s_rd.charging = chg;
        taskEXIT_CRITICAL(&s_rd_lock);

        if (++n % 10 == 0) { /* serial log every 2 s */
            ESP_LOGI(TAG, "acc %+.2f %+.2f %+.2f g | gyro %+.0f %+.0f %+.0f dps | batt %.2f V %s", m.ax, m.ay,
                     m.az, m.gx, m.gy, m.gz, v, chg ? "charging" : "not charging");
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

static void on_button(board_btn_id_t id, board_btn_event_t ev, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "button %-4s %s", board_btn_name(id), board_btn_event_name(ev));
    taskENTER_CRITICAL(&s_rd_lock);
    s_rd.btn_id = id;
    s_rd.btn_ev = ev;
    s_rd.btn_count++;
    taskEXIT_CRITICAL(&s_rd_lock);

    if (id == BOARD_BTN_ID_PLUS && ev == BOARD_BTN_EV_CLICK) {
        static const uint8_t steps[] = { 100, 60, 25, 80 };
        static int i;
        i = (i + 1) % (int)(sizeof(steps) / sizeof(steps[0]));
        board_display_set_brightness(steps[i]);
    }
}

/* ------------------------------------------------------------------ 3. LVGL test screen */

enum { ROW_TITLE, ROW_TOUCH, ROW_MIC, ROW_ACC, ROW_GYRO, ROW_IMU, ROW_BATT, ROW_BTN, ROW_MEM, ROW_COUNT };

static lv_obj_t *s_row[ROW_COUNT];
static lv_obj_t *s_mic_bar;
static lv_obj_t *s_finger;

static void set_row(int row, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_row(int row, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    lv_label_set_text(s_row[row], buf);
}

/* Runs in the LVGL task every 100 ms. */
static void screen_update(lv_timer_t *t)
{
    (void)t;
    readings_t r;
    taskENTER_CRITICAL(&s_rd_lock);
    r = s_rd;
    taskEXIT_CRITICAL(&s_rd_lock);

    const uint32_t up = (uint32_t)(esp_timer_get_time() / 1000000);
    set_row(ROW_TITLE, "HW TEST    up %02lu:%02lu:%02lu", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60),
            (unsigned long)(up % 60));

    lv_point_t p;
    lv_indev_get_point(ui_lvgl_touch(), &p);
    const bool down = lv_indev_get_state(ui_lvgl_touch()) == LV_INDEV_STATE_PRESSED;
    set_row(ROW_TOUCH, "Touch  x %3d  y %3d  %s", (int)p.x, (int)p.y, down ? "DOWN" : "up");
    if (down) {
        lv_obj_set_pos(s_finger, p.x - 10, p.y - 10);
        lv_obj_set_hidden(s_finger, false);
    } else {
        lv_obj_set_hidden(s_finger, true);
    }

    set_row(ROW_MIC, "Mic  %4.0f dB", r.mic_db);
    lv_bar_set_value(s_mic_bar, (int32_t)r.mic_db, LV_ANIM_OFF);

    if (r.imu_ok) {
        set_row(ROW_ACC, "Acc  %+5.2f %+5.2f %+5.2f g", r.imu.ax, r.imu.ay, r.imu.az);
        set_row(ROW_GYRO, "Gyro %+5.0f %+5.0f %+5.0f dps", r.imu.gx, r.imu.gy, r.imu.gz);
        set_row(ROW_IMU, "IMU  %.1f C   INT %d", r.imu.temp_c, board_imu_int_level());
    } else {
        set_row(ROW_ACC, "Acc  read error");
    }

    if (r.batt_ok) {
        set_row(ROW_BATT, "Batt %.2f V %3d%%  %s", r.batt_v, board_battery_percent(r.batt_v),
                r.charging ? "charging" : "not chg");
    } else {
        set_row(ROW_BATT, "Batt ADC not calibrated");
    }

    if (r.btn_count > 0) {
        set_row(ROW_BTN, "Btn  %s %s  (#%lu)", board_btn_name(r.btn_id), board_btn_event_name(r.btn_ev),
                (unsigned long)r.btn_count);
    } else {
        set_row(ROW_BTN, "Btn  press BOOT / PLUS / PWR");
    }

    set_row(ROW_MEM, "RAM  %u kB  PSRAM %u kB",
            (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
            (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

static void screen_create(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(0xE0E0E0), 0);
    lv_obj_set_scrollable(scr, false);

    for (int i = 0; i < ROW_COUNT; i++) {
        s_row[i] = lv_label_create(scr);
        lv_obj_set_pos(s_row[i], 8, 6 + i * 25);
        lv_label_set_text(s_row[i], "");
    }
    lv_obj_set_style_text_color(s_row[ROW_TITLE], lv_color_hex(0xFFD400), 0);

    s_mic_bar = lv_bar_create(scr);
    lv_bar_set_range(s_mic_bar, -70, 0);
    lv_obj_set_size(s_mic_bar, 110, 12);
    lv_obj_set_pos(s_mic_bar, 120, 6 + ROW_MIC * 25 + 3);
    lv_obj_set_style_bg_color(s_mic_bar, lv_color_hex(0x00DC00), LV_PART_INDICATOR);

    s_finger = lv_obj_create(scr);
    lv_obj_set_size(s_finger, 20, 20);
    lv_obj_set_style_radius(s_finger, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_finger, lv_color_hex(0xFF00FF), 0);
    lv_obj_set_style_border_width(s_finger, 0, 0);
    lv_obj_set_clickable(s_finger, false);
    lv_obj_set_hidden(s_finger, true);

    lv_timer_create(screen_update, 100, NULL);
}

/* ------------------------------------------------------------------ entry */

esp_err_t hw_test_run(void)
{
    ESP_LOGI(TAG, "hardware test mode");
    test_display();
    test_beep();
    ESP_ERROR_CHECK(board_audio_mic_power(true));   /* closed after board_audio_init */

    ESP_ERROR_CHECK(board_buttons_init(on_button, NULL));
    /* Core 1: audio and sensors; core 0 stays with the UI (PLAN.md architecture rules). */
    if (xTaskCreatePinnedToCore(mic_task, "hwt_mic", 4096, NULL, 5, NULL, 1) != pdPASS ||
        xTaskCreatePinnedToCore(sensors_task, "hwt_sens", 4096, NULL, 4, NULL, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(ui_lvgl_init());
    if (!lvgl_port_lock(0)) {
        return ESP_FAIL;
    }
    screen_create();
    lvgl_port_unlock();
    ESP_LOGI(TAG, "test screen running");
    return ESP_OK;
}
