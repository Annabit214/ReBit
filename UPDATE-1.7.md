# ReBit 1.7

## Changes and reasons

- BIOS → Reports runs the existing probe on opening. Save a single readable text file with board identification, firmware statistics, selector and callback evidence, and a table of tuning readings. No photos or shell commands needed.
- Compare file opens a previous report read-only. Save report includes the new snapshot and differences in one file. Run probe returns to this boot's snapshot. New reports check board and firmware fields and record counts to catch mismatches and truncated input.
- Terminal → Export or F12 captures the current screen and retained scrollback as UTF-8 text. Both exports use File System's write toggle, new-file protection and flush handling. Export does not replace an open editor document.
- Added `rebit-bios probe report` for CLI use. See [before and after instructions](FIRMWARE.md#comparing-two-boots).

## Verification and limits

- Booted the release ISO in UEFI and legacy QEMU and verified SHA-256. Legacy mode shows the missing preboot reader message.
- Used two disposable UEFI boots with synthetic EXPO and pump readings and one writable virtual FAT USB. Saved the baseline, compared with writes off, then enabled writes and verified the exported changes. Fixed BusyBox character filtering that shortened firmware identification.
- Verified all 86 numbered terminal lines in the saved file. History is bounded by 1,024 rows or 4 MiB of cells. Cleared and overwritten output cannot be recovered. Check for private text before sharing.
- Passed probe round-trip, malformed and mismatched baseline, firmware, live, image, preboot, MSI form, guide and topic tests.
- No physical USB or motherboard tests. The flashed boot drive stays protected. Use a separate data volume. Reports rely on available UEFI fields and cannot verify callback execution or apply changes. The same firmware identifiers can appear on multiple PCs.
