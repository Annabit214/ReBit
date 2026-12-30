# ReBit

A small x86-64 live Linux system for offline maintenance. Boot from USB to a mouse-driven desktop with a windowed BusyBox root shell, a file manager, a text editor and power controls.

[ReBit 0.5 update notes](UPDATE-0.5.md)

![ReBit desktop](windows.png)

## Windows and Text Editor

- Terminal, Files, Editor and Disks each have a window. Drag title bars to arrange them. Click a window to focus it. Click its taskbar button to minimize or restore it. One window per app.
- Launch Editor for a blank document, or click a file in Files. Click to move the caret. New (Ctrl+N) starts over. Esc closes the editor. Save or discard changes before opening another document.
- Save (Ctrl+S) updates the original file, even after browsing elsewhere. Untitled documents use Save As.
- Save As brings Files forward. Browse to a destination, enable writes on that drive, select **Save here**, enter a new name including its extension and confirm. Existing names are refused.
- Read-only text can be edited in RAM. Saving to the source requires write access. Use Save As to keep the original intact. Text editing is limited to 256 KiB. Binary and oversized files open in a read-only hex view. Saving replaces the file and may change metadata.

## File System

- Click the yellow folder on the desktop. Select a drive in This PC or the sidebar. Click a folder to enter it. The terminal session stays open in the background.
- Use left and right arrows for history, Backspace for the parent folder, and Esc for This PC. Ctrl+R refreshes the current view. Refresh This PC to rescan drives.
- Hidden files are visible by default. Use Ctrl+H or the Hidden button to toggle dotfiles and supported Windows hidden attributes.
- Use the wheel over the sidebar or list to scroll. Arrow keys and Enter select and open rows.

### Working with files

- Open a partition to inspect it read-only. ReBit checks for Linux distribution names, Windows system files and EFI boot folders. Device letters can change between boots. Check the size and contents before writing.
- Right-click a row for file actions or the background for Paste, New folder and New text file. Select **Allow writes** (Ctrl+W) and confirm on the destination. For moves, enable writes on both volumes before cutting. Switching access can clear the clipboard.
- Copy (Ctrl+C), Cut (Ctrl+X) and Paste (Ctrl+V) work on one regular file at a time. Paste refuses existing names. Transfers can block the UI until finished. Copies and cross-volume moves transfer file contents only. Permissions, ownership, timestamps, alternate streams and other metadata can be lost.
- Rename with F2. Delete permanently removes a file or empty folder after confirmation. No trash or undo.
- Supported filesystems include ext2/3/4, Btrfs, FAT, exFAT, NTFS and ISO 9660. Live RAM and the ReBit image are protected in the GUI. Encrypted volumes need external unlocking.
- Fully shut Windows down before writing to NTFS. A basic hibernation check cannot detect every unsafe state. Avoid writes on damaged or suspended filesystems. Back up data first.
- Opened drives can stay mounted across folder changes. Switch writable drives back to read-only and close File System before shutdown. Wait for power-off before unplugging drives.

## Boot

- Build with `sh build.sh` on an x86-64 Linux machine with Docker running and internet access. The builder uses Alpine 3.23 packages. Package revisions can change between builds.
- Verify with `(cd dist && sha256sum -c ReBit.iso.sha256)`.
- Use a disk image writer in raw mode to write **dist/ReBit.iso** to a spare USB stick. Verify the target by model and capacity first. Writing the image erases the selected device.
- Select the stick in the PC boot menu. Supports legacy BIOS and x86-64 UEFI without Secure Boot. The image is unsigned.
- Choose Desktop (default) or Terminal. Allow 256 MiB RAM for initial testing. Try Text fallback if the firmware framebuffer fails.

## Controls

| Command or key | Action |
| --- | --- |
| `gui` | Start the desktop from the console |
| Ctrl+Space, Tab, Enter | Show desktop, cycle through apps and system actions, then select |
| Ctrl+T | Open or restore the terminal |
| Esc | Dismiss a dialog or restore the terminal |
| Mouse wheel or Page Up / Page Down | Scroll terminal output |
| Ctrl+G | Switch between terminal and drives |
| `exit` | Close the terminal window |
| `fdisk -l` | Print disks and partitions |
| `free -m` | Show memory in MiB |
| `mount` | List mounts |
| `poweroff` | Shut down |

Drag the title bar to move the window. Minimize preserves the shell. Closing the terminal ends its session. Console, Reboot and Shut down ask for confirmation. Tab switches the selected button and Enter activates it.

Boot Config, Drivers, BIOS and BIOS Mod are preview icons. They explain planned features. No firmware editing or downloads are implemented.

## Storage and limits

- GRUB reads the kernel and compressed initramfs from USB. ReBit runs from RAM after boot. Files in the live root disappear at shutdown.
- No automatic disk mounts or swap activation. Linux still probes devices and reads partition tables. The root shell has full write access. There is no write blocker.
- Includes USB mass storage, AHCI, NVMe, VirtIO block, ext4, Btrfs, FAT, exFAT and NTFS3 drivers. Check `/run/drivers.log` for load errors.
- The GUI draws directly to a 32-bit RGB framebuffer (640×480 minimum) using FreeType, DejaVu Sans Mono and libvterm. The drive list shows the first devices that fit. Use `cat /proc/partitions` for the full list.
- No networking service, installer, persistent overlay or graphical partition editor. Use only on trusted machines. This is an early prototype.

## Virtual USB test

On Linux with Docker and Wayland, run these from the project directory. The first run downloads the QEMU image dependencies. Each VM boots the local ISO read-only with 256 MiB RAM, no host disks and no network. KVM is optional.

```sh
sh build.sh        # rebuild after source changes
sh vm.sh           # legacy BIOS
sh vm.sh uefi      # UEFI instead
```

Click inside the VM to capture the mouse. Press Ctrl+Alt+G to release it. Close the window to stop the VM. For the QEMU monitor without a display use `HEADLESS=1 sh vm.sh`.

The launcher attaches only the boot image. Boot a physical PC from USB to access its actual drives. Confirm device names, sizes and contents in read-only mode before enabling writes. Test first with a disposable document on a spare drive.

Alternatively, with a native QEMU installation run

```sh
qemu-system-x86_64 -m 256 -nic none -device qemu-xhci \
  -drive file=dist/ReBit.iso,format=raw,if=none,id=stick,readonly=on \
  -device usb-storage,drive=stick,bootindex=1
```

For UEFI, add `-bios /path/to/OVMF.fd` using a combined OVMF firmware image. Test the terminal, switch views with Ctrl+G, return to the shell and check `mount` before touching any real disk.
