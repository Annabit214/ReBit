# ReBit 1.5

## Changes and reasons

- Replaced Tune and the tab strip with a settings sidebar, clickable hardware cards, dedicated Memory and Cooling pages and inline board controls. Review sits immediately above Setup.
- Removed the sample fan curve because it could be mistaken for real motherboard readings. Show controller details when no usable curve exists.
- Supported drivers can lower CPU Fan1 thresholds and raise PWM duty. Review checks choices and curve ordering before applying and reading changes back.
- Added a one-time MSI preboot guide so reviewed targets survive a restart. See [requirements and commands](FIRMWARE.md#tuning-and-review).

## Limits

- Save guide stores a reminder in EFI NVRAM. Applying a profile or curve on MSI still requires manual entry and saving in firmware. The 7C51 v1.30 reference contains multiple A-XMP selectors and fan callbacks. Matching a page does not identify an active selector or verify the write procedure.
- Driver Apply occurs immediately and can partially succeed. No physical MSI tests or USB writes.

## Checks

- Booted the release under QEMU with UEFI and legacy BIOS. Verified missing-control states and ISO checksum.
- Passed preboot, live, image, firmware, guide and MSI form signature tests.
- Disposable QEMU fixtures verified Profile 1, P1 at 29 C and 50% driver readback, plus a separate UEFI guide restart, display and one-time removal. Release builds exclude simulated controls.
