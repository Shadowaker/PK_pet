#include "motion_cal_run.h"
#include "board_imu.h"
#include "motion_cal.h"
#include "motion_store.h"

#include <stdio.h>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "motion_cal";

#define SETTLE_MS  800
#define SAMPLES    50
#define SAMPLE_MS  20

static SemaphoreHandle_t s_tap;
static lv_obj_t *s_title, *s_body;

static void on_tap(lv_event_t *e)
{
    (void)e;
    xSemaphoreGive(s_tap);
}

static void show(const char *title, const char *body)
{
    if (lvgl_port_lock(0)) {
        lv_label_set_text(s_title, title);
        lv_label_set_text(s_body, body);
        lvgl_port_unlock();
    }
}

/* Average accel (g) and gyro (dps) while the board rests. */
static void measure(float acc[3], float gyr[3])
{
    vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
    double a[3] = { 0 }, g[3] = { 0 };
    int n = 0;
    for (int i = 0; i < SAMPLES; i++) {
        board_imu_sample_t s;
        if (board_imu_read(&s) == ESP_OK) {
            a[0] += s.ax; a[1] += s.ay; a[2] += s.az;
            g[0] += s.gx; g[1] += s.gy; g[2] += s.gz;
            n++;
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    for (int k = 0; k < 3; k++) {
        acc[k] = n ? (float)(a[k] / n) : 0.0f;
        gyr[k] = n ? (float)(g[k] / n) : 0.0f;
    }
}

static void step(const char *title, const char *body, float acc[3], float gyr[3])
{
    show(title, body);
    xSemaphoreTake(s_tap, 0);              /* drop any earlier tap */
    xSemaphoreTake(s_tap, portMAX_DELAY);
    show(title, "Hold still...");
    measure(acc, gyr);
    ESP_LOGI(TAG, "%s: acc %+.3f %+.3f %+.3f g | gyro %+.2f %+.2f %+.2f dps", title, acc[0], acc[1], acc[2], gyr[0],
             gyr[1], gyr[2]);
}

esp_err_t motion_cal_run(void)
{
    s_tap = xSemaphoreCreateBinary();
    if (s_tap == NULL || !lvgl_port_lock(0)) {
        return ESP_FAIL;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x15171F), 0);
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, on_tap, LV_EVENT_SHORT_CLICKED, NULL);
    s_title = lv_label_create(scr);
    lv_obj_set_style_text_font(s_title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_title, lv_color_hex(0x7FD8BE), 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 24);
    s_body = lv_label_create(scr);
    lv_obj_set_width(s_body, 210);
    lv_label_set_long_mode(s_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_body, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_body, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_text_align(s_body, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_body, LV_ALIGN_CENTER, 0, 16);
    lvgl_port_unlock();

    float flat[3], upright[3], left[3], gyro_rest[3], dummy[3];
    step("1 / 3", "Lay the board flat on a table, screen up.\nThen tap the screen.", flat, gyro_rest);
    step("2 / 3", "Stand it up like a photo frame: screen facing you, top edge up.\nTap with one finger.",
         upright, dummy);
    step("3 / 3", "Tip it onto its LEFT edge (left side down), screen facing you.\nTap.", left, dummy);

    motion_cal_t cal;
    if (!motion_cal_compute(&cal, flat, upright, left, gyro_rest)) {
        show("Oops", "Two positions looked the same. Reset the board to try again.");
        ESP_LOGE(TAG, "calibration failed: positions not distinct");
        return ESP_FAIL;
    }
    const esp_err_t err = motion_store_save(&cal);
    motion_store_log(&cal);
    char buf[96];
    snprintf(buf, sizeof(buf), "Saved.\nGyro offset %.1f %.1f %.1f\nYou can put it down.", gyro_rest[0], gyro_rest[1],
             gyro_rest[2]);
    show(err == ESP_OK ? "Done!" : "Save failed", buf);
    return err;
}
