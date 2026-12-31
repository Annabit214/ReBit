# ReBit 1.6

## Firmware

- Discover setup and tuning stores from live UEFI forms. The probe uses the same rules across boards so an image-specific offset table is unnecessary. Run `rebit-bios probe` to inspect memory selectors, visibility conditions and fan callback flags. [Save and compare two boots](FIRMWARE.md#comparing-two-boots) to check what persisted.
- Prefer live candidates over inactive duplicates. Memory shows reported module speeds and profile explanations. Cooling describes missing PWM controls. Board controls offers reading and setup shortcuts when no Linux settings driver exists.
- Group Stored values, Preboot and Other records by topic and original menu. Keep unnamed fields separate. Sort fans by channel within each source and page through Sensors.

## Boot and USB

- Check the current boot entry outside BootOrder. Offer a verified USB loader fallback when the firmware lists only installed operating systems. Selecting it can add an EFI entry outside BootOrder and sets BootNext for one restart.
- Added `rebit-usb` to measure actual block activity without periodic background probes. ReBit already loads into RAM. File management, disk scans and USB detection can read media on demand.

## Tests and limits

- Booted 256 MiB QEMU guests in UEFI and legacy mode. Removed the USB registration from disposable OVMF, used the new picker and verified the EFI loader as BootCurrent after reboot. Observed over 60 seconds without virtual USB disk activity after startup. Verified ISO SHA-256.
- Passed preboot, live, image, guide, firmware, sensor ordering and topic tests. Verified independent synthetic EXPO forms, missing data, PWM differences and five simulated selector states using the local MSI IFR. On 2,938 reference rows, 628 were unnamed or opcodes and 199 remained in Other settings.
- No physical board or stick tested. Callback flags reveal neither vendor code nor the correct save sequence. Automatic MSI writes remain unavailable. Save guide still requires manual firmware entry and saving. An inferred selector may be inactive. English prompt matching and limited expression support can miss controls.
- The fallback expects one matching ReBit USB with a readable GPT EFI partition. EFI entries may persist or become stale after reflashing. The Debian GRUB configuration is unchanged.
