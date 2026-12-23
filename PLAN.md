# Monster Pet — Project Plan

A tamagotchi-style voice assistant for the **Waveshare ESP32-S3-Touch-LCD-1.54-EN**.
The monster lives on the screen. It has needs that change over time, reacts to touch and motion,
and can talk with its owner through the mic and speaker.

> Monster name and look: **TBD**. Until they are chosen, use the placeholder name `Mochi`, a round
> blob with two big eyes. Keep name and personality in `main/pet/personality.h` so they are easy to change.

---

## 1. Hardware reference

| Part | Chip | Bus | Notes |
|---|---|---|---|
| MCU | ESP32-S3R8 | — | Dual-core LX7 @ 240 MHz, 8 MB PSRAM (octal), 16 MB flash |
| Display | ST7789, 1.54" IPS 240×240 | 4-wire SPI | Backlight pin: check demos |
| Touch | CST816 | I2C | Single touch, has built-in gesture register |
| Audio out | ES8311 codec + NS4150B amp | I2C (control) + I2S | Speaker on MX1.25 header |
| Audio in | ES7210 ADC, dual mic | I2C (control) + I2S | Supports AEC reference channel |
| IMU | QMI8658 (6-axis) | I2C | Shake, tilt, orientation, tap |
| RTC | **none** (schematic + I2C scan, 2026-12-04; Waveshare README is wrong) | — | Time from SNTP, kept by the ESP32-S3 internal RTC timer across resets/sleep, lost on power cut |
| Storage | TF card slot | SDMMC | Sprites, sounds |
| Buttons | BOOT, PWR, PLUS (user) | GPIO | |
| Power | Li-ion charger, MX1.25 battery header | — | -EN version ships **without** battery |
| USB | Native USB (USB-Serial-JTAG) | — | Not a UART bridge. Hold BOOT while plugging in if no port appears |

**Pin numbers are not in this file on purpose.** Phase 1 extracts them from Waveshare's
official examples into `main/board/board_pins.h`. Never guess a GPIO.

Official sources:
- Repo with examples and factory firmware: https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.54
- Docs: https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.54

---

## 2. Tech stack

- **Firmware:** C, **ESP-IDF v5.x** (use the version Waveshare's ESP-IDF examples target; record it in `README.md`).
- **Graphics:** LVGL v9 through `esp_lvgl_port`, with draw buffers in PSRAM.
- **Drivers (ESP Component Registry, preferred over hand-written ones):**
  - `esp_lcd` built-in ST7789 panel driver
  - `espressif/esp_lcd_touch_cst816s`
  - `espressif/esp_codec_dev` (ES8311 + ES7210)
  - a QMI8658 component, or a small driver ported from Waveshare's example
- **Voice (Phase 7):** `espressif/esp-sr` (WakeNet wake word, AFE with AEC and noise suppression).
- **Host tools (Python 3):**
  - `sim/`: pet-logic simulator for balancing stats quickly
  - `server/`: voice backend (speech-to-text, then LLM, then text-to-speech)
- **UI on the PC:** the same LVGL face code also builds on desktop with SDL, so the agent can render
  screenshots without the board.

MicroPython is used only as an optional playground (for example, testing the IMU or touch interactively).
It is **not** part of the shipped firmware. Flashing MicroPython replaces the pet firmware until you reflash.

---

## 3. Repository layout

```
monster-pet/
├── CLAUDE.md                 # rules for the coding agent
├── PLAN.md                   # this file
├── README.md                 # setup, build, flash, IDF version
├── firmware/                 # ESP-IDF project
│   ├── CMakeLists.txt
│   ├── sdkconfig.defaults    # PSRAM octal 80 MHz, 16 MB flash, CPU 240 MHz, LVGL options
│   ├── partitions.csv        # nvs + two OTA app slots + otadata + storage (littlefs for assets)
│   └── main/
│       ├── main.c            # init order and task startup only
│       ├── board/            # BSP: pins, bus init, one file per peripheral
│       ├── ui/               # LVGL face, expressions, menus, animations
│       ├── pet/              # pure-C pet model (NO ESP-IDF includes)
│       ├── input/            # touch gestures, buttons, IMU events → event queue
│       ├── audio/            # playback, SFX, mic capture
│       ├── net/              # Wi-Fi provisioning, SNTP, voice websocket client
│       └── power/            # sleep modes, battery monitoring
├── tools/                    # make_release.py: builds, checks and prepares a GitHub release
├── ui_sim/                   # SDL build of firmware/main/ui + pet for the desktop
├── sim/                      # Python pet-logic simulator
├── server/                   # Python voice backend
└── assets/                   # source sprites (PNG) and sounds (WAV) + conversion scripts
```

### Architecture rules
- **Event-driven core.** Input modules post events (`EV_TAP`, `EV_STROKE`, `EV_SHAKE`, `EV_BUTTON_PLUS`,
  `EV_VOICE_REPLY`, …) to one FreeRTOS queue. The pet task consumes them, updates state, and tells the UI
  which expression or animation to show.
- **`pet/` is pure C.** It takes events plus elapsed time and returns new state. No hardware calls, so it
  unit-tests on the host and mirrors `sim/`.
- **LVGL from one task only.** Every other task sends messages, or uses `lvgl_port_lock()`.
- **Pin 0 for UI, pin 1 for audio and network** (task core affinity) to keep animations smooth.

---

## 4. Phases

Each phase ends with a **demo the owner can flash and see**, plus a git commit.
Don't start the next phase until the owner confirms the demo works on the real board.

### Phase 0 — Setup and safety
- [x] Install ESP-IDF (version from Waveshare's examples) and record it in `README.md`.
- [x] Clone Waveshare's repo into `vendor/` (git-ignored, reference only).
- [x] Back up the original flash: `esptool.py --chip esp32s3 read_flash 0 ALL backup/original_16MB.bin`.
- [x] Build and flash one Waveshare ESP-IDF example unchanged, to prove the toolchain and board work.

**Demo:** the Waveshare example runs.

### Phase 1 — Board support layer (BSP)
- [x] Read Waveshare's ESP-IDF and Arduino examples. Extract every GPIO, I2C address, SPI and I2S
      setting into `board/board_pins.h`, with a comment pointing to the example file each value came from.
- [x] Shared I2C bus init: touch 0x15, ES8311 0x18, ES7210 0x40, QMI8658 0x6B all on one bus (confirmed by boot scan). No RTC.
- [x] `board_display.c`: ST7789 via `esp_lcd`, backlight PWM (LEDC), correct rotation and color order.
- [x] `board_touch.c`: CST816 via `esp_lcd_touch`, interrupt pin.
- [x] `board_audio.c`: ES8311 out + ES7210 in via `esp_codec_dev`, I2S full-duplex.
- [x] `board_imu.c` (readings OK on the board; axis directions and gyro offset: done in Phase 4 calibration;
      GPIO6 = INT1 wired and verified in Phase 8; not used as a wake source any more, owner's choice), `board_buttons.c` (BOOT/PLUS/PWR: click, double, long).
- [x] `board_battery.c` (ADC voltage → %): power latch on GPIO2 keeps the board on battery when USB is
      unplugged (confirmed with a battery fitted). Without a battery the reading is the charger output (~4.1–4.2 V).
- [x] `hw_test` mode (Kconfig option `PET_HW_TEST`, LVGL 9 screen): color bars, touch coordinates on screen, beep, mic level meter,
      IMU axes, uptime / system time, battery voltage.

**Demo:** the hardware test screen proves every peripheral works.

### Phase 2 — The face
- [x] LVGL via `esp_lvgl_port`. Two partial draw buffers (40 lines, internal DMA RAM), 30 FPS target: measured ~29 fps on the
      busiest expression (DIZZY) with -O2, 1 ms FreeRTOS tick, 16 ms refresh period; SPI stays 40 MHz (80 gave nothing).
- [x] Face drawn from simple shapes (body, eyes, pupils, eyelids, mouth). No bitmaps yet, so it scales and animates freely.
- [x] Idle behaviour: random blinks (2–6 s), pupils drift and look around, slow "breathing" scale.
- [x] Expression system: `EXPR_HAPPY, SAD, HUNGRY, SLEEPY, ASLEEP, ANGRY, DIZZY, SURPRISED, LOVE, SICK, TALKING, LISTENING`,
      with smooth transitions (eyelid/mouth tweening).
- [x] Pupils follow the finger while touching.
- [x] `ui_sim/`: SDL desktop build of the same UI code, plus a `--screenshot` flag so the agent can check visuals.
      Window (mouse = finger) confirmed; headless `--screenshot/--every/--expr/--demo/--touch`.

**Demo:** a living face that blinks, looks around, and watches your finger.

### Phase 3 — Pet brain
- [x] `pet_state_t`: `hunger, happiness, energy, hygiene, health` (0–100), `age_minutes`, `stage`
      (egg → baby → child → adult), `is_asleep`, `poop_count`, `last_update_epoch`, `name`, `personality_seed`.
- [x] Per-minute decay rates in one table (`pet_tuning.h`). Decay is slower while asleep.
- [x] Mood is derived from stats (not stored), and mood picks the idle expression (egg stage = an actual egg).
- [x] Catch-up on boot: apply elapsed real time since `last_update_epoch` (capped, so the pet never dies
      while switched off for a week). Only when the clock is valid; after a power cut (no time yet)
      resume from the saved state and catch up nothing. (Tested in host tests; on the board it runs once SNTP exists.)
- [x] Persist to NVS every 5 minutes and on every important change (wear-friendly).
- [x] No RTC chip: time comes from SNTP (Phase 6) and the ESP32-S3 internal RTC timer keeps it across
      resets and deep sleep. `pet/` gets a `time_valid` flag; until then it runs on uptime only.
- [x] Day/night: gets sleepy after 21:00 and wakes around 07:00 (configurable in `pet_tuning.h`; active once the clock is set).
- [x] `sim/pet_sim.py` mirrors the C logic and simulates days in seconds, to tune decay rates.
- [x] Host unit tests for `pet/` (plain CMake + Unity or similar).

**Demo:** stats change over time, the face reflects mood, and state survives a reboot.

### Phase 4 — Interaction
- [x] Gesture recognizer (own logic in `input/gesture.c`, host-tested; the CST816 gesture register isn't exposed by
      the touch driver and isn't needed): tap, long press,
      swipe up/down/left/right, **stroke** (slow repeated movement over the face = petting).
- [x] Actions (plus: PLUS double-click → stats (was double tap until 2026-12-08: taps now respond at once), BOOT → back, refusals show a short reason):
  - tap the face → pokes it (giggle, or annoyed if poked too much)
  - stroke → petting (+happiness, LOVE eyes)
  - swipe up → action menu: **Feed, Play, Clean, Sleep, Stats**
  - long press → wake it, or put it to sleep
  - PLUS button → open/close the menu
- [x] IMU events: shake → DIZZY; upside down → SURPRISED and complains; gentle rocking while sleepy → falls asleep;
      (axes + gyro offset from a guided calibration, Kconfig `PET_IMU_CAL`; motion ignored with the screen off)
      + owner request: lying flat, screen up, for 3 min → Mochi falls asleep (also with the screen off),
      only when it's sleepy (tired or night; changed 2026-12-08).
      Bored (changed 2026-12-08): no play/care for 2 h in daytime → sad "I'm bored..." when the screen comes on.
- [x] Stats screen with small bars and age.
- [x] First mini-game: "catch the snack" (tilt to move, cookies +1, stinky blobs cost a heart, 40 s; "Game" in the menu).
      Owner: a little hard, keep it that way.

**Demo:** you can fully care for the pet by touch and motion.

### Phase 5 — Sound
- [x] Playback service with a small queue; volume setting stored in NVS (PLUS held = volume step until Phase 6).
- [x] SFX: chirp, giggle, eat, burp, yawn, snore, sad whine, alert "I'm hungry" (+ happy, angry, surprised, hatch,
      click, catch, ouch), generated in code (`audio/sfx_synth.c`, host-tested, `sfx_export` writes WAVs to preview).
- [ ] Later, optional: WAV files from flash or the TF card.
- [x] Attention calls when a stat gets low (rate-limited, silent at night once the clock exists). Screen off: only the
      warning (hungry/sick) sounds.

**Demo:** the monster is noisy and cute.

### Phase 6 — Wi-Fi and time
- [x] Wi-Fi provisioning: SoftAP "Mochi-Setup" + captive web page (network, password, time zone). Credentials in NVS.
- [x] SNTP sync sets the system clock (internal RTC timer keeps it across resets/sleep). Time zone setting.
      Since 2026-12-08 the radio is off except for clock syncs (boot, daily 04:00, hourly without a clock, "Sync now").
- [x] Settings screen: Wi-Fi status, volume, brightness, reset pet (with confirmation).

**Demo:** set up Wi-Fi from a phone; the clock stays correct.

### Phase 7 — Voice
> **Postponed** by the owner (2026-12-04): skipped for now, Phase 8 goes first. Nothing below is started.

Device side:
- [ ] ESP-SR AFE with the ES7210 reference channel (AEC, so it doesn't hear itself), noise suppression, VAD.
- [ ] Wake word with WakeNet (pick a built-in word first; a custom name later) **and** a "tap to talk" fallback.
- [ ] LISTENING expression while recording; stream Opus (or 16 kHz PCM at first) over a WebSocket to the server.
- [ ] Receive TTS audio + a small JSON message (`{"expression": "HAPPY", "action": "none"}`), play the audio
      with a TALKING mouth animation driven by the audio level.

Server side (`server/`, Python, runs on the owner's PC or a small home server):
- [ ] FastAPI WebSocket endpoint.
- [ ] Pipeline: speech-to-text → LLM → text-to-speech. Each step behind a small interface so providers can be swapped
      (local Whisper / cloud STT; any LLM API; local or cloud TTS).
- [ ] Personality system prompt built from `personality` + current pet stats (sent by the device), so a hungry
      monster mentions food and a sleepy one yawns.
- [ ] The LLM can return limited actions (`set_timer`, `tell_time`, `play_sound`, `change_expression`), validated server-side.
- [ ] **API keys stay on the server, never on the device.** Shared secret token between device and server.

**Demo:** say the wake word, ask something, and the monster answers in character.

### Phase 8 — Power
- [x] Manual screen off/on with a short PWR press (`power/power_screen.c`: backlight off, ST7789 sleep, LVGL paused).
      Done early at the owner's request (2026-12-04). Mochi dozes off before the screen goes dark and opens its
      eyes when it comes back (look only, the pet's sleep state doesn't change).
- [x] Screen dims after 20 s idle (face at ~15 fps), turns off after 90 s (Mochi dozes off first). The pet logic keeps running.
      Woken by a tap or a button (a PWR-off only by PWR); picking it up no longer wakes it (owner, 2026-12-08).
- [x] Light sleep with wake on touch interrupt or a button (`power/power_sleep.c`; IMU motion wake removed at the owner's request):
      screen off + idle → light sleep, 30 s timer for pet time; ~90 % of dark time asleep on battery (2026-12-08).
      IMU low-power mode (WoM setup) uses Waveshare SensorLib's CTRL9 handshake (chip rev 0x7C ≠ QMI8658C datasheet).
      Speaker codec + amp off after 2 s without sound; mic (ES7210) off until voice.
- [x] Battery tuning (2026-12-08, see README "Power and battery"): CPU 80-240 MHz frequency scaling,
      brightness/volume scaled (100 % = 80 % real, default 35 % real), shutdown at 3.40 V.
      No sleep while a PC is on USB (Kconfig `PET_SLEEP_ON_USB` / `PET_SLEEP_DEBUG` for testing).
- [x] Battery % from ADC (always shown top-right when not charging), low-battery reaction (sleepy, toast, warning
      sound at ≤15 %), charging indicator.
- [~] Measure current in each mode and record it in `README.md`. **Skipped** by the owner (2026-12-08);
      estimates in `docs/battery_improv.md` section 12.

**Demo:** runs for hours on a battery (once one is attached).

### Phase 8b — Over-the-air updates (owner, 2026-12-21; pulled forward from Phase 9)
Decisions: firmware comes from GitHub Releases of the public repo `Shadowaker/PK_pet`; the owner makes
releases by hand on github.com (no CLI). The board checks at start-up, at the daily 04:00 clock sync and on
"Check for update", and installs only when the owner taps Install. While an update waits, Mochi reminds
every hour (not at night, in a game or a menu; with the screen off, at the next screen-on). Firmware is
signed (RSA-3072, key git-ignored, no eFuses). Versioning rules: README "Versions and releases"; first
version 0.9.0.
- [x] Step 1 (the last USB flash): partition table with two 4 MB app slots + otadata (`nvs` and `phy_init`
      unchanged, so the pet and Wi-Fi survive; the unused `storage` shrinks), bootloader with app rollback,
      signing on (key made first), `firmware/version.txt` = 0.9.0. A new firmware marks itself valid only
      after ~30 s of running (screen, touch, pet task); a crash or reset before that = back to the old one.
      Flashed 2026-12-22: boots 0.9.0 from `ota_0`, same pet, Wi-Fi network kept, 0 boot errors. A USB
      flash is marked valid by the bootloader at once; the 30 s trial only applies to firmware installed
      over the air, so it gets tested in Step 3.
- [x] Step 2: updater (`net/net_ota.c`): `version.json` from `releases/latest/download/`, version compare,
      `monster_pet.bin` over HTTPS (ESP-IDF certificate bundle, TLS buffers in PSRAM), progress, restart.
      Only with battery ≥ 30 % or charging; pet saved first; no light sleep meanwhile; `usb_only` → "needs USB".
      Settings page 4 "Updates": version + build date, last check, status, Check / Install button;
      "Updating…" screen with a progress bar (checked in ui_sim first). Hourly reminder.
      Flashed 2026-12-23: the check reaches GitHub (HTTP 404, no release yet) and the Updates page says
      "No release published yet". Install, progress screen and reminder get their first real run in Step 3.
- [ ] Step 3: `tools/make_release.py` (build, verify the signature, check the version, write
      `release/vX.Y.Z/` with `monster_pet.bin` + `version.json`). First real update: the owner publishes
      0.9.1 and the board installs it. Rollback test: a build that crashes at start-up goes back by itself.
      2026-12-23: `make_release.py` written; every stop tested (tampered image, wrong version, project
      or chip, another key, test-mode build, bad notes, uncommitted changes); `version.txt` = 0.9.1.
      2026-12-23: first real update done: v0.9.1 published, installed from the Updates page, confirmed
      itself after the 30 s trial, next check "up to date". Rollback test postponed (owner): still open.

**Demo:** publish a release on GitHub, tap "Check for update" on Mochi, and it updates itself.

### Phase 9 — Polish and growth (open-ended)
- [ ] Evolution: the adult form depends on how it was raised (well cared for, spoiled, neglected).
- [ ] Bitmap sprite sets per life stage, loaded from the TF card.
- [ ] More mini-games, achievements, birthday celebration.
- [ ] Optional: a 3D-printed case or ears. (OTA updates moved to Phase 8b.)

---

## 5. Risks and decisions

| Risk | Mitigation |
|---|---|
| Wrong pins → nothing works | Phase 1 copies pins only from Waveshare examples, then the hardware test proves them |
| Internal RAM too small for LVGL + Wi-Fi + ESP-SR | Big buffers in PSRAM; check `heap_caps` free memory at each phase |
| Choppy animation during voice | UI and audio/network on different cores; stream audio in small chunks |
| Monster hears itself talk | ES7210 AEC reference channel + mute wake word while speaking |
| Flash wear from frequent saves | Save every 5 min + on important events only |
| Bricking fear | ROM bootloader always available (BOOT button); factory firmware in Waveshare's `Firmware/` folder |

---

## 6. Open questions for the owner
1. Monster name and look (body shape, colours, eyes, horns or ears?).
2. Personality: sweet, grumpy, sarcastic, shy…? Which language does it speak?
3. Voice backend: cloud services (easier, costs a little) or local models on the PC (free, needs a decent machine)?
4. Should it be able to "die" or just get sick and sad? (Suggestion: no death, just very dramatic sulking.)
