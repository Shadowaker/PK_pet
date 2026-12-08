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
static i2s_chan_handle_t s_tx;
static const audio_codec_if_t *s_out_codec;

/* Formats used by open (power on) */
static const esp_codec_dev_sample_info_t k_fs_out = {
    .bits_per_sample = 16, .channel = 1, .channel_mask = 0, .sample_rate = BOARD_AUDIO_SAMPLE_RATE,
};
/* Input: 4 TDM channels, keep channel 0 only (bsp_codec.c:244-250) */
static const esp_codec_dev_sample_info_t k_fs_in = {
    .bits_per_sample = 16, .channel = 4, .channel_mask = ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0),
    .sample_rate = BOARD_AUDIO_SAMPLE_RATE,
};

/* I2S0: TX in standard mode to ES8311, plus (rx != NULL) RX in TDM (4 slots) from ES7210 in
 * full duplex. Copied from Waveshare 01_factory/components/esp_bsp/bsp_codec.c:48-112. */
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
    if (rx != NULL) {
        ESP_ERROR_CHECK(i2s_channel_init_tdm_mode(*rx, &tdm_cfg));
    }
    return ESP_OK;
}

esp_err_t board_audio_init(bool with_mic)
{
    if (board_i2c_bus() == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_chan_handle_t tx = NULL;
    i2s_chan_handle_t rx = NULL;
    /* Without the mic there is no RX channel at all: esp_codec_dev would otherwise disable the
     * idle RX channel each time it sets the speaker's clock ("i2s_channel_disable ... not
     * enabled yet" in the log, harmless but noisy). */
    ESP_ERROR_CHECK(i2s_init(&tx, with_mic ? &rx : NULL));
    s_tx = tx;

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
    s_out_codec = out_codec;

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
    if (s_out == NULL) {
        return ESP_FAIL;
    }
    if (with_mic) {
        dev_cfg.dev_type = ESP_CODEC_DEV_TYPE_IN;
        dev_cfg.codec_if = in_codec;
        s_in = esp_codec_dev_new(&dev_cfg);
        if (s_in == NULL) {
            return ESP_FAIL;
        }
    } else {
        /* es7210_codec_new() configured the chip; start then stop it (codec interface only, no
         * I2S) so its mic inputs, ADCs and clocks are powered down (es7210.c es7210_stop). */
        in_codec->enable(in_codec, true);
        in_codec->enable(in_codec, false);
    }

    /* The speaker stream is opened once and stays open: esp_codec_dev's open (set_fmt) disables
     * the I2S channel before configuring it, unconditionally, and the I2S driver logs an error
     * when that channel isn't running ("i2s_channel_disable ... not enabled yet"). So start the
     * channel first, open, and later switch power with board_audio_speaker_power(), which
     * bypasses esp_codec_dev's open/close. */
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    esp_codec_dev_sample_info_t fs = k_fs_out;
    if (esp_codec_dev_open(s_out, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "open speaker failed");
        return ESP_FAIL;
    }
    s_out_on = true;
    esp_codec_dev_set_out_vol(s_out, 0);
    /* The mic stays closed until board_audio_mic_power(true) (with_mic only). */

    ESP_LOGI(TAG, "ES8311 + ES7210 ready, %d Hz, PA on GPIO%d", BOARD_AUDIO_SAMPLE_RATE, BOARD_AUDIO_PA_EN);
    return ESP_OK;
}

/* Speaker power without closing the esp_codec_dev stream (see board_audio_init): the ES8311's
 * own enable (es8311.c es8311_enable: on = start + amp on + unmute, off = mute + amp off +
 * suspend) and the I2S TX channel (its clocks also feed the codec's MCLK, so it starts first). */
esp_err_t board_audio_speaker_power(bool on)
{
    if (s_out == NULL || on == s_out_on) {
        return s_out == NULL ? ESP_ERR_INVALID_STATE : ESP_OK;
    }
    esp_err_t err;
    int r;
    if (on) {
        err = i2s_channel_enable(s_tx);
        r = s_out_codec->enable(s_out_codec, true);
    } else {
        r = s_out_codec->enable(s_out_codec, false);
        err = i2s_channel_disable(s_tx);
    }
    if (err != ESP_OK || r != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "speaker %s failed (i2s %s, codec %d)", on ? "on" : "off", esp_err_to_name(err), r);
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
