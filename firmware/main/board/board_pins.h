/*
 * board_pins.h — every pin, bus and address of the Waveshare ESP32-S3-Touch-LCD-1.54.
 *
 * Nothing here is guessed. Each value cites the Waveshare file it was taken from.
 * Paths are relative to:
 *   vendor/ESP32-S3-Touch-LCD-1.54/examples/ESP32-S3-Touch-LCD-1.54-demo/
 * Short names used below:
 *   FACTORY  = ESP-IDF-5.5.1/01_factory/components/esp_bsp/
 *   FMAIN    = ESP-IDF-5.5.1/01_factory/main/main.c
 *   BSP      = ESP-IDF-5.5.1/06_esp-brookesia/components/esp32_s3_touch_lcd_1_54/include/bsp/
 *   ARDUINO  = Arduino-3.2.0/examples/
 *   SCHEMATIC = vendor/docs/ESP32-S3-LCD-1.54-Schematic.pdf (GPIO table, bottom right), from
 *              https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.54/ESP32-S3-LCD-1.54-Schematic.pdf
 *
 * I2C addresses are 7-bit. esp_codec_dev wants the 8-bit form (addr << 1): use BOARD_I2C_ADDR_8BIT().
 */
#pragma once

#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "driver/i2c_types.h"

/* ---------------------------------------------------------------- Shared I2C bus
 * One bus for touch, audio codec, audio ADC, IMU (and RTC, see below).
 * FACTORY/bsp_i2c.h:7-9, BSP/esp32_s3_touch_lcd_1_54.h:73-74,
 * ESP-IDF-5.5.1/03_qmi8658_example/main/main.c:8-11 (same pins, 400 kHz).
 * Internal pull-ups enabled in FACTORY/bsp_i2c.c:16. */
#define BOARD_I2C_PORT          I2C_NUM_0
#define BOARD_I2C_SDA           GPIO_NUM_42
#define BOARD_I2C_SCL           GPIO_NUM_41
#define BOARD_I2C_FREQ_HZ       (400 * 1000)

#define BOARD_I2C_ADDR_8BIT(a7) ((uint8_t)((a7) << 1))

/* ---------------------------------------------------------------- Display: ST7789, 240x240, SPI
 * FACTORY/bsp_display.h:10-21, BSP/esp32_s3_touch_lcd_1_54.h:96-104.
 * Pixel clock: the factory BSP uses 40 MHz (FACTORY/bsp_display.h:10); the brookesia BSP says
 * 80 MHz (BSP/esp32_s3_touch_lcd_1_54.h:461). 80 MHz was tried in Phase 2 and did not change
 * frame times (rendering, not SPI, is the bottleneck), so we keep the factory's 40 MHz. */
#define BOARD_LCD_SPI_HOST      SPI2_HOST
#define BOARD_LCD_SCLK          GPIO_NUM_38
#define BOARD_LCD_MOSI          GPIO_NUM_39
#define BOARD_LCD_MISO          GPIO_NUM_NC
#define BOARD_LCD_CS            GPIO_NUM_21
#define BOARD_LCD_DC            GPIO_NUM_45
#define BOARD_LCD_RST           GPIO_NUM_40
#define BOARD_LCD_BL            GPIO_NUM_46
#define BOARD_LCD_PIXEL_CLK_HZ  (40 * 1000 * 1000)
#define BOARD_LCD_H_RES         240     /* FMAIN:36, BSP/display.h:38 */
#define BOARD_LCD_V_RES         240     /* FMAIN:37, BSP/display.h:39 */
/* Panel setup, FACTORY/bsp_display.c:40-56: SPI mode 3, 8-bit cmd/param,
 * RGB element order, 16 bpp, colour inversion ON. */
#define BOARD_LCD_SPI_MODE      3
#define BOARD_LCD_INVERT_COLOR  1
/* Backlight PWM, FACTORY/bsp_display.h:23-28: LEDC low-speed, timer 0, channel 0,
 * 10-bit duty, 5 kHz. Full scale duty = 1024. */
#define BOARD_LCD_BL_FREQ_HZ    5000

/* ---------------------------------------------------------------- Touch: CST816S on I2C
 * Pins: FACTORY/bsp_touch.h:9-10, BSP/esp32_s3_touch_lcd_1_54.h:105-106,
 *       ARDUINO/09_lvgl_arduino_v9/09_lvgl_arduino_v9.ino:33,37.
 * Address: ESP_LCD_TOUCH_IO_I2C_CST816S_ADDRESS (0x15) from espressif/esp_lcd_touch_cst816s,
 *          used in FACTORY/bsp_touch.c:18. */
#define BOARD_TOUCH_INT         GPIO_NUM_48
#define BOARD_TOUCH_RST         GPIO_NUM_47
#define BOARD_TOUCH_I2C_ADDR    0x15

/* ---------------------------------------------------------------- Audio: ES8311 (out) + ES7210 (mic ADC), I2S
 * Pins: FACTORY/bsp_codec.c:24-29, BSP/esp32_s3_touch_lcd_1_54.h:81-86,
 *       ARDUINO/10_esp_sr/10_esp_sr.ino:9-13 (MCK 8, BCK 9, WS 10, DIN 11, DOUT 12),
 *       ARDUINO/01_i2s_audio/01_i2s_audio.ino:11-12 (PA 7, MCLK 8).
 * Output uses I2S std mode, input uses TDM (4 slots), MCLK = 256 x fs, 16 kHz in the
 * factory demo (FACTORY/bsp_codec.c:31-32, 90-108).
 * Addresses: ES8311_CODEC_DEFAULT_ADDR = 0x30 (8-bit) and ES7210_CODEC_DEFAULT_ADDR = 0x80 (8-bit)
 * from espressif/esp_codec_dev, used in FACTORY/bsp_codec.c:187,216.
 * Cross-check: ARDUINO/10_esp_sr/10_esp_sr.ino:18 (ES7210 0x40),
 *              ARDUINO/01_i2s_audio/es8311.h:21 (ES8311_ADDRESS_0 0x18). */
#define BOARD_I2S_MCLK          GPIO_NUM_8
#define BOARD_I2S_BCLK          GPIO_NUM_9
#define BOARD_I2S_WS            GPIO_NUM_10
#define BOARD_I2S_DIN           GPIO_NUM_11     /* mic data from ES7210 */
#define BOARD_I2S_DOUT          GPIO_NUM_12     /* speaker data to ES8311 */
#define BOARD_AUDIO_PA_EN       GPIO_NUM_7      /* NS4150B amplifier enable */
#define BOARD_ES8311_I2C_ADDR   0x18
#define BOARD_ES7210_I2C_ADDR   0x40

/* ---------------------------------------------------------------- IMU: QMI8658
 * Address 0x6B: FACTORY/bsp_qmi8658.h:5; QMI8658_ADDRESS_HIGH in
 * ESP-IDF-5.5.1/03_qmi8658_example/main/main.c:36; QMI8658_L_SLAVE_ADDRESS (0x6B) in
 * ARDUINO/03_qmi8658_example/03_qmi8658_example.ino:62.
 * Interrupt: net IMU_INT on IO6 (SCHEMATIC GPIO table), wired to QMI8658 (U4) pin 4; no other
 * IMU pin reaches the ESP32 per the GPIO table. Also ARDUINO/03_qmi8658_example/03_qmi8658_example.ino:44
 * ("SENSOR_IRQ 6"). Which INT function pin 4 is: check the QMI8658 datasheet in board_imu.c. */
#define BOARD_IMU_I2C_ADDR      0x6B
#define BOARD_IMU_INT           GPIO_NUM_6

/* ---------------------------------------------------------------- RTC: none on this board
 * Waveshare's README lists an RTC and FACTORY/../lvgl_ui/tileview/system_tile.c:12,53 has
 * commented-out "bsp_pcf85063" calls, but the SCHEMATIC has no RTC chip (only the ESP32-S3's
 * own VDD3P3_RTC supply pin) and the boot-time I2C scan (2026-12-04) found nothing besides
 * 0x15, 0x18, 0x40 and 0x6B. Wall-clock time must come from SNTP and the ESP32-S3's
 * internal RTC timer. */

/* ---------------------------------------------------------------- SD card (SDMMC, 4-bit)
 * FACTORY/bsp_sdcard.h:9-14, BSP/esp32_s3_touch_lcd_1_54.h:114-119. */
#define BOARD_SD_CLK            GPIO_NUM_16
#define BOARD_SD_CMD            GPIO_NUM_15
#define BOARD_SD_D0             GPIO_NUM_17
#define BOARD_SD_D1             GPIO_NUM_18
#define BOARD_SD_D2             GPIO_NUM_13
#define BOARD_SD_D3             GPIO_NUM_14

/* ---------------------------------------------------------------- Buttons (active low)
 * FMAIN:172-189 and ESP-IDF-5.5.1/02_button_example/main/main.c:22-24,68.
 * BOOT: BSP/esp32_s3_touch_lcd_1_54.h:126. The SCHEMATIC names IO0 "KEY_MINUS" and IO5 "KEY_PWR". */
#define BOARD_BTN_BOOT          GPIO_NUM_0
#define BOARD_BTN_PLUS          GPIO_NUM_4
#define BOARD_BTN_PWR           GPIO_NUM_5
#define BOARD_BTN_ACTIVE_LEVEL  0

/* ---------------------------------------------------------------- Power and battery
 * FACTORY/bsp_power_manager.c:14-16, 60-130, 180-205.
 *  - BAT_PWR_EN: output, driven HIGH at boot to keep battery power on; LOW = power off.
 *  - CHARGING:   input with pull-up; LOW while charging.
 *  - BAT_ADC:    ADC1 channel 0, 12 dB attenuation; battery volts = calibrated mV / 1000 x 3
 *                (on-board divider). Percent steps 3.52/3.64/3.76/3.88/4.0 V. */
#define BOARD_BAT_ADC           GPIO_NUM_1
#define BOARD_BAT_PWR_EN        GPIO_NUM_2
#define BOARD_CHARGING          GPIO_NUM_3
#define BOARD_BAT_DIVIDER       3.0f
