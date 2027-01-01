# ReBit 1.9

## Changes and reasons

- Preserve a reported zero first temperature in four-point CPU PWM curves. The old lower bound hid the whole editor. Keep that threshold fixed and retain ordering, unit and readback checks.
- Recognize more XMP, EXPO, DOCP and CPU fan driver labels across boards. Require unambiguous fields. Load firmware attributes before inventory generation and count recognized writable fields in probe reports.
- Add **Review → Save targets** and `rebit-bios probe plan`. Compare manual targets and the original readings against a later UEFI boot. Mark unresolved profile readings and fan modes unverified. [Usage](FIRMWARE.md#tuning-and-review)
- Group more DRAM timings, training controls, power limits, certificates and storage options. The updated rules classified 128 of 240 previously uncategorized rows in the supplied inventory.

## Tests and limitations

- Verified ISO checksum and booted UEFI and legacy QEMU at 256 MiB. Replayed 59 reported readings in a disposable VM fixture. Staged a PWM change and saved targets to a virtual FAT USB. Comparison showed seven matches and one difference. The release contains no fixture or supplied reports.
- Passed image, preboot, live inventory, firmware, guide, topic, probe and six simulated selector state tests. A simulated Linux driver accepted a PWM increase and rejected a decrease. Tested hidden profiles, invalid plans, mode changes and zero thresholds.
- No physical motherboard or USB writes. Automatic saving still requires a supported writable driver. Saving a report, targets or the optional MSI guide does not apply firmware settings. A single baseline cannot verify persistence, identify a hidden active selector or establish how a vendor callback works.
