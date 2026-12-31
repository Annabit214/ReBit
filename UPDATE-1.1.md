# ReBit 1.1 — Live BIOS values

## Changes and reasons

- Replaced Image with Values so the app starts with the machine it is running on. The GUI automatically consumes the same JSON inventory available from the shell. Added a Known only filter and kept Truncated for unsupported records.
- Stopped showing the MSI example on unrelated machines. Checked firmware identity, selected variable store identifiers, sizes, offsets, field types and choice codes to distinguish stored values from possible choices. Offline files cannot trigger live lookups.
- Added Read chip on Overview and Values. The confirmed background command checks for portable chassis, serializes chip reads, preserves existing dumps and reloads results after success.

## Checks

- Built and checksum-verified the ISO. Tested the Values tab in QEMU UEFI and legacy mode, the known filter, read confirmation and failure on an unsupported virtual chipset.
- Read 11 live fields on a Gigabyte desktop without probing its flash chip. Tested two matching reads and a repeated scan with libflashrom's dummy programmer, MSI's 16 MiB image and synthetic EFI values for A-XMP and fan speed.
- Ran firmware, image and live fixture tests, including sanitizer checks on live decoding, mismatched versions, wrong store sizes, invalid offsets and offline files.

## Limits

- No physical chip probe or USB boot test for this build. Unsupported hardware can freeze during probing. Save work first and see [hardware precautions](FIRMWARE.md).
- Linux cannot expose all firmware menus. Private variables, callbacks, bit fields and inactive alternatives may leave settings unknown or show stored values that differ from applied hardware state. No pre-boot collector or new write support in this release.
