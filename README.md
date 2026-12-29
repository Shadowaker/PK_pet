# Monster Pet

A tamagotchi-style voice pet for the Waveshare **ESP32-S3-Touch-LCD-1.54-EN**. See `PLAN.md`.

## Toolchain

- **ESP-IDF v5.5.1** — matches Waveshare's examples
  (`vendor/ESP32-S3-Touch-LCD-1.54/examples/ESP32-S3-Touch-LCD-1.54-demo/ESP-IDF-5.5.1/`).
- Installed at `~/esp/esp-idf`. Load it in each new shell:
  ```
  . ~/esp/esp-idf/export.sh
  ```
- Linux: your user must be in the `dialout` group to open `/dev/ttyACM0`.

## Reference code

Waveshare's official repo is cloned (git-ignored) into `vendor/`:
```
git clone --depth 1 https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.54 vendor/ESP32-S3-Touch-LCD-1.54
```

## Flash backup

Before writing anything to the board, the original 16 MB flash is saved (git-ignored):
```
mkdir -p backup
esptool.py --chip esp32s3 -p /dev/ttyACM0 read_flash 0 ALL backup/original_16MB.bin
```
Backup taken 2026-12-04: 16777216 bytes,
SHA-256 `3252553f340b90338450200f234bcad7a31532219cabe170d5636e59c8805fd6`
(check with `sha256sum backup/original_16MB.bin`).

To restore it:
```
esptool.py --chip esp32s3 -p /dev/ttyACM0 write_flash 0 backup/original_16MB.bin
```

## Build and flash

```
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```
If the board doesn't show up as a port: hold BOOT, plug in USB, release BOOT.

The build signs the firmware and needs the signing key `keys/mochi_signing_key.pem` (see
"Signing" below); without it the build stops. `idf.py flash` writes the app into the first slot
(`ota_0`) and resets the update state, so the board starts the USB-flashed firmware.

## Versions and releases

> Status: working. 0.9.1 was the first over-the-air update (2026-12-23); the rollback test
> (PLAN.md Phase 8b step 3) is still to do. The rules apply from version 0.9.0 on.

### Versioning rules
- The version lives in one file: `firmware/version.txt`. ESP-IDF builds it into the firmware; the board
  shows it in the boot log and on the Settings "Updates" page.
- Format `MAJOR.MINOR.PATCH`, first version `0.9.0`.
  - **PATCH** (0.9.0 → 0.9.1): fixes and tuning.
  - **MINOR** (0.9.3 → 0.10.0, PATCH back to 0): new features or behaviour (a game, evolution, voice…).
  - **MAJOR**: `1.0.0` when the owner decides Mochi is finished; after that, for big changes.
- The board installs an update only if it is **strictly newer** than what it runs. It never goes back to
  an older version by itself; USB flashing installs any version.
- A release that can't be installed over the air (new partition table or bootloader) says so in its
  `version.json` (`"usb_only": true`). The board then only shows that it exists ("needs USB").
- A published version is never changed: no re-used or moved tags, no replaced files. A broken release
  is fixed by a new PATCH release.
- Builds flashed over USB between releases keep the current number; the build date on the Updates page
  tells them apart. `version.txt` is raised in the commit that becomes the release.

### Making a release (by hand on github.com)
1. Set `firmware/version.txt` to the new version, commit and push.
2. On the PC that has the signing key, in an ESP-IDF shell:
   ```
   python3 tools/make_release.py --notes "Fixes the stuck menu"
   ```
   It builds the firmware, checks it and writes `monster_pet.bin` + `version.json` into
   `release/vX.Y.Z/` (git-ignored). It stops if `firmware/` has uncommitted changes, if the version
   isn't newer than the latest release or its tag already exists on GitHub, if a test mode
   (`PET_HW_TEST`, `PET_IMU_CAL`, …) is on, if the image doesn't carry the version, or if the
   signature isn't from the key the boards trust. `--check` runs every check and writes nothing;
   `--usb-only` marks a release with a new partition table or bootloader.
   `version.json` looks like this (`usb_only` and `notes` may be left out; other keys are ignored):
   ```json
   { "version": "0.9.1", "usb_only": false, "notes": "Fixes the stuck menu" }
   ```
   `notes` is one short line, plain ASCII (Mochi's font has nothing else), about 50 characters at
   most to fit on the Updates page (`ui_sim/build/ui_sim --settings --page 3 --upd install --notes "…"`
   shows how it looks).
3. On github.com: Releases → Draft a new release → tag `vX.Y.Z` (new tag on `main`), title `vX.Y.Z`,
   short notes, attach `monster_pet.bin` and `version.json`, keep "Set as the latest release" ticked,
   Publish. Not a draft or pre-release: the board only looks at the latest release.
4. The board finds it at its next check (start-up, the 04:00 clock sync, or "Check for update"). Mochi
   reminds you every hour until it is installed.

### How the board updates
- **Checking.** Every Wi-Fi session also asks GitHub for `releases/latest/download/version.json`:
  the start-up session, the daily 04:00 clock sync, "Sync now", and "Check for update" on the
  Settings page "Updates" (the fourth page). The page shows the running version, its build date, the
  result of the last check and one button.
- **Installing** happens only when you tap "Install x.y.z". Mochi needs at least 30 % battery or a
  charger; the pet is saved first. The "Updating..." screen shows the download; nothing else can be
  done meanwhile. The file is `releases/download/vX.Y.Z/monster_pet.bin`: it must carry the version
  `version.json` named and a signature from the same key, or it is thrown away and Mochi keeps the
  old firmware. On success Mochi restarts into the new firmware ("Updated to x.y.z!").
- **Trial run.** A new firmware must run for 30 s; a crash or reset before that brings the old one
  back at the next start. The Updates page then says so, and Mochi doesn't remind you of that version.
- **Reminders.** While an update waits, Mochi tells you once an hour (not at night, in a game or over
  a menu; with the screen off, soon after it comes on).
- The repository is the Kconfig option `PET_OTA_REPO_URL` ("Monster Pet" menu); a fork sets its own.

### Signing
- One RSA-3072 key, `keys/mochi_signing_key.pem`. It is git-ignored and lives only on the owner's PC;
  keep an offline backup (password manager or USB stick).
- Every build is signed with it. The board installs an update only if it is signed with the same key
  as the firmware it is running; anything else is rejected and the current firmware keeps running.
- No eFuses are burned, so USB flashing always works. If the key is lost: make a new one, flash once
  over USB, carry on.
- Building from a clone without the key: make your own
  (`espsecure.py generate_signing_key --version 2 --scheme rsa3072 keys/mochi_signing_key.pem`).
  A board flashed with it accepts only releases signed with that key.

## Desktop UI simulator (`ui_sim/`)

Builds the firmware's LVGL UI (`firmware/main/ui/`) for the PC, using the same LVGL sources
(run `idf.py reconfigure` in `firmware/` once so `managed_components/` exists).
For the window you need SDL2: `sudo apt install libsdl2-dev`.
```
cmake -S ui_sim -B ui_sim/build -G Ninja
cmake --build ui_sim/build
ui_sim/build/ui_sim                                   # window, 2x zoom, mouse = finger
ui_sim/build/ui_sim --screenshot face.png --ms 1500   # headless PNG after 1.5 s of UI time
ui_sim/build/ui_sim --screenshot 'f_%04d.png' --ms 6000 --every 100   # frame sequence
#   more options: --expr NAME   --demo   --touch X,Y
python3 ui_sim/contact_sheet.py sheet.png f_*.png    # tile frames into one image
```

## Pet logic: host tests and simulator

The pure-C modules (`pet/`, `input/gesture.c`, `input/motion*.c`, `game/`, `audio/sfx_synth.c`,
`ota/ota_version.c`) have tests that run on
the PC (Unity is taken from ESP-IDF):
```
cmake -S tests/pet_host -B tests/pet_host/build -G Ninja
cmake --build tests/pet_host/build
for t in pet_tests gesture_tests motion_cal_tests motion_tests snack_game_tests sfx_tests ota_version_tests; do tests/pet_host/build/$t | tail -1; done
```
`sim/pet_sim.py` mirrors the C model and reads its numbers from `pet_tuning.h`:
```
python3 sim/pet_sim.py --scenario care --days 3 --every 120   # also: neglect, feed_only
python3 sim/pet_sim.py --check     # C and Python must give the same history (build tests first)
```

## Power and battery

Battery: 3.7 V 1000 mAh LiPo (803040, 1S) on the MX1.25 header. Code: `firmware/main/power/`,
`app/pet_service.c` (timings), `board/board_battery.c` (ADC, power latch).

### Brightness and volume (owner's choice, 2026-12-08)
Both settings go from 0/10 % to 100 % in Settings, but they are **scaled** to save battery and
spare the speaker:

| Setting | 100 % on the slider = | Default (new install / after this change) |
|---|---|---|
| Brightness | 80 % real backlight (`POWER_SCREEN_MAX_HW_PCT`, `power/power_screen.h`) | 44 % = **35 % real** (`POWER_SCREEN_DEFAULT_PCT`) |
| Volume | 80 % codec volume (`MAX_CODEC_VOL`, `audio/audio_service.c`) | 44 % = **35 % real** (`DEFAULT_VOLUME`) |

Saved in NVS as `screen/bright2` and `audio/vol2` (new keys: older saved values were on the old
scale and are ignored). The hardware test (`PET_HW_TEST`) still uses the full backlight range.

### Screen timing
- No use for **20 s**: the screen dims to a quarter of its backlight and the face animates at
  ~15 fps instead of ~30.
- No use for **90 s**: Mochi dozes off and the screen turns off. Never during a game or Wi-Fi setup.
- Wakes on a **tap** or **any button**. Picking the board up does **not** wake it (owner's choice).
  After a PWR press only PWR turns it back on.

### Screen off
- Light sleep whenever nothing is going on; a timer wakes it every 30 s for pet time, the
  battery check and attention calls (~90 % or more of dark time asleep, measured 2026-12-08).
- (Wi-Fi: see below, the radio is off anyway.)
- IMU in low-power accelerometer mode (one reading per wake keeps "lying flat -> dozes off" working).
- No light sleep while a PC is on USB (the ESP32-S3's USB serial port can't survive it), nor
  while charging. Plugging in a cable wakes the board (charging line, GPIO3), so a PC finds the
  port within a second or two even if the board was asleep.

### Wi-Fi: clock syncs only
The radio is off except for ~6 s sync sessions: at boot, daily at 04:00 (if that fails, once more
24 h after the last good sync), every hour while the clock isn't set, and on Settings → **Sync now**.
No retrying in between. Each sync logs the clock drift. Details: `docs/battery_improv.md` section 4.
Settings → **Set up Wi-Fi** forgets the saved network first, so an old one isn't tried again, even
if setup is cancelled.

### Always
- CPU frequency scaling: 240 MHz while a frame or a sound is rendered (or Wi-Fi needs it),
  80 MHz otherwise (`esp_pm_configure` in `main.c`).
- Speaker codec and amplifier switch off 2 s after the last sound; the microphone ADC is off
  (until voice, Phase 7).

### Battery
- Icon top-right; at <= 15 % (not charging) Mochi gets sleepy, shows a toast and warns every 10 min.
- **Empty: <= 3.40 V** (smoothed) for 3 readings in a row (90 s), not charging: Mochi says goodbye,
  the pet is saved and the board switches its own power off (power latch) to protect the LiPo.
  Charge it, then press PWR (or plug in USB) to start again.
- Rough life (estimated from datasheet figures, **not measured**): screen on ~9-14 h; with about
  an hour of screen per day, ~5 days between charges.

### Diagnostics
- Every minute: `pet: power: up … s, light sleep N times, … s asleep, battery … %`.
- Sleep totals survive a reset (RTC memory). Opening the serial port with DTR low resets the board;
  the next boot then logs `power_sleep: previous run: …` (wake causes, and why it stayed awake).
  `idf.py monitor --no-reset` reads the log without resetting.
- Kconfig (Monster Pet menu): `PET_SLEEP_ON_USB` (sleep even with a PC attached; the serial port
  drops), `PET_SLEEP_DEBUG` (stay up 3 s after every wake and log it).

## License

Copyright (C) 2026 Shadowaker

Monster Pet is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License as published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version. It is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE. The full text is in [`LICENSE`](LICENSE).

The license covers what is in this repository, except `firmware/components/dns_server/`:
Espressif's example code, `Unlicense OR CC0-1.0` (file headers).

Not in this repository, so not covered by it; each keeps its own license:
- ESP-IDF (installed separately, see "Toolchain"), including its Wi-Fi and radio drivers, which
  Espressif ships as binary libraries: Apache-2.0.
- The components ESP-IDF downloads at build time (`firmware/managed_components/`, git-ignored):
  Apache-2.0 (Espressif's and Waveshare's components) and MIT (LVGL).

The release firmware (`monster_pet.bin`) is built from all of these together; Apache-2.0 and MIT
code may be combined with GPLv3 code.
