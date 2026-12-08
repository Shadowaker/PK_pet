#include "ui_lvgl.h"
#include "board_display.h"
#include "board_pins.h"
#include "board_touch.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "esp_lvgl_port.h"

static const char *TAG = "ui_lvgl";

/* Partial draw buffers: 40 lines each, double buffered, in internal DMA RAM
 * (Waveshare 05_lvgl_example uses 50 lines, double, buff_dma). */
#define DRAW_BUF_LINES 40

static lv_display_t *s_disp;

#ifdef CONFIG_PET_UI_STATS
#define STATS_PERIOD_MS 5000
static int64_t s_refr_start_us;
static esp_pm_lock_handle_t s_render_lock;
static bool s_render_locked;

static void on_render_pm(lv_event_t *e)
{
    const bool start = lv_event_get_code(e) == LV_EVENT_REFR_START;
    if (start && !s_render_locked) {
        esp_pm_lock_acquire(s_render_lock);
        s_render_locked = true;
    } else if (!start && s_render_locked) {
        esp_pm_lock_release(s_render_lock);
        s_render_locked = false;
    }
}
static uint32_t s_frames;
static int64_t s_sum_us, s_max_us;

static void on_refr(lv_event_t *e)
{
    const int64_t now = esp_timer_get_time();
    if (lv_event_get_code(e) == LV_EVENT_REFR_START) {
        s_refr_start_us = now;
        return;
    }
    const int64_t d = now - s_refr_start_us;
    s_frames++;
    s_sum_us += d;
    if (d > s_max_us) {
        s_max_us = d;
    }
}

static void log_stats(lv_timer_t *t)
{
    (void)t;
    if (s_frames > 0) {
        ESP_LOGI(TAG, "ui: %.1f refreshes/s, refresh avg %.1f ms, worst %.1f ms",
                 s_frames * 1000.0 / STATS_PERIOD_MS, s_sum_us / 1000.0 / s_frames, s_max_us / 1000.0);
    }
#if LV_USE_STDLIB_MALLOC == LV_STDLIB_BUILTIN
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    ESP_LOGI(TAG, "lvgl heap: %u%% used, %lu free of %lu, biggest free block %lu", mon.used_pct,
             (unsigned long)mon.free_size, (unsigned long)mon.total_size, (unsigned long)mon.free_biggest_size);
#else
    ESP_LOGI(TAG, "free RAM %u kB (largest %u kB), PSRAM %u kB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#endif
    s_frames = 0;
    s_sum_us = 0;
    s_max_us = 0;
}
#endif
static lv_indev_t *s_touch;

esp_err_t ui_lvgl_init(void)
{
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_affinity = 0; /* core 0 = UI (PLAN.md architecture rules) */
    ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

    /* Display setup as in Waveshare 05_lvgl_example/main/main.c:215-237 */
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = board_display_io(),
        .panel_handle = board_display_panel(),
        .buffer_size = BOARD_LCD_H_RES * DRAW_BUF_LINES,
        .double_buffer = true,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = { .swap_xy = false, .mirror_x = false, .mirror_y = false },
        .flags = { .buff_dma = true, .swap_bytes = true },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    if (s_disp == NULL) {
        ESP_LOGE(TAG, "add display failed");
        return ESP_FAIL;
    }

    const lvgl_port_touch_cfg_t touch_cfg = {
        .disp = s_disp,
        .handle = board_touch_handle(),
    };
    /* Hidden on purpose (owner, 2026-12-08; docs/board.md "Known quirks"): this call installs the
     * shared GPIO interrupt service "just in case", and ESP-IDF logs every install after the first
     * as "E gpio: gpio_install_isr_service ... already installed". Harmless, and there is no API to
     * ask first. Only the "gpio" tag, only for this call; failures still reach ESP_ERROR_CHECK. */
    const esp_log_level_t gpio_log = esp_log_level_get("gpio");
    esp_log_level_set("gpio", ESP_LOG_NONE);
    s_touch = lvgl_port_add_touch(&touch_cfg);
    const esp_err_t chain_err = s_touch != NULL ? board_touch_chain_irq() : ESP_FAIL;
    esp_log_level_set("gpio", gpio_log);
    if (s_touch == NULL) {
        ESP_LOGE(TAG, "add touch failed");
        return ESP_FAIL;
    }
    ESP_ERROR_CHECK(chain_err);   /* tap-to-wake keeps working while LVGL is paused */
    /* CPU frequency scaling (main.c): full speed while LVGL renders a frame, so the face keeps
     * its frame rate; the CPU idles at the low frequency in between. */
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "lvgl_render", &s_render_lock));
    if (lvgl_port_lock(0)) {
        lv_display_add_event_cb(s_disp, on_render_pm, LV_EVENT_REFR_START, NULL);
        lv_display_add_event_cb(s_disp, on_render_pm, LV_EVENT_REFR_READY, NULL);
        lvgl_port_unlock();
    }
#ifdef CONFIG_PET_UI_STATS
    /* LVGL objects are touched here before any screen exists; the port task is not drawing yet. */
    if (lvgl_port_lock(0)) {
        lv_display_add_event_cb(s_disp, on_refr, LV_EVENT_REFR_START, NULL);
        lv_display_add_event_cb(s_disp, on_refr, LV_EVENT_REFR_READY, NULL);
        lv_timer_create(log_stats, STATS_PERIOD_MS, NULL);
        lvgl_port_unlock();
    }
#endif
    ESP_LOGI(TAG, "LVGL %d.%d.%d ready", lv_version_major(), lv_version_minor(), lv_version_patch());
    return ESP_OK;
}

lv_indev_t *ui_lvgl_touch(void)
{
    return s_touch;
}
