# Battery improvements (Phase 8, 2026-12-08)

This document describes everything done to make Mochi run longer on battery: what was changed,
why, where it lives in the code, what went wrong on the way, and what was verified on the board.

> **Measured vs. estimated.** The sleep behaviour and timings below were checked on the real
> board. Current draw was **not** measured (the owner chose to skip that step), so every mA figure
> and every battery-life number here is an **estimate** from typical datasheet values.

---

## 1. Starting point

| Item | Value |
|---|---|
| Board | Waveshare ESP32-S3-Touch-LCD-1.54 (ESP32-S3R8, 8 MB PSRAM, 16 MB flash) |
| Battery | 3.7 V 1000 mAh LiPo, 803040, 1S, on the MX1.25 header |
| Already in place before this work | Screen dims after 30 s and turns off after 2 min of no use; PWR toggles the screen; battery icon and low-battery warning |

With the screen off, the ESP32-S3 itself still ran at full power. The Wi-Fi radio stayed
connected, the IMU sampled at 50 Hz, and the audio codecs and speaker amplifier were powered
all the time. Turning the screen off only saved the backlight.

---

## 2. Overview of the changes

| # | Change | Effect (estimated) | Main files |
|---|---|---|---|
| 1 | Light sleep while the screen is off | Biggest saving: the chip sleeps ~90 % or more of dark time | `power/power_sleep.c`, `app/pet_service.c` |
| 2 | Wi-Fi radio off except for short clock syncs (boot, daily 04:00, "Sync now") | Removes the radio's draw almost completely, screen on or off | `net/net_wifi.c`, `net/net_time.c`, `app/pet_service.c` |
| 3 | IMU in low-power accelerometer mode while asleep | Gyro off, accel at 21 Hz low power | `board/board_imu.c`, `input/input_motion.c` |
| 4 | Speaker codec + amplifier off when idle, microphone off | A few mA saved at all times | `board/board_audio.c`, `audio/audio_service.c` |
| 5 | CPU frequency scaling 80–240 MHz | Lower draw while the screen is on and idle | `main.c`, `ui/ui_lvgl.c`, `audio/audio_service.c` |
| 6 | Half frame rate while dimmed | Less CPU work when nobody looks closely | `ui/ui_face.c`, `app/pet_service.c` |
| 7 | Shorter timeouts (dim 20 s, off 90 s) | Screen on for less time | `app/pet_service.c` |
| 8 | Brightness and volume scaled (max 80 %, default 35 % real) | Lower backlight and speaker power by default | `power/power_screen.*`, `audio/audio_service.c` |
| 9 | Shutdown when the battery is empty | Protects the LiPo from deep discharge | `app/pet_service.c` |
| 10 | Screen no longer wakes when the board is picked up | Fewer accidental screen-ons (owner's request) | `main.c`, `power/power_sleep.c` |
| 11 | Diagnostics that survive a reset | Lets the owner verify sleep on battery | `power/power_sleep.c` |

All file paths below are relative to `firmware/main/`.

---

## 3. Light sleep while the screen is off

### 3.1 How it works

When the screen is off, the pet task (`pet_service.c`, `maybe_sleep()`) puts the chip into
**light sleep** whenever nothing is going on. In light sleep the CPUs, the FreeRTOS tick and the
peripheral clocks stop, but RAM and PSRAM keep their contents. The chip continues from where it
stopped, so no state is lost.

The board does **not** sleep while any of these is true:

| Condition | Why |
|---|---|
| Less than 1 s since a touch or button wake | Time for the button component to recognise a click / double click / long press |
| Pet events are waiting in the queue | They must be handled first |
| A sound is queued or playing, or the speaker is still powered | The sound would stop; the speaker-off countdown can't run during sleep |
| A button is pressed or still being decoded | Same as above |
| A save to flash is pending | Saves happen 2 s after an important change |
| A PC is connected over USB | See 3.4 |
| The battery is charging | On USB power anyway; keeps the USB port reachable (see 3.4) |
| A wake line is already active | Sleep would end immediately |

**Wake sources:**

| Source | Pin | When |
|---|---|---|
| Timer | – | Every 30 s (`SLEEP_MAX_MS`): pet time, battery check, attention calls, saving, one IMU reading |
| Touch | GPIO48 (CST816 INT, active low) | Only after the screen went off by itself (not after a PWR press) |
| Buttons BOOT / PLUS / PWR | GPIO0 / GPIO4 / GPIO5 (active low) | Always |
| Charger | GPIO3 (CHARGING, low while charging) | Always: a cable was plugged in |

After a timer wake the board does its work in a few milliseconds and goes back to sleep. A touch
after an automatic screen-off turns the screen on. A button press is handled as before: PWR
toggles the screen, PLUS/BOOT wake it after an automatic screen-off.

All logic that depends on time uses `esp_timer`, which ESP-IDF corrects after light sleep. So pet
stats keep decaying at the right rate while the board sleeps.

### 3.2 Pins that must keep their level during sleep (important fix)

With `CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND=y` (the ESP32-S3 default), ESP-IDF switches **every
GPIO to "disabled, floating" during light sleep** (`esp_hw_support/sleep_gpio.c`).
`gpio_config()` does not change that. On this board that would have been fatal: the **battery
power latch (GPIO2)** would float, and **on battery the board would switch itself off the first
time it slept**.

`power_sleep_init()` therefore calls `gpio_sleep_sel_dis()` on every pin that drives something,
so these pins keep their normal configuration during sleep:

| Pins | Why |
|---|---|
| GPIO2 `BAT_PWR_EN` | Battery power latch: must stay high |
| GPIO46, 21, 45, 40, 38, 39 | LCD backlight, CS, DC, reset, SCLK, MOSI: no reset or stray signals into the panel |
| GPIO47 | Touch reset |
| GPIO7, 8, 9, 10, 12 | Amplifier enable, I2S MCLK / BCLK / WS / DOUT |
| GPIO42, 41 | I2C SDA / SCL |

Wake pins are excluded from the floating switch by `gpio_wakeup_enable()` itself.

### 3.3 Buttons

The `espressif/button` component has a **power-save mode** (`enable_power_save = true` in
`board_buttons.c`). In this mode:

- The 5 ms scan timer stops while no button is pressed, so it doesn't run during sleep.
- A level interrupt restarts the timer when a button is pressed.
- The button pins are registered as light-sleep wake sources.

Without power-save mode the scan timer would have replayed all its missed ticks right after a
long sleep, and a short click could have been decoded as a long press.

`board_buttons_busy()` tells the pet task whether a button is pressed or still being decoded. It
is set on the first "press down" event and cleared by the component's "entered power save"
callback.

### 3.4 USB

On the ESP32-S3 the USB serial port (USB-Serial-JTAG) does not survive light sleep: ESP-IDF
powers its pads down (`SOC_USB_SERIAL_JTAG_SUPPORT_LIGHT_SLEEP` is not set), and the PC sees the
port disappear. So the board does **not** sleep while a PC is connected. This is detected with
`usb_serial_jtag_is_connected()`, which watches for the USB start-of-frame packets a PC sends.
A plain USB charger sends no packets, so the board still sleeps on a wall charger.

For testing, Kconfig `PET_SLEEP_ON_USB` lets it sleep anyway (the serial port then drops while
asleep).

**Plugging in while asleep (fixed 2026-12-08).** A sleeping board's USB pads are off, and its
30 s timer wakes last only milliseconds, so a PC never saw it and it never noticed the PC. Now the
charging line (GPIO3) is a wake source, and the board doesn't sleep while charging. Plugging in
wakes it, and the PC finds the port. Remaining gap: with a **full** battery the charger signal is
off, so a sleeping board plugged into a PC still needs a tap or a button press to show up.

### 3.5 Touch interrupt handling

`gpio_wakeup_enable()` changes the pin's interrupt type to a level type. For the touch pin
(normally a falling-edge interrupt used by the LVGL touch driver) this would flood the CPU with
interrupts while a finger is down. So `power_sleep_light()`:

1. disables the touch interrupt and enables the low-level wake-up,
2. sleeps,
3. reads all wake lines immediately (a touch pulse can be short),
4. disables the wake-up, restores the falling-edge interrupt and re-enables it.

Because the touch interrupt was masked during sleep, the waking tap is reported to the pet task
directly (`s_touch_woke`).

### 3.6 Results on the board

| Test | Result |
|---|---|
| USB, sleep forced on, 30 min | Up 1798 s, slept 51 times, 1521 s asleep; the chip's uptime matched the PC clock |
| Battery, 4 min dark (owner, 15:24–15:28) | 8 sleeps, 216 s asleep; uptime matched the wall clock (booted 15:18:05, flashed at 15:18) |
| Wakes | Tap, buttons: all work. (Motion wake also worked before it was removed, see section 10.) |

The time spent awake per timer wake is a few milliseconds. The rest of the dark time is spent
asleep.

One earlier battery run showed only one sleep and 6 s counted. It could not be reproduced and is
probably down to how that test was done. The diagnostics (section 11) stay in the firmware so it
would be caught if it happens again.

---

## 4. Wi-Fi only for clock syncs

Until voice (Phase 7), Wi-Fi is only used to set the clock, so the radio is **off** except for short
**sync sessions** (owner's decision, 2026-12-08). A first version only switched it off while the
screen was off. The current one keeps it off with the screen on too.

### 4.1 Session (`net_wifi_sync()`)
1. Radio on, join the saved network (reconnect every 3 s inside the session).
2. On "got IP", the pet service starts SNTP (`net_time_sync_begin()`).
3. On the time server's answer, the clock is set, SNTP stopped and the radio switched off
   (`net_wifi_sync_done()` → state `NET_IDLE`).
4. If that hasn't happened after **45 s**, the session ends as `NET_OFFLINE` with the radio off.
   There is no retrying beyond the session.

Measured on the board: radio on for **about 6 s** per sync (2.6 s → 8.4 s after boot).
The board doesn't light-sleep while a session runs (`POWER_BLOCK_NET`).

### 4.2 Schedule (`sync_tick()` in `app/pet_service.c`)

| When | |
|---|---|
| Boot | Once, if a network is saved |
| Daily | At **04:00** local time (`SYNC_HOUR`) |
| 04:00 failed | Once more, **24 h after the last successful sync** |
| Clock not set at all (after a power cut) | **Every hour** until it works (`SYNC_NO_CLOCK_S`) |
| Settings → **Sync now** | On demand; a toast reports "Clock synced!" or "Can't reach Wi-Fi" |
| After saving a network in the setup page | Right away |

Setup mode (the "Mochi-Setup" network) turns the radio on for as long as the setup screen is open.
Pressing **Set up Wi-Fi** forgets the saved network first. If setup is cancelled without saving a
new one, the state is `Not set up` and no session runs until a network is saved.

### 4.3 Drift
Each sync logs how far the board's clock was off, e.g.
`net_time: clock drift: +3.2 s (24.0 h since the last sync)`. While awake the clock runs from the
crystal. During light sleep it runs from the internal RC oscillator, which is less precise. After
a few days the log shows whether once a day is enough.

The clock keeps running across resets and sleep (ESP32-S3 RTC timer). Only a power cut loses it.

### 4.4 Settings, Wi-Fi page
Status line: `HomeNet - synced 04:12` (`synced Mon 04:12` if not today), `Syncing with HomeNet...`,
`Can't reach HomeNet`, or `Not set up`. Two buttons: **Set up Wi-Fi** and **Sync now**.

---

## 5. IMU (QMI8658) low-power mode

### 5.1 What it does now

While the board sleeps, the IMU is switched to its **wake-on-motion (WoM) configuration**: gyro off,
accelerometer in its **low-power 21 Hz** mode (typ. 42 µA instead of ~1 mA for accel + gyro).
On every 30 s timer wake one accelerometer reading is taken (`input_motion_poll()`) and fed to the
motion detector, so **"lying flat, screen up, for 3 min → Mochi dozes off" still works** with the
screen off. When the screen turns on, the IMU goes back to normal (8 g, 512 dps, 125 Hz).

The IMU's interrupt is **not** a wake source any more (section 10). Its WoM setting is now only
used as the low-power accelerometer mode.

### 5.2 Datasheet vs. Waveshare's library (important finding)

The WoM setup follows the **QMI8658C datasheet Rev 0.6** (QST's PDF, linked as `QMI8658C.pdf` from
Waveshare's wiki page for this board; not kept in the repository):

- **Pins:** package pin 4 = INT1 (section 1.5), wired to GPIO6 on this board.
- **Procedure (section 9.4, Fig. 10):**
  1. Disable the sensors: `CTRL7 = 0`.
  2. Set the accelerometer rate and range in `CTRL2`.
  3. Write the threshold in mg to `CAL1_L` (0x0B).
  4. Write the interrupt pin, start level and blanking to `CAL1_H` (0x0C).
  5. Send CTRL9 command `0x08`.
  6. Enable the accelerometer.
- **Exit (section 9.6):** `CTRL7 = 0`, then threshold 0 and CTRL9 `0x08`.

But the **CTRL9 command handshake from that datasheet did not work on this board**: STATUS1 bit 0
("command done") never set and the command timed out. The chip reports **revision 0x7C** and behaves
like the newer QMI8658**A**. The working protocol comes from **Waveshare's own library for this
board**, SensorLib (`SensorQMI8658.hpp`, in Waveshare's Arduino examples):

| Step | QMI8658C datasheet | What works on this board (SensorLib) |
|---|---|---|
| Wait for "command done" | `STATUS1` (0x2F) bit 0 | `STATUSINT` (0x2D) bit 7 |
| Acknowledge | reading STATUS1 | write `0x00` (ACK) to `CTRL9`, wait for bit 7 to clear |
| INT1 output | always active | `CTRL1` bit 3 must be set |

The Waveshare ESP-IDF component's own `qmi8658_enable_wake_on_motion()` skips the CTRL9 command
entirely, so it was not used. The IMU also keeps its power across an ESP32 reset, so
`board_imu_init()` clears any leftover WoM setting at boot.

---

## 6. Audio: codec and amplifier off when idle, microphone off

The ES8311 (speaker DAC), the NS4150B amplifier and the ES7210 (microphone ADC) were powered
permanently. Now (`board/board_audio.c`, `audio/audio_service.c`):

- **Speaker:** switched on before a sound, off **2 s** after the last one (`IDLE_OFF_MS`).
  `board_audio_speaker_power()` uses the ES8311's own enable: off mutes it, switches the amplifier
  off through its enable pin (GPIO7) and suspends the codec. Then it stops the I2S TX channel.
  The `esp_codec_dev` stream is opened **once** at boot and never closed. Its open path disables
  the I2S channel unconditionally, which made the I2S driver log
  `i2s_channel_disable ... not enabled yet` at every re-open.
- **Microphone:** in normal mode the I2S receive channel isn't created at all, and the ES7210 is
  put into standby (inputs, ADCs and clocks powered down) right after boot. Nothing records until
  voice (Phase 7). Only the hardware test (`board_audio_init(true)`) sets the mic up.
- The board stays awake until the speaker is off, because the 2 s countdown runs on FreeRTOS
  ticks, which stop during light sleep.
- `audio_is_busy()` also covers the I2S DMA tail: 6 × 240 frames = 90 ms at 16 kHz is still
  playing after the last write returns (`DMA_TAIL_MS` = 100).

---

## 7. CPU frequency scaling

`esp_pm_configure()` in `main.c`, with `CONFIG_PM_ENABLE=y`:

| Setting | Value |
|---|---|
| Maximum | 240 MHz |
| Minimum | 80 MHz (still from the PLL, so APB stays 80 MHz and LEDC/SPI/I2C timing is unchanged) |
| Automatic light sleep | off (`power_sleep` does it explicitly) |

The CPU only runs at 240 MHz while something holds an `ESP_PM_CPU_FREQ_MAX` lock:

- **LVGL rendering**: lock taken on `LV_EVENT_REFR_START`, released on `LV_EVENT_REFR_READY`
  (`ui_lvgl.c`), so each frame still renders at full speed.
- **Sound rendering**: lock held while a sound effect is generated and written (`audio_service.c`).
- **Wi-Fi**: the driver takes its own locks.

Checked on the board: frame render time stayed at ~14–15 ms (same as at a fixed 240 MHz),
~43 refreshes/s.

---

## 8. Screen

### 8.1 Timings (`pet_service.c`)

| | Before | Now |
|---|---|---|
| Dim | after 30 s | after **20 s** (`DIM_AFTER_MS`) |
| Off (Mochi dozes off first) | after 2 min | after **90 s** (`OFF_AFTER_MS`) |

Never during a game or the Wi-Fi setup.

### 8.2 Half frame rate while dimmed

`ui_face_set_slow()` changes the face's animation timer from 33 ms (~30 fps) to 66 ms (~15 fps)
when the screen dims, and back when it brightens. The animations are time-based, so they keep
their speed and just get fewer frames. Checked in `ui_sim` (face renders unchanged).

### 8.3 Brightness and volume scaling (owner's choice)

| Setting | Slider 100 % = | Default |
|---|---|---|
| Brightness | 80 % real backlight (`POWER_SCREEN_MAX_HW_PCT`) | 44 % = 35 % real (`POWER_SCREEN_DEFAULT_PCT`) |
| Volume | 80 % codec volume (`MAX_CODEC_VOL`) | 44 % = 35 % real (`DEFAULT_VOLUME`) |

- **Dimmed screen:** a quarter of the real backlight level, at least 5 %.
- **Storage:** new NVS keys `screen/bright2` and `audio/vol2`. Values saved under the old keys
  were on the old scale and are ignored, so every board starts at the new defaults.
- **Hardware test:** `PET_HW_TEST` still uses the full backlight range.

---

## 9. Empty-battery shutdown

In `battery_tick()` (every 30 s):

1. **Trigger:** the smoothed battery voltage is **≤ 3.40 V** (`BATT_OFF_V`) for **3 readings in a
   row** (`BATT_OFF_READS`, about 90 s) while not charging.
2. **Goodbye:** if the screen is on, Mochi looks sleepy, shows "Bye... charge me!" and sounds the
   warning (3 s).
3. **Save:** the pet is saved to flash.
4. **Power off:** the screen turns off and the board releases its battery power latch
   (`board_battery_power_off()`, GPIO2 low).
5. **On USB power:** the latch can't cut the power, so after 2 s the board logs that, restores
   the screen and carries on.

The board's battery percentage comes in coarse steps (1/20/40/60/80/100 %, from Waveshare's
`bsp_power_manager.c`), which is why the cut-off uses the voltage. 3.40 V under load is a usual
safe end point for a LiPo. It is a tuning value, not a hardware fact.

**Not yet seen on the board:** this only fires when the battery really runs down.

The existing low-battery warning is unchanged: at ≤ 15 % (not charging), Mochi gets sleepy, shows
a toast and sounds the warning every 10 min.

---

## 10. Picking up no longer wakes the screen

Originally the IMU's WoM interrupt (INT1 → GPIO6) was a light-sleep wake source. After a motion
wake the gyro ran for 2 s, and only a real pick-up (`MOTION_MOVED`, gyro > 40 dps) turned the
screen on. At the owner's request this was removed:

- GPIO6 is no longer a wake source, and the 2 s motion check is gone.
- `MOTION_MOVED` now only counts as activity while the screen is **on** (holding the board keeps
  it from dimming).
- The screen turns on only with a **tap** (after an automatic screen-off) or a **button**.

---

## 11. Diagnostics

| What | Where |
|---|---|
| Every minute: `pet: power: up … s, light sleep N times, … s asleep, battery … %` | Serial log |
| After any reset: `power_sleep: previous run: up …, light sleep N times, … s asleep; woke by timer/touch/button …` and `not slept because …` (awake window, events, audio, buttons, save, USB, wake line) | Serial log at boot |
| `PET_SLEEP_ON_USB` | Kconfig: sleep even with a PC attached |
| `PET_SLEEP_DEBUG` | Kconfig: stay up 3 s after each wake and log it (to compare with the PC clock) |

The totals live in **RTC memory** (`RTC_NOINIT_ATTR`), which survives every reset except a power
cut. This was needed because **opening the serial port can reset the board**. Opening it with DTR
low while RTS is high triggers the ESP32-S3's USB reset, and that wiped the counters of the first
battery test. Opening the port with both lines left asserted (pyserial's default, or
`idf.py monitor --no-reset`) does not reset it.

---

## 12. Estimated battery life (not measured)

Estimated current, from typical datasheet values:

| Mode | Estimate |
|---|---|
| Screen on (35 % backlight, radio off, frequency scaling) | ~60–90 mA |
| Screen off, light sleep (average) | ~3–6 mA |
| One clock sync | ~6 s at ~100 mA ≈ 0.2 mAh: negligible |

With the 1000 mAh battery (about 850 mAh usable before the warning and cut-off):

| Use | Estimate |
|---|---|
| Screen on all the time | ~9–14 h |
| Screen off all the time | ~6–10 days |
| About 1 h of screen per day | **~5 days** |

To replace these with real numbers: measure the current in series with the battery in each mode
(screen on, dimmed, dark) and record it in `README.md`.

---

## 13. Tuning values at a glance

| Value | Default | File |
|---|---|---|
| `SLEEP_MAX_MS` (timer wake) | 30000 | `app/pet_service.c` |
| `SYNC_HOUR` / `SYNC_NO_CLOCK_S` | 4 / 3600 | `app/pet_service.c` |
| `SESSION_MS` (Wi-Fi sync session limit) | 45000 | `net/net_wifi.c` |
| `WAKE_AWAKE_MS` (awake after touch/button wake) | 1000 | `app/pet_service.c` |
| `DIM_AFTER_MS` / `OFF_AFTER_MS` | 20000 / 90000 | `app/pet_service.c` |
| `BATT_OFF_V` / `BATT_OFF_READS` | 3.40 V / 3 | `app/pet_service.c` |
| `POWER_SCREEN_MAX_HW_PCT` / `POWER_SCREEN_DEFAULT_PCT` | 80 / 44 | `power/power_screen.h` |
| `MAX_CODEC_VOL` / `DEFAULT_VOLUME` | 80 / 44 | `audio/audio_service.c` |
| `IDLE_OFF_MS` (speaker off) | 2000 | `audio/audio_service.c` |
| `FRAME_MS` / `FRAME_SLOW_MS` | 33 / 66 | `ui/ui_face.c` |
| CPU min / max | 80 / 240 MHz | `main.c` |

---

## 14. Known leftovers

- `E gpio: gpio_install_isr_service … already installed` (5× at boot) is now **hidden** around the
  calls that cause it (see `docs/board.md`, "Known quirks"). The I2S errors were fixed (section 6).
  The boot log has no error lines.
- Current draw is not measured, skipped by the owner (section 12).
- The empty-battery shutdown has not fired on the board yet (section 9).
