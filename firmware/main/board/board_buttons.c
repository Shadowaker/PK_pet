#include "board_buttons.h"
#include "board_pins.h"

#include <stdint.h>
#include "button_gpio.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "iot_button.h"

static const char *TAG = "board_buttons";

static const int k_gpio[BOARD_BTN_ID_COUNT] = {
    [BOARD_BTN_ID_BOOT] = BOARD_BTN_BOOT,
    [BOARD_BTN_ID_PLUS] = BOARD_BTN_PLUS,
    [BOARD_BTN_ID_PWR] = BOARD_BTN_PWR,
};

static const struct {
    button_event_t from;
    board_btn_event_t to;
} k_events[] = {
    { BUTTON_PRESS_DOWN, BOARD_BTN_EV_DOWN },
    { BUTTON_PRESS_UP, BOARD_BTN_EV_UP },
    { BUTTON_SINGLE_CLICK, BOARD_BTN_EV_CLICK },
    { BUTTON_DOUBLE_CLICK, BOARD_BTN_EV_DOUBLE_CLICK },
    { BUTTON_LONG_PRESS_START, BOARD_BTN_EV_LONG_PRESS },
};

static board_btn_cb_t s_cb;
static void *s_ctx;
static volatile bool s_busy;

/* Button component: every button idle, scan timer stopped */
static void on_power_save(void *usr_data)
{
    (void)usr_data;
    s_busy = false;
}

/* usr_data packs (button id << 8) | event index */
static void on_button(void *handle, void *usr_data)
{
    (void)handle;
    const uintptr_t v = (uintptr_t)usr_data;
    if (k_events[v & 0xFF].to == BOARD_BTN_EV_DOWN) {
        s_busy = true;
    }
    if (s_cb != NULL) {
        s_cb((board_btn_id_t)(v >> 8), k_events[v & 0xFF].to, s_ctx);
    }
}

esp_err_t board_buttons_init(board_btn_cb_t cb, void *ctx)
{
    s_cb = cb;
    s_ctx = ctx;
    const button_config_t btn_cfg = { 0 };

    for (int id = 0; id < BOARD_BTN_ID_COUNT; id++) {
        /* GPIO setup as in Waveshare 01_factory/main/main.c:170-190 (active low).
         * Power save (component feature): the scan timer stops while no button is pressed, a level
         * interrupt restarts it, and the pins are light-sleep wake sources (gpio_wakeup_enable). */
        const button_gpio_config_t gpio_cfg = {
            .gpio_num = k_gpio[id],
            .active_level = BOARD_BTN_ACTIVE_LEVEL,
            .enable_power_save = true,
        };
        /* Hidden on purpose (owner, 2026-12-08; docs/board.md "Known quirks"): this call installs the
         * shared GPIO interrupt service "just in case", and ESP-IDF logs every install after the first
         * as "E gpio: gpio_install_isr_service ... already installed". Harmless, and there is no API to
         * ask first. Only the "gpio" tag, only for this call; failures still reach ESP_ERROR_CHECK. */
        const esp_log_level_t gpio_log = esp_log_level_get("gpio");
        esp_log_level_set("gpio", ESP_LOG_NONE);
        button_handle_t h = NULL;
        const esp_err_t err = iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &h);
        esp_log_level_set("gpio", gpio_log);
        ESP_ERROR_CHECK(err);
        for (size_t e = 0; e < sizeof(k_events) / sizeof(k_events[0]); e++) {
            const uintptr_t v = ((uintptr_t)id << 8) | e;
            ESP_ERROR_CHECK(iot_button_register_cb(h, k_events[e].from, NULL, on_button, (void *)v));
        }
    }
    const button_power_save_config_t ps = { .enter_power_save_cb = on_power_save };
    ESP_ERROR_CHECK(iot_button_register_power_save_cb(&ps));
    ESP_LOGI(TAG, "buttons ready: BOOT=GPIO%d PLUS=GPIO%d PWR=GPIO%d", BOARD_BTN_BOOT, BOARD_BTN_PLUS,
             BOARD_BTN_PWR);
    return ESP_OK;
}

bool board_buttons_busy(void)
{
    if (s_busy) {
        return true;
    }
    for (int id = 0; id < BOARD_BTN_ID_COUNT; id++) {
        if (gpio_get_level(k_gpio[id]) == BOARD_BTN_ACTIVE_LEVEL) {
            return true;   /* pressed, not yet debounced */
        }
    }
    return false;
}

const char *board_btn_name(board_btn_id_t id)
{
    static const char *const names[BOARD_BTN_ID_COUNT] = { "BOOT", "PLUS", "PWR" };
    return id < BOARD_BTN_ID_COUNT ? names[id] : "?";
}

const char *board_btn_event_name(board_btn_event_t ev)
{
    switch (ev) {
    case BOARD_BTN_EV_DOWN:         return "down";
    case BOARD_BTN_EV_UP:           return "up";
    case BOARD_BTN_EV_CLICK:        return "click";
    case BOARD_BTN_EV_DOUBLE_CLICK: return "double-click";
    case BOARD_BTN_EV_LONG_PRESS:   return "long-press";
    }
    return "?";
}
