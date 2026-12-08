#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Light sleep while the screen is off. The whole chip pauses (CPU, FreeRTOS ticks, peripherals
 * clocks); RAM, PSRAM and the esp_timer clock are kept, so time-based logic just sees time jump.
 * Wakes on the timer, a button (the button component's power-save wake pins), the charger
 * starting (CHARGING line low), and optionally a touch (CST816 INT, low).
 * Call from one task only (the pet task). */

typedef enum {
    POWER_WAKE_NONE,      /* did not sleep (a wake line was already active, or sleep failed) */
    POWER_WAKE_TIMER,
    POWER_WAKE_TOUCH,
    POWER_WAKE_BUTTON,
    POWER_WAKE_CHARGER,   /* charging started (cable plugged in) */
} power_wake_t;

/* Why the screen-off loop did not sleep (counted for the log, see power_sleep_note_blocked). */
typedef enum {
    POWER_BLOCK_AWAKE_WINDOW,   /* just woke: time for a click / motion check */
    POWER_BLOCK_QUEUE,          /* pet events waiting */
    POWER_BLOCK_AUDIO,
    POWER_BLOCK_BUTTONS,        /* button component busy */
    POWER_BLOCK_SAVE,           /* a save is pending */
    POWER_BLOCK_USB,            /* PC on USB */
    POWER_BLOCK_NET,            /* clock sync over Wi-Fi running */
    POWER_BLOCK_CHARGING,       /* on USB power: stay awake so a PC can find the serial port */
    POWER_BLOCK_LINE_TOUCH,     /* wake line already active: touch INT low */
    POWER_BLOCK_LINE_BUTTON,
    POWER_BLOCK_COUNT,
} power_block_t;

void power_sleep_note_blocked(power_block_t why);

/* Once at start, after the board drivers: keeps the driven board pins (battery latch, LCD,
 * touch reset, amplifier, I2C, I2S out) as they are during sleep instead of floating. */
esp_err_t power_sleep_init(void);

/* Sleep for up to max_ms. wake_on_touch: a touch wakes it too. Returns why it woke. */
power_wake_t power_sleep_light(uint32_t max_ms, bool wake_on_touch);

/* A PC is talking to the USB port (start-of-frame packets seen). Light sleep would drop the
 * USB serial port on the ESP32-S3, so callers stay awake then. A plain USB charger: false. */
bool power_sleep_usb_host(void);

/* Totals since boot, for the log: number of sleeps and time spent asleep. */
void power_sleep_totals(uint32_t *count, uint32_t *asleep_s);

const char *power_wake_name(power_wake_t w);
