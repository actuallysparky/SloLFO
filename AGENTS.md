# SloFO — agent instructions

SloFO is an RP2350-Matrix Eurorack instrument with a Rack companion. Read README.md and the relevant firmware/hardware documentation before changes.

- Preserve the RP2350 pin map, flash-journal reservation, output timing, voltage-mode semantics and shared-phase waveform behavior. Historical RP2040 and BearCV designs are separate targets.
- Run ./test.sh for the host-side control contract. Use the firmware CMake project with the configured Pico SDK and keep build output ignored.
- For vcv changes, use its Makefile with the configured Rack SDK. Regenerate its panel before packaging a panel change.
- Preserve saved hand-routed CAD and manufacturing identities. Check native KiCad ERC/DRC, netlist parity and assembly mappings before releasing changed fabrication files.
- Firmware/build tests do not establish LED orientation, divider/rail accuracy, PWM-to-jack voltage, persistence, power-cut recovery or first-article fit.
- Never identify a flash target by port or mounted-volume name alone; verify hardware identity and require authorization before device operations.
- BOM purchasing annotations and maintained documentation have their own authority. Reconcile approved exports rather than treating an old review BOM as a current order.

## Agent-assisted collaboration

These instructions make AI-assisted development and review visible. Preserve accurate human, agent and upstream attribution; do not imply sole authorship or manufacture contributor identities. Keep secrets, personal details, device identities and private operational records out of the published source.
