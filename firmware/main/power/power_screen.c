#include "power_screen.h"
#include "board_display.h"

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "power_screen";

static volatile bool s_on = true;
static uint8_t s_brightness;

static void screen_off(void)
{
    board_display_set_brightness(0);
    lvgl_port_stop(); /* freeze LVGL's clock: no animation, no rendering, no touch reads */
    if (lvgl_port_lock(0)) {
        /* Under the lock so no flush is started while the panel goes to sleep. */
        esp_lcd_panel_disp_on_off(board_display_panel(), false);
        esp_lcd_panel_disp_sleep(board_display_panel(), true);
        lvgl_port_unlock();
    }
    s_on = false;
    ESP_LOGI(TAG, "screen off");
}

static void screen_on(void)
{
    if (lvgl_port_lock(0)) {
        esp_lcd_panel_disp_sleep(board_display_panel(), false); /* driver waits 100 ms */
        esp_lcd_panel_disp_on_off(board_display_panel(), true);
        lv_obj_invalidate(lv_screen_active()); /* panel RAM may be stale after sleep */
        lvgl_port_unlock();
    }
    lvgl_port_resume();
    /* Let the first frame reach the panel before the backlight comes on (no flash of old pixels). */
    vTaskDelay(pdMS_TO_TICKS(60));
    board_display_set_brightness((uint8_t)power_screen_hw_pct(s_brightness));
    s_on = true;
    ESP_LOGI(TAG, "screen on");
}

esp_err_t power_screen_init(uint8_t brightness_percent)
{
    s_brightness = brightness_percent;
    nvs_handle_t h;
    if (nvs_open("screen", NVS_READONLY, &h) == ESP_OK) {
        int32_t v;
        if (nvs_get_i32(h, "bright2", &v) == ESP_OK && v >= 10 && v <= 100) {
            s_brightness = (uint8_t)v;
        }
        nvs_close(h);
    }
    return board_display_set_brightness((uint8_t)power_screen_hw_pct(s_brightness));
}

void power_screen_set_brightness(int percent)
{
    s_brightness = (uint8_t)(percent < 10 ? 10 : (percent > 100 ? 100 : percent));
    if (s_on) {
        board_display_set_brightness((uint8_t)power_screen_hw_pct(s_brightness));
    }
    nvs_handle_t h;
    if (nvs_open("screen", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "bright2", s_brightness);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "brightness %u%% (backlight %d%%)", s_brightness, power_screen_hw_pct(s_brightness));
}

void power_screen_dim(bool dim)
{
    if (!s_on) {
        return;
    }
    const int hw = power_screen_hw_pct(s_brightness);
    const int low = hw / 4 < 5 ? 5 : hw / 4;
    board_display_set_brightness((uint8_t)(dim ? low : hw));
}

int power_screen_get_brightness(void)
{
    return s_brightness;
}

void power_screen_set(bool on)
{
    if (on && !s_on) {
        screen_on();
    } else if (!on && s_on) {
        screen_off();
    }
}

bool power_screen_is_on(void)
{
    return s_on;
}
