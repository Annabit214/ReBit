# ReBit 1.3 — Firmware browser and tuning review

## Changes and reasons

- Grouped Values, Preboot and Truncated by menu and source to make large inventories navigable. Search expands matching groups. Click a question for guidance and decoded firmware help where available.
- Split the Truncated count into preboot records, UEFI metadata and other records. A row can be a duplicate, an action or an unknown opcode.
- Compared image questions against native preboot records by menu, name and question ID. Excluded MSI reference-derived mappings to avoid counting the reference against itself.
- Added Tune for XMP and a four-point CPU Fan1 chart. Manual drafts remain available when the driver cannot write. Example points are labeled.
- Added Review, removal, clear, typed confirmation, validation before writes and driver readback. Advanced now stages choices. The terminal accepts multiple key/value pairs in one rebit-bios set command.
- Separated programmer, chip detection and read failures in chip diagnostics. The optional chip command remains independent of the boot snapshot.

## Verification

- QEMU USB boot with 256 MiB in UEFI and legacy modes. Checked grouping, search, click-through help and source counts under OVMF. Staged two manual plans under legacy and verified Apply stayed disabled.
- Disposable QEMU test image with simulated firmware attributes. Staged Profile 1 and P1 from 40% to 50%, cancelled confirmation, applied and verified both driver values. Repeated after adding full curve validation.
- Passed test-preboot.sh, test-image.sh, test-live.sh, test-firmware.c and release checksum verification. Tests include stale values and authentication changes before a batch.
- Local MSI 7C51 v1.30 reference scan found 19 form packages, 2,196 recognized questions and 742 other records, including four A-XMP selectors among the questions.

## Limits

- No confirmed writable interface on MSI MS-7C51. No physical firmware or USB changed. Real XMP and fan operation remains unverified. Manual plans require motherboard setup. Preboot capture requires UEFI.
- Driver curve writes only raise duty at fixed thresholds with matching enumerations and units. No direct voltage, raw setup store or chip writes. Firmware can require a restart. Sequential changes may partially succeed without rollback.
- Matching counts are approximate. No live capture from the user's MSI board was supplied. The exact reference index is optional for local builds. See [firmware notes](FIRMWARE.md).
