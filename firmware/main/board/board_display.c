#include "board_display.h"
#include "board_pins.h"

#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "board_display";

/* Backlight LEDC setup, Waveshare 01_factory/components/esp_bsp/bsp_display.h:23-28 */
#define BL_LEDC_MODE     LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER    LEDC_TIMER_0
#define BL_LEDC_CHANNEL  LEDC_CHANNEL_0
#define BL_LEDC_RES      LEDC_TIMER_10_BIT
#define BL_LEDC_FULL     1024

/* Largest single transfer: one full frame of RGB565. */
#define MAX_TRANSFER_BYTES (BOARD_LCD_H_RES * BOARD_LCD_V_RES * sizeof(uint16_t))

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t s_draw_done;
static SemaphoreHandle_t s_draw_lock; /* one blocking draw at a time (several test tasks draw) */
static uint8_t s_brightness;

static bool on_color_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata,
                                void *user_ctx)
{
    (void)io;
    (void)edata;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user_ctx, &woken);
    return woken == pdTRUE;
}

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = BL_LEDC_MODE,
        .timer_num = BL_LEDC_TIMER,
        .duty_resolution = BL_LEDC_RES,
        .freq_hz = BOARD_LCD_BL_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer);
    if (err != ESP_OK) {
        return err;
    }
    const ledc_channel_config_t channel = {
        .gpio_num = BOARD_LCD_BL,
        .speed_mode = BL_LEDC_MODE,
        .channel = BL_LEDC_CHANNEL,
        .timer_sel = BL_LEDC_TIMER,
        .intr_type = LEDC_INTR_DISABLE,
        .duty = 0,
        .hpoint = 0,
    };
    return ledc_channel_config(&channel);
}

esp_err_t board_display_init(void)
{
    ESP_ERROR_CHECK(backlight_init());

    /* SPI bus, Waveshare 01_factory/components/esp_bsp/bsp_display.c:25-33 */
    const spi_bus_config_t bus = {
        .sclk_io_num = BOARD_LCD_SCLK,
        .mosi_io_num = BOARD_LCD_MOSI,
        .miso_io_num = BOARD_LCD_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = MAX_TRANSFER_BYTES,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(BOARD_LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO));

    s_draw_done = xSemaphoreCreateBinary();
    s_draw_lock = xSemaphoreCreateMutex();
    if (s_draw_done == NULL || s_draw_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* Panel IO, bsp_display.c:37-45 */
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = BOARD_LCD_CS,
        .dc_gpio_num = BOARD_LCD_DC,
        .spi_mode = BOARD_LCD_SPI_MODE,
        .pclk_hz = BOARD_LCD_PIXEL_CLK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        /* No transfer-done callback here: esp_lvgl_port installs its own (and warns when it
         * replaces one). board_display_draw_blocking() registers ours on first use; it is only
         * used before LVGL runs (hardware test). */
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BOARD_LCD_SPI_HOST, &io_cfg, &s_io));

    /* Panel, bsp_display.c:47-56: RGB order, 16 bpp, reset, init, invert colours, on */
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = BOARD_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(s_io, &panel_cfg, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, BOARD_LCD_INVERT_COLOR));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));

    ESP_LOGI(TAG, "ST7789 %dx%d ready, SPI %d MHz", BOARD_LCD_H_RES, BOARD_LCD_V_RES,
             BOARD_LCD_PIXEL_CLK_HZ / 1000000);
    return ESP_OK;
}

esp_lcd_panel_handle_t board_display_panel(void)
{
    return s_panel;
}

esp_lcd_panel_io_handle_t board_display_io(void)
{
    return s_io;
}

esp_err_t board_display_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    /* Duty formula from bsp_display.c:93 */
    const uint32_t duty = (uint32_t)percent * (BL_LEDC_FULL - 1) / 100;
    esp_err_t err = ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty);
    if (err == ESP_OK) {
        err = ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
    }
    if (err == ESP_OK) {
        s_brightness = percent;
    } else {
        ESP_LOGE(TAG, "set brightness %u%%: %s", percent, esp_err_to_name(err));
    }
    return err;
}

uint8_t board_display_get_brightness(void)
{
    return s_brightness;
}

esp_err_t board_display_draw_blocking(int x0, int y0, int x1, int y1, const uint16_t *pixels)
{
    if (s_panel == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_draw_lock, portMAX_DELAY);
    static bool s_cb_set;
    if (!s_cb_set) {
        const esp_lcd_panel_io_callbacks_t cbs = { .on_color_trans_done = on_color_trans_done };
        ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, s_draw_done));
        s_cb_set = true;
    }
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, x0, y0, x1, y1, pixels);
    if (err == ESP_OK && xSemaphoreTake(s_draw_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "draw timeout");
        err = ESP_ERR_TIMEOUT;
    }
    xSemaphoreGive(s_draw_lock);
    return err;
}
