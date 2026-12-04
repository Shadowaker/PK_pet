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

The pure-C modules (`pet/`, `input/gesture.c`, `input/motion*.c`, `game/`) have tests that run on
the PC (Unity is taken from ESP-IDF):
```
cmake -S tests/pet_host -B tests/pet_host/build -G Ninja
cmake --build tests/pet_host/build
for t in pet_tests gesture_tests motion_cal_tests motion_tests snack_game_tests; do tests/pet_host/build/$t | tail -1; done
```
`sim/pet_sim.py` mirrors the C model and reads its numbers from `pet_tuning.h`:
```
python3 sim/pet_sim.py --scenario care --days 3 --every 120   # also: neglect, feed_only
python3 sim/pet_sim.py --check     # C and Python must give the same history (build tests first)
```
