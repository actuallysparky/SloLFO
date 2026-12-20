# SloFO firmware

Firmware for the Waveshare RP2350-Matrix SloFO Rev E carrier. Bipolar is the factory default on a new unit; saved settings are retained. Use the full UF2 for both a first installation and an upgrade.

With rack power disconnected, hold BOOT while connecting USB, then release it. Copy the full SloFO UF2 onto the RP2350 BOOTSEL drive. Wait for the drive to disappear and the module to restart. This is firmware installation; it does not register a production serial or validate analog outputs.

## Build

Use [Pico SDK 2.3.1](https://github.com/raspberrypi/pico-sdk/tree/2.3.1), including its [TinyUSB](https://github.com/hathach/tinyusb) dependency, CMake, Ninja, an ARM GNU embedded toolchain and picotool. Set PICO_SDK_PATH to the SDK checkout.

```sh
cmake -S firmware -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPICO_NO_PICOTOOL=1
cmake --build build -j4
picotool uf2 convert build/slow_lfo.elf SloFO-2026.12.18-2.uf2 --family rp2350-arm-s
bash test.sh
```

Keep the published checksum alongside the UF2. External SPI FRAM settings are preserved by firmware installation. Hardware pin maps and flash bounds are enforced by the board header and image checks.

Third-party license notices are retained in [third-party/](third-party/).
