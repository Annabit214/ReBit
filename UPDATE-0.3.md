# ReBit 0.3

## File System

- Replaced the placeholder with a read-only file browser. Disk Management listed devices but gave no way to inspect their contents.
- Added This PC, a drive sidebar, folder history, Up, Refresh, file sizes and UTC modification times. Use the wheel over each pane to scroll it independently.
- Show dotfiles and Windows hidden files by default. A green marker distinguishes hidden items. Ctrl+H toggles the filter so maintenance files remain easy to find.
- Mount only the selected supported volume through a read-only loop device. This keeps the browser from writing to the source even during filesystem recovery. The separate root terminal still has write access.
- Preview the first 8 KiB of ordinary text files on mounted volumes. No external programs launch. Links are listed without following them.

## Terminal fixes

- Saved output that previously disappeared above the window. The terminal now keeps up to 1,024 rows or 4 MiB of cell data, whichever comes first.
- Enabled wheel packets because the original three-byte mouse format carried movement and buttons only. Added Page Up, Page Down and a scroll indicator for keyboard users.
- Typing returns to live output so commands remain visible.

## Verification and limits

- Tested in QEMU with legacy BIOS and UEFI. Browsed ext4, FAT and NTFS fixtures, including a 71-item folder, a hidden FAT file and an NTFS file marked Hidden and System. All three image hashes remained unchanged.
- Tested terminal scrolling with 1,500 lines of output. Verified Page Down returned to the prompt.
- The browser lists up to 512 volume entries and 65,536 items per folder. Unsupported and locked volumes cannot be opened. No file editing, copying or deletion in this release.
- Physical hardware testing is still pending for this version.
