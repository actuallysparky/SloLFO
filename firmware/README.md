<!-- {"canonical_sha256": "d9c7e596d48f30e24fb54e09527e04a9de7dbc20cad704984d255ab8962f984c", "canonical_source": "engineering:SloLFO/USB-MIDI-firmware-updates", "editing": "Edit the canonical Obsidian source; regenerate this copy.", "generated": true, "vault_commit": null} -->

# SloFo USB MIDI firmware updates

Firmware **2026.12.28.2**, ABI1, for the Waveshare RP2350-Matrix Rev E SloFo. USB MIDI upgrade from2026.12.20.5, same-version reinstall, exact returned identity/version/build, full flash readback and a genuine USB power cycle have passed on an assembled unit retaining the older resident loader. The owner confirmed the waveform and encoder work normally. Analog output qualification and a power cut during active installation remain separate checks.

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

Remaining qualification: interrupt transfer and installation at agreed stages and check all three analog CV outputs. Real MIDI upgrade/reinstall/reconnect, full readback, protected-area preservation and cold power return have passed; automated failure tests cover partial writes and retry behavior. Exact unit identity and the project device gate are required before a write. Production sale acceptance remains a separate step.

## Startup storage check

On the first successful boot for a firmware version, SloFo reads FRAM, verifies a patterned write/readback in an inactive journal slot, and records the pass without erasing saved settings. A large green checkmark appears for three seconds, then the normal display returns. Later boots on the same version skip the extra test and checkmark. A new firmware version repeats the check.

A failed probe, read, write or verification keeps the existing red bottom-right pixel lit until the next reboot. Normal CV and controls continue; further FRAM writes stop for that boot. The green display is nonblocking, so USB and CV can run during it. Host tests cover version receipts, saved state, write/readback faults and interrupted writes; the owner verified the first/subsequent startup display behavior on an assembled module.

## MIDI image alignment and completion

Every SloFo MIDI payload includes0xff padding to complete4096byte flash sectors. Its declared size and SHA256 cover the padded bytes, and its bytes match the application region in the full UF2. This is required for installed loaders that pass the payload size to the RP2350 ROM's flash-mapping window. New loaders also round their launch windows to whole sectors. The updater rejects unaligned images before changing flash, and Field Guide's browser and site assembly reject them too.

The browser's finish acknowledgement certifies staging, not a successful boot. Field Guide retains a waiting status until the same controller UID/model/hardware reports the requested version and build. An identical reinstall additionally requires observed USB MIDI disconnection/re-enumeration. A failed confirmation keeps recovery guidance visible; it never reports a completed update just because the transfer finished. The browser does not abort an already-committed installation.


## Automatic scale handoffs

Firmware 2026.12.29.1 lets the encoder traverse the complete one-minute to64-month range without tapping between units. The boundaries are60minutes↔2hours,24hours↔1½days and64days↔3fixed30-day months(90days). The absolute endpoints clamp instead of wrapping. Tapping still selects a unit without changing period; subsequent turns remain monotonic even when the current period lies outside the manually selected range. Phase is reanchored at the old rate before the duration changes, keeping all three CV shapes aligned.

The outgoing scale determines the handoff animation: minutes/hours use a circular wipe; days/months use a row wipe. Shortening reverses the wipe. The renderer reveals the actual incoming value behind a new-color edge, accepts turns during the transition, and preserves the existing storage-status overlay priority. These display changes do not pause CV or change voltage modes. The owner tested the candidate on hardware and approved the firmware behavior.

[User manual](../docs/SloFO-User-Manual.pdf)
