# Target board

This firmware is written for **one board only**:

> **Waveshare ESP32-S3-Touch-LCD-1.54-EN**
> Product docs: https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.54
> Official examples: https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.54
> (local copy, git-ignored: `vendor/ESP32-S3-Touch-LCD-1.54/`)

All pins, bus settings and chip setups come from Waveshare's examples for this board or from a
datasheet, and each one is cited in `firmware/main/board/board_pins.h`. They were confirmed on the
real board with the hardware test screen (Phase 1). **Don't flash it onto any other board.**

---

## Not compatible

| Board | Why not |
|---|---|
| **Waveshare ESP32-S3-LCD-1.54** (no "Touch") | The same repo has examples for it (`ESP32-S3-LCD-1.54-demo`), but it has no touch controller: tapping, petting, the menu and tap-to-wake would not work. Its pins have not been checked against ours. |
| Other ESP32-S3 boards with an ST7789 | Different pins: the firmware would drive the wrong GPIOs. |
| ESP32 / ESP32-C3 / C6 / … | Different chip; the project targets `esp32s3` only. |

---

## Board summary

| Part | Chip | Bus | Notes |
|---|---|---|---|
| MCU | ESP32-S3R8, chip revision v0.2 | – | Dual core 240 MHz, **8 MB octal PSRAM**, **16 MB flash** |
| Display | ST7789, 1.54" IPS 240×240 | SPI2, 40 MHz, mode 3 | Colour inversion on, backlight PWM (LEDC 5 kHz) |
| Touch | CST816S | I2C 0x15 | Single touch, interrupt line |
| Speaker | ES8311 codec + NS4150B amplifier | I2C 0x18 + I2S | Speaker on the MX1.25 header |
| Microphones | ES7210 ADC, dual mic | I2C 0x40 + I2S (TDM) | Unused until voice (Phase 7) |
| IMU | QMI8658, **revision 0x7C** | I2C 0x6B | See "Known quirks" |
| RTC chip | **none** | – | Waveshare's README lists one; the schematic and an I2C scan show there isn't. Time comes from Wi-Fi (SNTP). |
| SD card | TF slot | SDMMC 4-bit | Not used yet |
| Buttons | BOOT, PLUS, PWR | GPIO, active low | |
| Battery | Li-ion charger, MX1.25 header | ADC + latch | The **-EN version ships without a battery** |
| USB | Native USB (USB-Serial-JTAG) | – | Not a UART bridge |

Battery used with this board: 3.7 V 1000 mAh LiPo, 803040, 1S.

---

## Pins

From `firmware/main/board/board_pins.h` (sources cited there).

| Function | GPIO |
|---|---|
| I2C SDA / SCL (touch, codecs, IMU), 400 kHz | 42 / 41 |
| LCD SCLK / MOSI / CS / DC / RST / backlight | 38 / 39 / 21 / 45 / 40 / 46 |
| Touch INT / RST | 48 / 47 |
| I2S MCLK / BCLK / WS / DIN (mic) / DOUT (speaker) | 8 / 9 / 10 / 11 / 12 |
| Speaker amplifier enable (NS4150B) | 7 |
| IMU INT1 | 6 |
| SD CLK / CMD / D0 / D1 / D2 / D3 | 16 / 15 / 17 / 18 / 13 / 14 |
| Buttons BOOT / PLUS / PWR | 0 / 4 / 5 |
| Battery voltage (ADC1 ch0, ×3 divider) | 1 |
| Battery power latch (high = stay on) | 2 |
| Charging status (low = charging) | 3 |

---

## Toolchain

| | |
|---|---|
| Framework | **ESP-IDF v5.5.1** (the version Waveshare's examples use) |
| Target | `idf.py set-target esp32s3` |
| Graphics | LVGL 9 via `espressif/esp_lvgl_port` |
| Flash layout | `firmware/partitions.csv`: nvs, phy_init (both unchanged since Phase 1), ota_0 + ota_1 app slots (4 MB each), otadata, storage (~7.9 MB). Since 2026-12-21 (Phase 8b) |

A full backup of the board's original flash is in `backup/` (made in Phase 0, before anything was flashed).

---

## Known quirks of this board

- **IMU is not a QMI8658C.** The chip reports revision 0x7C and does not follow the QMI8658C
  datasheet's CTRL9 handshake. The working protocol comes from Waveshare's SensorLib, and
  `board/board_imu.c` explains it (see also `docs/battery_improv.md` section 5.2).
- **Battery power latch (GPIO2).** It must stay high or the board turns itself off on battery,
  including during light sleep (`power/power_sleep.c` keeps it driven).
- **USB serial and light sleep.** The USB serial port drops while the chip sleeps, so the firmware
  doesn't sleep while a PC is connected.
- **Opening the serial port can reset the board** (DTR low while RTS is high). Use
  `idf.py monitor --no-reset` to read the log without a reset.
- **No port showing up?** Hold BOOT, plug in USB, release BOOT (ROM download mode).
- **Battery reading without a battery** shows the charger's output (~4.1–4.2 V), not a real level.
- **Hidden boot messages (on purpose).** The touch driver (via `esp_lvgl_port`) and each of the 3
  buttons (`espressif/button`, power-save mode) install ESP-IDF's shared GPIO interrupt service
  "just in case", and ESP-IDF logs every install after the first as
  `E gpio: gpio_install_isr_service(...): GPIO isr service already installed`. That was 5 red lines
  at every boot. They are harmless, and they can't be avoided from our code: there's no API to ask
  whether the service is installed, and changing ESP-IDF or the managed components isn't durable.
  So the `gpio` log tag is switched off **only around those calls** (`ui/ui_lvgl.c` touch setup,
  `board/board_buttons.c` button creation) and restored right after. Every call is still checked
  with `ESP_ERROR_CHECK`, so a real failure still stops the boot with an error. (Owner's decision,
  2026-12-08.)
