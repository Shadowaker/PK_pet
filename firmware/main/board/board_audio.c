#include "board_audio.h"
#include "board_i2c.h"
#include "board_pins.h"

#include "driver/i2s_std.h"
#include "driver/i2s_tdm.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"

static const char *TAG = "board_audio";

/* Mic gain at start-up, Waveshare 01_factory/components/esp_bsp/bsp_codec.c:251 */
#define MIC_GAIN_DEFAULT_DB 30.0f

static esp_codec_dev_handle_t s_out;
static esp_codec_dev_handle_t s_in;
static bool s_out_on, s_in_on;

/* Formats used by open (init and power on) */
static const esp_codec_dev_sample_info_t k_fs_out = {
    .bits_per_sample = 16, .channel = 1, .channel_mask = 0, .sample_rate = BOARD_AUDIO_SAMPLE_RATE,
};
/* Input: 4 TDM channels, keep channel 0 only (bsp_codec.c:244-250) */
static const esp_codec_dev_sample_info_t k_fs_in = {
    .bits_per_sample = 16, .channel = 4, .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0),
    .sample_rate = BOARD_AUDIO_SAMPLE_RATE,
};

/* I2S0 full duplex: TX in standard mode to ES8311, RX in TDM (4 slots) from ES7210.
 * Copied from Waveshare 01_factory/components/esp_bsp/bsp_codec.c:48-112. */
static esp_err_t i2s_init(i2s_chan_handle_t *tx, i2s_chan_handle_t *rx)
{
    const i2s_chan_config_t chan_cfg = {
        .id = I2S_NUM_0,
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = 6,
        .dma_frame_num = 240,
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, tx, rx));

    const i2s_std_config_t std_cfg = {
        .clk_cfg = {
            .sample_rate_hz = BOARD_AUDIO_SAMPLE_RATE,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = I2S_STD_SLOT_BOTH,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false,
        },
        .gpio_cfg = {
            .mclk = BOARD_I2S_MCLK,
            .bclk = BOARD_I2S_BCLK,
            .ws = BOARD_I2S_WS,
            .dout = BOARD_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    const i2s_tdm_config_t tdm_cfg = {
        .clk_cfg = {
            .sample_rate_hz = BOARD_AUDIO_SAMPLE_RATE,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
            .bclk_div = 8,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3,
            .ws_width = I2S_TDM_AUTO_WS_WIDTH,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = false,
            .big_endian = false,
            .bit_order_lsb = false,
            .skip_mask = false,
            .total_slot = I2S_TDM_AUTO_SLOT_NUM,
        },
        .gpio_cfg = {
            .mclk = BOARD_I2S_MCLK,
            .bclk = BOARD_I2S_BCLK,
            .ws = BOARD_I2S_WS,
            .dout = I2S_GPIO_UNUSED,
            .din = BOARD_I2S_DIN,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(*tx, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_tdm_mode(*rx, &tdm_cfg));
    return ESP_OK;
}

esp_err_t board_audio_init(void)
{
    if (board_i2c_bus() == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_chan_handle_t tx = NULL;
    i2s_chan_handle_t rx = NULL;
    ESP_ERROR_CHECK(i2s_init(&tx, &rx));

    /* Codec devices, bsp_codec.c:180-252 */
    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = I2S_NUM_0,
        .rx_handle = rx,
        .tx_handle = tx,
    };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();

    audio_codec_i2c_cfg_t i2c_cfg = {
        .port = BOARD_I2C_PORT,
        .addr = BOARD_I2C_ADDR_8BIT(BOARD_ES8311_I2C_ADDR),
        .bus_handle = board_i2c_bus(),
    };
    const audio_codec_ctrl_if_t *out_ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    i2c_cfg.addr = BOARD_I2C_ADDR_8BIT(BOARD_ES7210_I2C_ADDR);
    const audio_codec_ctrl_if_t *in_ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    if (data_if == NULL || gpio_if == NULL || out_ctrl == NULL || in_ctrl == NULL) {
        ESP_LOGE(TAG, "codec interface creation failed");
        return ESP_FAIL;
    }

    es8311_codec_cfg_t es8311_cfg = {
        .ctrl_if = out_ctrl,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = BOARD_AUDIO_PA_EN,
        .use_mclk = true,
        .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3 },
    };
    const audio_codec_if_t *out_codec = es8311_codec_new(&es8311_cfg);

    es7210_codec_cfg_t es7210_cfg = {
        .ctrl_if = in_ctrl,
        .mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2 | ES7210_SEL_MIC3 | ES7210_SEL_MIC4,
    };
    const audio_codec_if_t *in_codec = es7210_codec_new(&es7210_cfg);
    if (out_codec == NULL || in_codec == NULL) {
        ESP_LOGE(TAG, "ES8311/ES7210 not responding");
        return ESP_FAIL;
    }

    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_OUT,
        .codec_if = out_codec,
        .data_if = data_if,
    };
    s_out = esp_codec_dev_new(&dev_cfg);
    dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN;
    dev_cfg.codec_if = in_codec;
    s_in = esp_codec_dev_new(&dev_cfg);
    if (s_out == NULL || s_in == NULL) {
        return ESP_FAIL;
    }

    if (board_audio_speaker_power(true) != ESP_OK) {
        ESP_LOGE(TAG, "open speaker failed");
        return ESP_FAIL;
    }
    esp_codec_dev_set_out_vol(s_out, 0);
    if (board_audio_mic_power(true) != ESP_OK) {
        ESP_LOGE(TAG, "open mic failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "ES8311 + ES7210 ready, %d Hz, PA on GPIO%d", BOARD_AUDIO_SAMPLE_RATE, BOARD_AUDIO_PA_EN);
    return ESP_OK;
}

esp_err_t board_audio_speaker_power(bool on)
{
    if (s_out == NULL || on == s_out_on) {
        return s_out == NULL ? ESP_ERR_INVALID_STATE : ESP_OK;
    }
    esp_codec_dev_sample_info_t fs = k_fs_out;
    const int r = on ? esp_codec_dev_open(s_out, &fs) : esp_codec_dev_close(s_out);
    if (r != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "speaker %s failed (%d)", on ? "on" : "off", r);
        return ESP_FAIL;
    }
    s_out_on = on;
    ESP_LOGD(TAG, "speaker %s", on ? "on" : "off");
    return ESP_OK;
}

esp_err_t board_audio_mic_power(bool on)
{
    if (s_in == NULL || on == s_in_on) {
        return s_in == NULL ? ESP_ERR_INVALID_STATE : ESP_OK;
    }
    esp_codec_dev_sample_info_t fs = k_fs_in;
    const int r = on ? esp_codec_dev_open(s_in, &fs) : esp_codec_dev_close(s_in);
    if (r != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "mic %s failed (%d)", on ? "on" : "off", r);
        return ESP_FAIL;
    }
    if (on) {
        esp_codec_dev_set_in_channel_gain(s_in, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), MIC_GAIN_DEFAULT_DB);
    }
    s_in_on = on;
    ESP_LOGI(TAG, "mic %s", on ? "on" : "off");
    return ESP_OK;
}

esp_err_t board_audio_set_volume(int percent)
{
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    return esp_codec_dev_set_out_vol(s_out, percent) == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t board_audio_set_mic_gain(float db)
{
    return esp_codec_dev_set_in_channel_gain(s_in, ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0), db) == ESP_CODEC_DEV_OK
               ? ESP_OK
               : ESP_FAIL;
}

esp_err_t board_audio_write(const int16_t *pcm, size_t len)
{
    /* esp_codec_dev_write takes a non-const pointer but does not modify the data. */
    return esp_codec_dev_write(s_out, (void *)pcm, (int)len) == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t board_audio_read(int16_t *pcm, size_t len)
{
    return esp_codec_dev_read(s_in, pcm, (int)len) == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}
