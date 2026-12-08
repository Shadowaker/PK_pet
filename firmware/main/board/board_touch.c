#include "board_touch.h"
#include "board_i2c.h"
#include "board_pins.h"

#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_cst816s.h"
#include "esp_log.h"

static const char *TAG = "board_touch";

static esp_lcd_touch_handle_t s_tp;
static volatile uint32_t s_irq_count;

static void IRAM_ATTR touch_isr(esp_lcd_touch_handle_t tp)
{
    (void)tp;
    s_irq_count++;
}

esp_err_t board_touch_init(void)
{
    if (board_i2c_bus() == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* IO config: component default, with 400 kHz like Waveshare
     * 01_factory/components/esp_bsp/bsp_touch.c:16-23 */
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_CST816S_CONFIG();
    io_cfg.dev_addr = BOARD_TOUCH_I2C_ADDR;
    io_cfg.scl_speed_hz = BOARD_I2C_FREQ_HZ;
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(board_i2c_bus(), &io_cfg, &io));

    /* Rotation 0: no swap/mirror, bsp_touch.c:25-56 */
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = BOARD_TOUCH_RST,
        .int_gpio_num = BOARD_TOUCH_INT,
        .levels = { .reset = 0, .interrupt = 0 },
        .flags = { .swap_xy = 0, .mirror_x = 0, .mirror_y = 0 },
        .interrupt_callback = touch_isr,
    };
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst816s(io, &tp_cfg, &s_tp));

    ESP_LOGI(TAG, "CST816S ready at 0x%02X, INT=%d RST=%d", BOARD_TOUCH_I2C_ADDR, BOARD_TOUCH_INT,
             BOARD_TOUCH_RST);
    return ESP_OK;
}

static esp_lcd_touch_interrupt_callback_t s_chained;

static void IRAM_ATTR chained_isr(esp_lcd_touch_handle_t tp)
{
    s_irq_count++;
    if (s_chained != NULL) {
        s_chained(tp);
    }
}

esp_err_t board_touch_chain_irq(void)
{
    if (s_tp == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    s_chained = s_tp->config.interrupt_callback;   /* e.g. esp_lvgl_port's, keeps its user_data */
    if (s_chained == chained_isr) {
        return ESP_OK;
    }
    return esp_lcd_touch_register_interrupt_callback_with_data(s_tp, chained_isr, s_tp->config.user_data);
}

esp_lcd_touch_handle_t board_touch_handle(void)
{
    return s_tp;
}

uint32_t board_touch_irq_count(void)
{
    return s_irq_count;
}
