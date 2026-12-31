# ReBit 1.2 — UEFI preboot reader

## Changes and reasons

- Added a read-only GRUB reader to the normal UEFI Desktop and Terminal entries to collect setup forms, selected driver buffers and EFI variables before Linux loses boot-service access.
- Added BIOS → Preboot and `rebit-bios preboot` to distinguish boot-time values from runtime readings. Unsupported records go to Truncated. Existing live readings and optional chip scans remain separate.
- Added a UEFI Desktop entry without the reader for incompatible boards. No raw firmware file is retained after startup.

## Tests

- Booted the USB ISO in QEMU with 256 MiB RAM in normal UEFI, UEFI without the reader and legacy BIOS modes. Verified the GUI, search, terminal JSON and fallback messages.
- OVMF returned 41,330 bytes in 10 package lists, 7 form packages, 7 variables and 2 driver buffers. ReBit displayed values for 12 of 15 rows, including boot order and preferred resolution. The remaining three were unknown.
- Passed malformed and truncated handoff tests, simulated MSI field decoding and mismatched-version checks, sanitizer checks on the handoff fixtures, and the prior image, live and firmware regression tests. Verified the ISO checksum.

## Limits

- Tested with virtual firmware and fixtures. Physical USB boot and manufacturer callbacks on real boards remain unverified.
- Only published forms and supported buffers can be read. The partial snapshot cannot serve as a BIOS backup. No new editing functionality is enabled. See [firmware details and recovery](FIRMWARE.md#uefi-preboot-reader).
