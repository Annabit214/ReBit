# ReBit 0.5 — Independent windows

## Changes and reasons

- Terminal, File System, Disk Management and Text Editor have separate windows. Their positions, maximize states and contents survive switching apps. The taskbar restores minimized windows.
- Text Editor starts with a blank document. New, Save and Save As support writing from scratch and saving a copy under a different name. The folder picker uses File System so the same per-drive write controls apply.
- Save tracks the original drive, directory and file identity. Browsing to another folder no longer changes the target. Read-only documents can be edited in RAM. The editor checks for unsaved work before closing, starting over or leaving the desktop.
- Removed sample drives from the VM launcher and sample-specific label handling. The USB build scans hardware at boot or when refreshing This PC. Writes still require explicit opt-in on each drive.

## Tests and limits

- QEMU BIOS, 256 MiB — used an isolated temporary ext4 image to test creating a document, Save As, duplicate rejection, editing, changing folders, saving and reopening. Verified read-only blocking, enabling writes after opening a document, canceling discard and minimizing and restoring a draft.
- QEMU UEFI, 256 MiB — verified boot with only the USB image, checked This PC, dragged independent windows and typed into a new document. ISO SHA-256 verification passed.
- One window per supported app and one editor document at a time. Text up to 256 KiB. Save As requires a new name. Saving can change file metadata.
- Physical disks and USB boot on real hardware still need testing. Back up data before writing. Fully shut down Windows before accessing NTFS. First test with an expendable document on a spare volume.
