# ReBit 0.4 — File System and Text Editor

## Changes and reasons

- Added right-click actions, keyboard shortcuts and per-volume write confirmation so files can be moved between disks without enabling writes everywhere.
- Staged copies refuse collisions. Cross-drive moves ask about lost metadata and sync the destination before removing the source. Delete requires confirmation because there is no undo.
- Replaced the preview with Text Editor and a read-only hex view so documents can be edited and EFI binaries inspected.
- Added Btrfs support and checks for installed OS names. Grouped ReBit image partitions under boot media to reduce misleading drive entries.
- Named the disposable VM drives and replaced repeated placeholder text with distinct sample files so they are easier to distinguish from installed systems.

## QEMU checks with 256 MiB RAM

- Legacy BIOS — opened the context menu, copied ext4 to FAT, rejected a duplicate, renamed, moved to NTFS, edited, saved, reopened, canceled and confirmed deletion. Inspected BOOTX64.EFI in hex.
- UEFI — enabled writes, canceled then confirmed an ext4 to NTFS move, checked both folders.
- Verified SHA-256 checksums for the ISO and the three original sample images.

## Limits and hardware checks

- One regular file per transfer. No recursive folder transfers. Copies and cross-drive moves can lose metadata. Text editing is limited to 256 KiB.
- OS names depend on visible system files. Sample images contain no actual OS. Real hardware, Btrfs, hibernation detection and installed OS identification still need testing.
- Back up first. Fully shut Windows down. Boot from the flashed USB, check drive names and hidden files read-only, then test with a disposable document on a spare drive. Close File System and power off before removal.
