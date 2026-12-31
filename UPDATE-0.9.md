# ReBit 0.9 — BIOS and firmware

## Changes and reasons

- Split the BIOS app into Overview, Monitor, Boot, Advanced and Setup so board identity, live readings and editable settings are easier to find. Added larger text, keyboard navigation and a compact layout.
- Show board model, firmware version and date, CPU, usable memory, boot mode, Secure Boot and TPM status where available. Keep unidentified sensor channels generic to avoid guessing their location.
- Added Boot Manager timeout alongside boot order and one-time boot. Added a confirmed request to enter native firmware setup on restart, with cancellation, for settings available only through the motherboard UI.
- Added vendor firmware attributes, including Dell and Lenovo drivers. Check the current value, allowed choices, permissions and locks before changing a supported choice.
- Added terminal access through rebit-bios and documented firmware interfaces and design references in FIRMWARE.md.

## Checks

- Built the ISO and verified its SHA-256 checksum. Tested the compact layout at 640×480 and previewed hardware detection using read-only board data.
- Ran isolated firmware tests covering EFI flags, malformed inputs, sensor readings, authentication restrictions and stale settings. Ran disk queue regression checks.
- Tested QEMU with OVMF, including the dashboard, timeout, scheduling and cancelling setup, and a restart into the firmware picker. Selecting EFI Firmware Setup opened the native menus.
- Booted the final ISO with legacy BIOS and verified manual setup guidance and disabled UEFI setup requests.

## Limits

- Firmware setup runs after restart. Availability depends on the boot mode and firmware. Some boards require a startup key.
- Advanced shows up to 512 readable driver settings. Only eligible enumerated choices are editable. Vendor-specific options such as memory profiles may require native setup.
- Hardware firmware writes and physical USB boot were not tested for this version. Vendor attribute editing was tested with fixtures.
