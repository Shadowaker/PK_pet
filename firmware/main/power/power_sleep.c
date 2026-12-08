#include "power_sleep.h"
#include "board_pins.h"

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

static const char *TAG = "power_sleep";

static uint32_t s_count;
static int64_t s_asleep_us;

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

esp_err_t power_sleep_init(void)
{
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

/* Touch INT is active low (esp_lcd_touch_cst816s: levels.interrupt = 0 -> NEGEDGE interrupt).
 * IMU INT1 starts low in our wake-on-motion setup and toggles on motion. */
static bool touch_active(void)
{
    return gpio_get_level(BOARD_TOUCH_INT) == 0;
}

static bool motion_active(void)
{
    return gpio_get_level(BOARD_IMU_INT) == 1;
}

power_wake_t power_sleep_light(uint32_t max_ms, bool wake_on_use)
{
    if (button_down() || (wake_on_use && (touch_active() || motion_active()))) {
        return POWER_WAKE_NONE;   /* would wake at once: let the caller handle it awake */
    }
    if (wake_on_use) {
        /* Level wake-up changes the pin's interrupt type: keep the touch ISR from firing on it. */
        gpio_intr_disable(BOARD_TOUCH_INT);
        gpio_wakeup_enable(BOARD_TOUCH_INT, GPIO_INTR_LOW_LEVEL);
        gpio_wakeup_enable(BOARD_IMU_INT, GPIO_INTR_HIGH_LEVEL);
    }
    esp_sleep_enable_timer_wakeup((uint64_t)max_ms * 1000);

    const int64_t t0 = esp_timer_get_time();
    const esp_err_t err = esp_light_sleep_start();
    const int64_t t1 = esp_timer_get_time();
    /* Read the lines at once: a touch INT pulse may be short. */
    const bool touch = wake_on_use && touch_active();
    const bool motion = wake_on_use && motion_active();
    const bool button = button_down();

    if (wake_on_use) {
        gpio_wakeup_disable(BOARD_TOUCH_INT);
        gpio_set_intr_type(BOARD_TOUCH_INT, GPIO_INTR_NEGEDGE);
        gpio_intr_enable(BOARD_TOUCH_INT);
        gpio_wakeup_disable(BOARD_IMU_INT);
        gpio_set_intr_type(BOARD_IMU_INT, GPIO_INTR_DISABLE);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "light sleep refused: %s", esp_err_to_name(err));
        return POWER_WAKE_NONE;
    }
    s_count++;
    s_asleep_us += t1 - t0;

    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
        return POWER_WAKE_TIMER;
    }
    if (button) {
        return POWER_WAKE_BUTTON;
    }
    if (motion) {
        return POWER_WAKE_MOTION;
    }
    if (!touch) {
        ESP_LOGD(TAG, "GPIO wake, no line active any more: counted as touch");
    }
    return wake_on_use ? POWER_WAKE_TOUCH : POWER_WAKE_BUTTON;
}

bool power_sleep_usb_host(void)
{
    return usb_serial_jtag_is_connected();
}

void power_sleep_totals(uint32_t *count, uint32_t *asleep_s)
{
    *count = s_count;
    *asleep_s = (uint32_t)(s_asleep_us / 1000000);
}

const char *power_wake_name(power_wake_t w)
{
    switch (w) {
    case POWER_WAKE_NONE:   return "none";
    case POWER_WAKE_TIMER:  return "timer";
    case POWER_WAKE_TOUCH:  return "touch";
    case POWER_WAKE_MOTION: return "motion";
    case POWER_WAKE_BUTTON: return "button";
    }
    return "?";
}
