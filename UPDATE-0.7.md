# ReBit 0.7

## Changes and fixes

- Added a five-entry review queue in Disk Management and `rebit-disk DEVICE queue`. Undo, clear and typed confirmation help prevent unintended edits. Writes turn off after each batch.
- Added offline ext2/3/4 and NTFS resizing, verified moves into separate free space and quick NTFS formatting. The same engine handles desktop and terminal changes.
- Fixed filesystem checks failing under the whole-disk lock. ReBit releases the claim for filesystem tools and verifies the layout again before committing a resize. Growth checks the filesystem first.
- Added Linux tools for NTFS formatting, resizing, labeling, cloning and copying. Use `rebit-help` or `busybox --list` for commands.
- Added settings cogs to the four working apps. The taskbar shows open apps with hover names and keeps Console, Reboot and Shut down accessible.
- Added an optional Linux USB writer with low CPU priority, paced direct writes and SHA-256 read-back. A failed boot investigation found older image data where the new kernel should have been. Verification catches incomplete writes before boot.

## Tests

- Booted the USB image in QEMU with 256 MiB RAM under legacy BIOS and UEFI. Verified the local ISO checksum.
- Used a disposable 1 GiB GPT disk. Tested terminal queue review, undo, GPT rename, ext4 shrink/grow and moves in both directions, NTFS format, shrink and growth. Checked rejection of an overlapping move and growth of an NTFS volume marked for checking.
- Applied multi-edit desktop batches, including resize with NTFS format and resize with GPT rename. Checked write reset, mounted-disk protection, per-app controls, hover labels and removal of a closed terminal icon.
- Checked the resulting partition offsets and lengths independently. The original test file survived, opened in ReBit and matched via debugfs. Read-only e2fsck passed.
- Ran in-memory bounds and queue conflict checks in the builder with `gcc test-queue.c -lparted -lblkid -o /tmp/test && /tmp/test`.
- Exercised the host writer's direct I/O against a temporary file. Verified matching and mismatching checksums and rejection of a regular file as a USB target.

## Limits

- Back up first. One disk per batch. One operation per original row, with an optional preceding rename. Apply before reusing freed space. The first failure stops execution without rollback. The desktop waits during writes.
- Only simple GPT and primary MBR layouts. Movement requires a separate free span and leaves source bytes behind. System partitions may become unbootable. Formatting preserves partition type codes. NTFS resizing may schedule a Windows disk check.
- No physical USB writes, host freeze reproduction or physical disk edits. Actual USB performance remains unverified. VM coverage used GPT, ext4 and NTFS. See [usage and precautions](README.md).
