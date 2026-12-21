<!-- {"canonical_sha256": "57320bfa117539e5d75a5b50f8ba323e983d00dc4946e2ac8631967b9d988331", "canonical_source": "engineering:SloLFO/USB-MIDI-firmware-updates", "editing": "Edit the canonical Obsidian source; regenerate this copy.", "generated": true, "vault_commit": null} -->

# SloFo USB MIDI firmware updates

Firmware **2026.12.20.5**, ABI1, for the Waveshare RP2350-Matrix Rev E SloFo. The full image, preserved flash regions, USB return and MIDI identity have been verified on an assembled unit. The owner confirmed the display and encoder work, and the public Field Guide connected in desktop Chrome. Analog output qualification and an interrupted live MIDI installation remain separate checks.

## User flow

After one conventional USB installation of the new full bootstrap image, connect a USB data cable, open Field Guide in desktop Chrome or Edge, allow MIDI/SysEx, and choose Update. SloFo exposes firmware identification and update commands only: no musical MIDI messages, settings editor or field stream. The encoder remains its musical interface. USB work on rack modules uses rack power disconnected; disconnect USB before reconnecting rack power.

Already shipped units need one conventional migration. Recovery is still available through physical BOOTSEL, SDK vendor reset and1200baud CDC reset. Blank or unbootable units use the full UF2. A raw application or application-only UF2 is not a first-install image.

## Build and artifacts

Use [Pico SDK2.3.1](https://github.com/raspberrypi/pico-sdk/tree/2.3.1) with its [TinyUSB](https://github.com/hathach/tinyusb) dependency, CMake/Ninja and ARM GNU tools. Build `firmware` with the commands below. The default `slofo_update_package` target produces `build/release/{SloFO.uf2,SloFO-MIDI.bin,SloFO-loader.bin,metadata.json,SHA256SUMS}`.

```sh
cmake -S firmware -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPICO_NO_PICOTOOL=1
cmake --build build -j4
bash test.sh
```

Install **build/release/SloFO.uf2**. Do not convert `slow_lfo.elf` alone: that omits the resident loader. Set `PICO_TINYUSB_PATH` explicitly if TinyUSB is provided separately from the SDK. `firmware/package_update.py` checks linked vectors, ABI/version, payload sizes, UF2 family and bootstrap construction. The full UF2 includes loader, stored app and an erased metadata block, so an old staged intent cannot replace a fresh conventional install. Do not use the old command that converts only slow_lfo.elf for a first install: that ELF contains only the application.

[ArduinoJson7.4.3](https://github.com/bblanchon/ArduinoJson/tree/v7.4.3) is vendored with its upstream license; SHA256 uses the RP2350 SDK hardware implementation. No cryptographic primitive implementation was changed.

## Flash layout and recovery

- Resident loader:0x000000–0x00ffff.
- Application physical storage:0x010000, maximum0x1f0000bytes. The ROM maps this window to runtime XIP_BASE0x10000000; the app is linked at that runtime address, not its storage address.
- Application staging and metadata reads use the SDK untranslated flash alias, so ROM address translation cannot redirect them.
- Staging:0x800000, same maximum length.
- Commit metadata:0xfee000 sector.
- Last64KiB0xff0000–0xffffff remain reserved and untouched. Performance state stays in external SPI FRAM.

The MIDI session verifies model, hardware, ABI, address, size and four-part version, refuses downgrades and allows same-version reinstall. UID fences every nonidentity request. Begin invalidates commit metadata before touching staging. Each first chunk in a sector erases that sector; exact256byte chunks, ordered sequence/offset, matching previous-chunk retries and a short final chunk are supported. The complete staged image is SHA256 checked and must contain matching linked vectors, ABI and requested version before metadata is committed. No active-app sector is written during transfer.

CV is held at nominal zero while the update is active; performance and periodic FRAM writes pause. Abort, disconnect and120second inactivity leave the old app intact. After a verified commit, reboot runs the resident loader, which checks the committed stage and recopies the active application idempotently; a cut during that copy retries from the untouched stage on reboot. RP2350 launch uses ROM `rom_chain_image`, preserving the chip’s image-launch rules rather than the RP2040 vector-offset convention. Invalid launch enters USB BOOTSEL. A five-second startup watchdog also returns a stalled startup to BOOTSEL; it is disarmed after normal control initialization. Interrupts are explicitly restored at application entry before USB/timed waits. This is transfer/install recovery; no claim of automatic rollback from arbitrary future application logic faults is made.

## Validation and remaining gates

Host suite covers original FRAM/phase/encoder/display behavior plus staged metadata corruption, partial erase/program during installation, retry/idempotence, malformed release metadata, chunk order/duplicates, image-verification failures and timeouts. The actual ArduinoJson/SysEx runtime is compiled with ASan/UBSan against explicit hardware test doubles; it exercises identity/UID fences, nested release shape, strict numeric types, safe rejection before writes, valid begin/chunk acknowledgements, abort and allocator alignment. SHA and hardware stubs are not physical digest/USB evidence. Native ARM loader/application compile, correct linker addresses and packaged full/application byte coherence are separately checked. Packaging regression tests model the ROM storage-to-runtime mapping and reject the old storage-linked reset address even when it falls inside a large image. Physical flash/readback, MIDI identity and live Field Guide discovery were then exercised separately.

Remaining qualification: perform an actual Field Guide reinstall/update and reconnect, interrupt transfer and installation at agreed stages, verify saved FRAM state, and check all three CV outputs and recovery methods. Native USB installation, full readback, MIDI identity, Field Guide connection and front-panel display/encoder checks have passed on the initial unit. Exact unit identity and the project device gate are required before any write. Production registration and public publishing remain separate steps.
