#include "board_battery.h"
#include "board_pins.h"

#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

static const char *TAG = "board_battery";

/* GPIO1 = ADC1 channel 0 on the ESP32-S3 (Waveshare bsp_power_manager.c:91-95 computes it the same way). */
#define BAT_ADC_UNIT    ADC_UNIT_1
#define BAT_ADC_CHANNEL ADC_CHANNEL_0
#define BAT_ADC_ATTEN   ADC_ATTEN_DB_12
#define BAT_SAMPLES     8

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;

esp_err_t board_battery_init(void)
{
    /* Power latch on: Waveshare 01_factory/components/esp_bsp/bsp_power_manager.c:72-82 */
    const gpio_config_t latch = {
        .pin_bit_mask = 1ULL << BOARD_BAT_PWR_EN,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&latch));
    ESP_ERROR_CHECK(gpio_set_level(BOARD_BAT_PWR_EN, 1));

    /* Charge status: input with pull-up, low while charging (bsp_power_manager.c:60-70, 184-190) */
    const gpio_config_t chg = {
        .pin_bit_mask = 1ULL << BOARD_CHARGING,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&chg));

    /* ADC oneshot + curve-fitting calibration (bsp_power_manager.c:22-57, 84-105) */
    const adc_oneshot_unit_init_cfg_t unit = { .unit_id = BAT_ADC_UNIT, .ulp_mode = ADC_ULP_MODE_DISABLE };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &s_adc));
    const adc_oneshot_chan_cfg_t chan = { .atten = BAT_ADC_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, BAT_ADC_CHANNEL, &chan));
    const adc_cali_curve_fitting_config_t cali = {
        .unit_id = BAT_ADC_UNIT,
        .chan = BAT_ADC_CHANNEL,
        .atten = BAT_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cali, &s_cali) != ESP_OK) {
        s_cali = NULL;
        ESP_LOGW(TAG, "ADC calibration not available (eFuse not burnt)");
    }
    ESP_LOGI(TAG, "battery ADC on GPIO%d, latch GPIO%d on, charge pin GPIO%d", BOARD_BAT_ADC, BOARD_BAT_PWR_EN,
             BOARD_CHARGING);
    return ESP_OK;
}

esp_err_t board_battery_voltage(float *volts)
{
    if (s_adc == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_cali == NULL) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    int sum_mv = 0;
    for (int i = 0; i < BAT_SAMPLES; i++) {
        int raw = 0;
        int mv = 0;
        esp_err_t err = adc_oneshot_read(s_adc, BAT_ADC_CHANNEL, &raw);
        if (err == ESP_OK) {
            err = adc_cali_raw_to_voltage(s_cali, raw, &mv);
        }
        if (err != ESP_OK) {
            return err;
        }
        sum_mv += mv;
    }
    /* x3 on-board divider: bsp_power_manager.c:130 */
    *volts = (float)sum_mv / BAT_SAMPLES / 1000.0f * BOARD_BAT_DIVIDER;
    return ESP_OK;
}

int board_battery_percent(float v)
{
    /* Steps from Waveshare bsp_power_manager.c:150-174 */
    if (v < 3.52f) {
        return 1;
    }
    if (v < 3.64f) {
        return 20;
    }
    if (v < 3.76f) {
        return 40;
    }
    if (v < 3.88f) {
        return 60;
    }
    if (v < 4.0f) {
        return 80;
    }
    return 100;
}

bool board_battery_is_charging(void)
{
    return gpio_get_level(BOARD_CHARGING) == 0;
}

void board_battery_power_off(void)
{
    gpio_set_level(BOARD_BAT_PWR_EN, 0);
}
