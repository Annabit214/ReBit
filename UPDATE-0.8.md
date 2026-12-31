# ReBit 0.8

## Changes and fixes

- Moved partition actions to a right-click menu shared by the map and table. Enter opens it from the keyboard. The queue remains visible for review.
- Added a GParted-style Resize / Move dialog with a draggable preview, linked preceding space, size and following space fields, alignment selection and destination search. The preview distinguishes the old location from the planned range.
- Added paired queue actions. ReBit shrinks before moving or moves before growing. It verifies geometry and filesystem identity between steps to avoid applying the second edit to a changed target.
- Added visible insertion cursors to naming, size and confirmation fields. Long names scroll to the insertion point.
- Added BIOS firmware details, UEFI boot order editing and one-time boot selection. Each change requires confirmation and read-back. The UEFI VM uses a disposable variable store so these features can be tested without changing host firmware.
- Added a DiskPart compatibility subset and Linux-backed CHKDSK-style checks and repairs. The same offline tools are available in the disk context menu.
- Added Windows Recovery command export for BCDBoot, Bootrec, SFC, DISM, CHKDSK and DiskPart. See the [roadmap](ROADMAP.md) for Boot Config, File System and Disk Management integration.

## Tests

- Built the hybrid image and verified its SHA-256 checksum. Booted legacy BIOS and UEFI in QEMU with 256 MiB RAM. Confirmed legacy mode disables firmware changes.
- Used a disposable OVMF variable store to set and clear BootNext, reorder two entries and verify firmware read-back.
- Used a disposable GPT disk with ext4 and NTFS. Tested DiskPart selection and shrink, both filesystem checks, the ext4 repair path on a clean volume, the right-click menu, slider drag, edited values and queue confirmation.
- Applied a desktop shrink and move, then a terminal move and growth. Independently verified the final partition at 1 MiB with length 140 MiB, read the original file via debugfs and passed read-only e2fsck.
- Passed in-memory queue checks including range conflicts and paired edits. Tested command file generation, existing-file refusal and shell character rejection. Exported Bootrec and CHKDSK jobs from the VM.

## Limitations

- Keep backups. Moves need a separate non-overlapping destination. The slider shows geometry, not filesystem allocation. The 16 MiB floor does not guarantee the filesystem fits. Paired edits consume two slots and are not atomic.
- UEFI changes apply to existing ordered entries only. Hardware firmware can restrict writes. No general vendor BIOS editor or firmware modification tools.
- DiskPart implements a subset. NTFS uses ntfsfix for limited repairs. Windows-only commands prepare jobs for a separate Windows recovery session. No Windows execution, corrupt-volume recovery or physical hardware writes were tested.
