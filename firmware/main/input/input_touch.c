#include "input_touch.h"

#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "input_touch";

#define SAMPLE_MS 20

static gesture_rec_t s_rec;
static input_touch_cb_t s_cb;
static bool s_down;
static lv_point_t s_pt;

/* Screen events: only touches that start on the bare screen (the face) arrive here. */
static void on_screen(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_indev_t *indev = lv_indev_active();
        if (indev != NULL) {
            lv_indev_get_point(indev, &s_pt);
            s_down = true;
        }
    } else {
        s_down = false;
    }
}

/* Feed the recognizer at a steady rate (also while released: double-tap timeout). */
static void sample(lv_timer_t *t)
{
    (void)t;
    const gesture_t g = gesture_feed(&s_rec, s_down, s_pt.x, s_pt.y, lv_tick_get());
    if (g != GEST_NONE) {
        ESP_LOGI(TAG, "%s", gesture_name(g));
        if (s_cb != NULL) {
            s_cb(g);
        }
    }
}

esp_err_t input_touch_start(input_touch_cb_t cb)
{
    s_cb = cb;
    gesture_init(&s_rec);
    if (!lvgl_port_lock(0)) {
        return ESP_FAIL;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, on_screen, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(scr, on_screen, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(scr, on_screen, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(scr, on_screen, LV_EVENT_PRESS_LOST, NULL);
    lv_timer_create(sample, SAMPLE_MS, NULL);
    lvgl_port_unlock();
    return ESP_OK;
}
