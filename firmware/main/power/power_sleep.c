#include "power_sleep.h"
#include "board_pins.h"

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_sleep.h"
#include "esp_timer.h"

static const char *TAG = "power_sleep";

/* Totals in RTC memory: they survive a reset (opening the USB serial port resets the board),
 * only a power cut clears them. Logged at the next boot, then started again. */
#define TOTALS_MAGIC 0x534C5035u   /* "SLP5" (layout changed) */
typedef struct {
    uint32_t magic;
    uint32_t count;
    int64_t asleep_us;
    int64_t up_us;                 /* uptime at the last wake */
    uint32_t woke[POWER_WAKE_CHARGER + 1];
    uint32_t blocked[POWER_BLOCK_COUNT];
} totals_t;
static RTC_NOINIT_ATTR totals_t s_t;

/* With CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND (ESP32-S3 default) ESP-IDF switches every pin to a
 * "disabled, floating" configuration during light sleep (esp_hw_support/sleep_gpio.c). These
 * pins drive something and must keep their level: above all the battery power latch, which
 * would cut the power when it floats. Wake pins are excluded by gpio_wakeup_enable itself. */
static const gpio_num_t k_keep[] = {
    BOARD_BAT_PWR_EN,
    BOARD_LCD_BL, BOARD_LCD_CS, BOARD_LCD_DC, BOARD_LCD_RST, BOARD_LCD_SCLK, BOARD_LCD_MOSI,
    BOARD_TOUCH_RST,
    BOARD_AUDIO_PA_EN, BOARD_I2S_MCLK, BOARD_I2S_BCLK, BOARD_I2S_WS, BOARD_I2S_DOUT,
    BOARD_I2C_SDA, BOARD_I2C_SCL,
};

static const gpio_num_t k_buttons[] = { BOARD_BTN_BOOT, BOARD_BTN_PLUS, BOARD_BTN_PWR };

static void log_previous_run(void)
{
    const esp_reset_reason_t why = esp_reset_reason();
    if (s_t.magic == TOTALS_MAGIC && why != ESP_RST_POWERON && why != ESP_RST_BROWNOUT) {
        ESP_LOGI(TAG, "previous run: up %lu s, light sleep %lu times, %lu s asleep; woke by timer %lu, "
                      "touch %lu, button %lu, charger %lu (reset reason %d)",
                 (unsigned long)(s_t.up_us / 1000000), (unsigned long)s_t.count,
                 (unsigned long)(s_t.asleep_us / 1000000), (unsigned long)s_t.woke[POWER_WAKE_TIMER],
                 (unsigned long)s_t.woke[POWER_WAKE_TOUCH], (unsigned long)s_t.woke[POWER_WAKE_BUTTON],
                 (unsigned long)s_t.woke[POWER_WAKE_CHARGER], (int)why);
        ESP_LOGI(TAG, "previous run, not slept because (x ~0.1 s): awake-window %lu, events %lu, audio %lu, "
                      "buttons %lu, save %lu, usb %lu, wifi %lu, charging %lu, touch-line %lu, button-line %lu",
                 (unsigned long)s_t.blocked[POWER_BLOCK_AWAKE_WINDOW], (unsigned long)s_t.blocked[POWER_BLOCK_QUEUE],
                 (unsigned long)s_t.blocked[POWER_BLOCK_AUDIO], (unsigned long)s_t.blocked[POWER_BLOCK_BUTTONS],
                 (unsigned long)s_t.blocked[POWER_BLOCK_SAVE], (unsigned long)s_t.blocked[POWER_BLOCK_USB],
                 (unsigned long)s_t.blocked[POWER_BLOCK_NET], (unsigned long)s_t.blocked[POWER_BLOCK_CHARGING],
                 (unsigned long)s_t.blocked[POWER_BLOCK_LINE_TOUCH], (unsigned long)s_t.blocked[POWER_BLOCK_LINE_BUTTON]);
    } else {
        ESP_LOGI(TAG, "no totals from a previous run (power-on reset %d)", (int)why);
    }
    s_t = (totals_t){ .magic = TOTALS_MAGIC };
}

esp_err_t power_sleep_init(void)
{
    log_previous_run();
    for (size_t i = 0; i < sizeof(k_keep) / sizeof(k_keep[0]); i++) {
        ESP_ERROR_CHECK(gpio_sleep_sel_dis(k_keep[i]));
    }
    /* Button pins are already wake sources (board_buttons, power-save mode). */
    ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
    ESP_LOGI(TAG, "ready");
    return ESP_OK;
}

static bool button_down(void)
{
    for (size_t i = 0; i < sizeof(k_buttons) / sizeof(k_buttons[0]); i++) {
        if (gpio_get_level(k_buttons[i]) == BOARD_BTN_ACTIVE_LEVEL) {
            return true;
        }
    }
    return false;
}

/* Touch INT is active low (esp_lcd_touch_cst816s: levels.interrupt = 0 -> NEGEDGE interrupt). */
static bool touch_active(void)
{
    return gpio_get_level(BOARD_TOUCH_INT) == 0;
}

/* CHARGING: input with pull-up, low while charging (board_pins.h, Waveshare bsp_power_manager.c) */
static bool charging(void)
{
    return gpio_get_level(BOARD_CHARGING) == 0;
}

power_wake_t power_sleep_light(uint32_t max_ms, bool wake_on_touch)
{
    /* A wake line already active would end the sleep at once: let the caller handle it awake. */
    if (button_down()) {
        power_sleep_note_blocked(POWER_BLOCK_LINE_BUTTON);
        return POWER_WAKE_NONE;
    }
    if (wake_on_touch && touch_active()) {
        power_sleep_note_blocked(POWER_BLOCK_LINE_TOUCH);
        return POWER_WAKE_NONE;
    }
    if (charging()) {
        power_sleep_note_blocked(POWER_BLOCK_CHARGING);
        return POWER_WAKE_NONE;
    }
    if (wake_on_touch) {
        /* Level wake-up changes the pin's interrupt type: keep the touch ISR from firing on it. */
        gpio_intr_disable(BOARD_TOUCH_INT);
        gpio_wakeup_enable(BOARD_TOUCH_INT, GPIO_INTR_LOW_LEVEL);
    }
    /* Plugging in a cable wakes the board, which then stays awake while charging (USB port). */
    gpio_wakeup_enable(BOARD_CHARGING, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_timer_wakeup((uint64_t)max_ms * 1000);

    const int64_t t0 = esp_timer_get_time();
    const esp_err_t err = esp_light_sleep_start();
    const int64_t t1 = esp_timer_get_time();
    /* Read the lines at once: a touch INT pulse may be short. */
    const bool touch = wake_on_touch && touch_active();
    const bool button = button_down();
    const bool charger = charging();
    gpio_wakeup_disable(BOARD_CHARGING);
    gpio_set_intr_type(BOARD_CHARGING, GPIO_INTR_DISABLE);

    if (wake_on_touch) {
        gpio_wakeup_disable(BOARD_TOUCH_INT);
        gpio_set_intr_type(BOARD_TOUCH_INT, GPIO_INTR_NEGEDGE);
        gpio_intr_enable(BOARD_TOUCH_INT);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "light sleep refused: %s", esp_err_to_name(err));
        return POWER_WAKE_NONE;
    }
    power_wake_t w;
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
        w = POWER_WAKE_TIMER;
    } else if (button) {
        w = POWER_WAKE_BUTTON;
    } else if (charger) {
        w = POWER_WAKE_CHARGER;
    } else {
        if (!touch) {
            ESP_LOGD(TAG, "GPIO wake, no line active any more: counted as touch");
        }
        w = wake_on_touch ? POWER_WAKE_TOUCH : POWER_WAKE_BUTTON;
    }
    s_t.count++;
    s_t.asleep_us += t1 - t0;
    s_t.up_us = t1;
    s_t.woke[w]++;
    return w;
}

void power_sleep_note_blocked(power_block_t why)
{
    if (why < POWER_BLOCK_COUNT) {
        s_t.blocked[why]++;
    }
    s_t.up_us = esp_timer_get_time();
}

bool power_sleep_usb_host(void)
{
    return usb_serial_jtag_is_connected();
}

void power_sleep_totals(uint32_t *count, uint32_t *asleep_s)
{
    *count = s_t.count;
    *asleep_s = (uint32_t)(s_t.asleep_us / 1000000);
}

const char *power_wake_name(power_wake_t w)
{
    switch (w) {
    case POWER_WAKE_NONE:   return "none";
    case POWER_WAKE_TIMER:  return "timer";
    case POWER_WAKE_TOUCH:  return "touch";
    case POWER_WAKE_BUTTON: return "button";
    case POWER_WAKE_CHARGER: return "charger";
    }
    return "?";
}
