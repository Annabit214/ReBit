# ReBit 1.0 — Read-only BIOS inspector

## What changed and why

- Added an optional, confirmed full-chip read with two matching passes and an offline ROM parser. A file can be inspected even when the chipset denies direct access.
- Added searchable Image and Truncated tabs, details, question IDs and raw form export. Distinct IDs help distinguish repeated names. Unresolved and vendor records stay available for later support.
- Added an optional local MSI reference catalog for reproducible testing without physical hardware. The Git repository excludes firmware images and generated catalogs.
- Added the NCT6775 sensor driver for compatible hardware, MSI startup key guidance and UEFI or Legacy labels in GRUB to help diagnose boot mode.

## Checks

- Built the ISO and verified SHA-256. Booted QEMU with 256 MiB in UEFI and legacy modes. Tested search, details, Truncated and failure on an unsupported virtual chipset.
- Parsed the 16 MiB MSI E7C51AMS.130 reference. Found 19 form packages, 2,196 recognized question records and 742 other records. Checked A-XMP choices, fan labels and 32,356 raw IFR instructions.
- Simulated chip reads with libflashrom's dummy programmer and byte-compared the result to the reference. Tested malformed, shortened, missing-string and symlink inputs, preserved indexes after failed scans, and ran firmware fixtures and sanitizer checks.

## Limitations

- Full-length acquisition depends on the platform. No physical chip probe, flash write or hardware boot test was performed for this release.
- Image definitions are partial and can include hidden or duplicate entries. They do not establish the installed settings. No new firmware editing or fan control is enabled. Sensor compatibility on MS-7C51 remains unverified.
- See [Firmware](FIRMWARE.md) for RAM limits, privacy, hardware warnings and inspection commands.
