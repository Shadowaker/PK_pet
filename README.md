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
