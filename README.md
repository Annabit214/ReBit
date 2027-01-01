# ReBit

A small x86-64 live Linux system for offline maintenance. Boot from USB to a mouse-driven desktop with a windowed BusyBox root shell, a file manager, a text editor, a firmware dashboard, Disk Management and power controls.

[ReBit 1.8 update notes](UPDATE-1.8.md)

![ReBit resize and move preview in QEMU](resize.png)

## Disk Management

- Open **Disks** or press Ctrl+G. Select a drive with the left/right buttons or arrow keys. Refresh with Ctrl+R after connecting a drive. Select a colored segment or row to inspect a partition.
- Toggle **MB/GB** and **MiB/GiB** for decimal or binary units in Disks and Files. Settings last for the desktop session. Unallocated space lies outside partitions. The map hides gaps smaller than 1 MiB and gives small partitions a minimum display width.
- Back up first. Close Files to release its mounts and unmount any remaining partitions on the target disk. Verify the target by device, model, capacity and contents. Never edit an active or hibernated system.
- Right-click a partition or an unallocated area in the table or map. Enter opens the menu for the selected row. Choose **Check filesystem** for an offline check or queue **Repair filesystem** after backing up. NTFS checks and repairs are limited.
- Switch **Writes off** to **Writes on** for one batch. Add changes, open **Queue**, review each target, then type the disk identifier and click **Apply**. Undo removes the last pending edit. Clear discards the queue. Esc closes a dialog. File System has its own write switch.
- A queue holds five edits on one drive using the original layout. Each row allows one change or a compatible pair of resize and move actions, optionally preceded by a GPT rename. Apply and refresh before using newly freed space or formatting a newly created partition. Conflicting or changed ranges are rejected.
- Applying blocks the desktop. Wait for completion. There is no rollback. An error stops the batch and clears pending entries. Earlier changes can remain, and an interrupted operation can leave a partial change. Inspect the disk before retrying.
- **Resize / Move** supports offline ext2/3/4 and clean NTFS. Drag the right handle to resize. Drag the body or left handle to move. Enter decimal values for preceding space, size and following space. Tab switches fields. The before/after values are relative to the displayed span. The absolute start and exclusive end are below the fields.
- Choose MiB or sector alignment. **Find move destination** cycles through free spans on the same disk. Gray marks the original position in the local span. The green outline previews the result. Actual filesystem usage can raise the 16 MiB minimum. The filesystem tools perform final checks during Apply.
- Moves require a separate free destination at least 1 MiB from disk start. ReBit verifies the copy before switching the table. Source bytes remain. Use data partitions only. Moving a system partition can break boot. For a combined edit, shrink before moving or move before growing. These occupy two queue slots. Undo removes one step.
- Check `/run/rebit-resize.log` on failure. NTFS may require a Windows disk check after resizing. Never force past a dirty or hibernated volume.

![Reviewing both changes](disks.png)

- **New GPT** initializes a disk with no detected signature and zeroed first and last MiB. These checks cannot prove the disk is empty.
- **New** creates a Linux-type primary partition in unallocated space. Enter a whole number of MB or MiB, or `max`. The start aligns to a 1 MiB boundary. Size rounds down to whole sectors.
- **Rename** sets the GPT partition name, distinct from the filesystem label. Use up to 36 ASCII letters, digits, spaces or `._+-`.
- **Format** creates ext4, FAT32, exFAT or NTFS. Existing data can be lost. Partition type codes remain unchanged. **Delete** removes a partition entry. Neither action securely erases the underlying data.
- Primary GPT and simple MBR layouts only. No extended MBR editing or overlapping moves. See [GParted source notes](UPSTREAM.md).

## BIOS and UEFI

- Open **BIOS → Reports** to run the probe. Save a report before changing settings. After rebooting ReBit, choose **Compare file** and open the first report. **Save report** now includes the differences. See [comparing two boots](FIRMWARE.md#comparing-two-boots).

- **Reports → Save inventory** exports a tab-separated list of all catalog rows to `ReBit-inventory.txt`. Use a separate writable drive. This file omits the current values and raw firmware bytes. Review firmware labels for identifying information before sharing. Use **Save report** for a comparable snapshot.
- Run `rebit-bios inventory` for counts. Add `stored`, `other`, `preboot`, `missing` or `all` for lists, for example `rebit-bios inventory missing | less`. Missing includes Other records, uncategorized settings and entries without a reading. Menu links, actions and metadata can legitimately have no value.
- **Memory** shows separate Preboot and Stored counts. Click either to browse profiles, timings and fabric settings. Type `#memory` in either tab for the same filter.
- **Stored values**, **Preboot** and **Other records** open by topic, then original firmware menu. Type to search across groups. Topic matching uses English names. Unknown records stay accessible.
- **Memory** shows module counts and speeds when SMBIOS supplies them. Run `rebit-bios probe | less` to inspect profile visibility and fan callbacks. See [comparing two boots](FIRMWARE.md#comparing-two-boots).
- **Sensors** groups fans first by source and numerical channel. Use Previous and Next to move by page.

- **UEFI boot menu** offers experimental MSI A-XMP and fan firmware pages. See [preboot editing and restart destinations](FIRMWARE.md#experimental-preboot-editing). Run `rebit-bios stats` to check live matches. Reboot offers a one-time destination picker.

- **Preboot** shows a read-only snapshot taken before Linux starts. Choose the UEFI USB entry and normal Desktop option. Search settings or select **Known only**. Use `rebit-bios preboot | less` to inspect the JSON. Refresh cannot take a new boot snapshot.
- If the firmware reader stalls, restart and select **Desktop without firmware reader** in GRUB. Legacy BIOS and Text fallback skip the reader. See [capture details and limitations](FIRMWARE.md#uefi-preboot-reader).

- Open a menu with a click or Enter. Select an indented setting for help. Type to search across groups. Esc returns to the list or clears the search. Other records counts records, including metadata and duplicates.
- **Reports → Save inventory** exports a tab-separated list of all catalog rows to `ReBit-inventory.txt`. Use a separate writable drive. This file omits the current values and raw firmware bytes. Review firmware labels for identifying information before sharing. Use **Save report** for a comparable snapshot.
- Run `rebit-bios inventory` for counts. Add `stored`, `other`, `preboot`, `missing` or `all` for lists, for example `rebit-bios inventory missing | less`. Missing includes Other records, uncategorized settings and entries without a reading. Menu links, actions and metadata can legitimately have no value.
- **Memory** shows separate Preboot and Stored counts. Click either to browse profiles, timings and fabric settings. Type `#memory` in either tab for the same filter.
- **Stored values** runs `rebit-bios json` automatically on open and refresh. Search the current PC's readings and use **Known only** to hide missing values. **Read chip** runs an optional desktop flash read after confirmation. Save work first. Avoid laptops and shared flash controllers. **Other records** lists other records and live metadata. Both views are read-only. See [inspection commands, chip-read precautions and optional MSI reference](FIRMWARE.md#read-only-image-inspection).

- **Home** shows the board, firmware version and date, processor, usable memory, boot mode, Secure Boot and TPM detection. Firmware-provided values may be missing. Use the cog for large or standard text. Left and Right switch sections.
- **Sensors** reads available temperatures and fan speeds every three seconds while focused. Use the mouse wheel or Up and Down to scroll. Numbered channels retain their sensor numbers when the board gives no location.
- **Boot options** lists ordered entries, the current boot and any one-time selection. Move an entry up or down and choose **Apply order**. **Reset order** discards staged changes. **Boot next** schedules a single boot. **Clear next** removes the override. **Set wait** changes the UEFI boot manager timeout to 0–60 seconds on supported firmware. This is separate from the GRUB menu timeout.
- **Memory** and **Cooling** show XMP and CPU Fan1 controls when available. **Review → Apply** submits supported driver changes immediately after confirmation. Writes can partially succeed. **Review → Save guide** carries targets into the next normal ReBit UEFI startup on matching MSI firmware. Enter and save the values yourself in firmware. See [requirements](FIRMWARE.md#tuning-and-review).
- **Board controls** lists options exposed through Linux firmware attributes. Select a row and use Previous or Next to preview an available value. Choose Stage, then Review and Apply. Type UEFI to confirm. Unsupported types, restricted options and settings with detected dependencies remain read-only. When the driver is unavailable, shortcuts open stored readings, preboot data and Setup.
- **Setup** requests entry into the motherboard's own menus on the next restart if supported. Type `UEFI` to confirm. Save work, then use Reboot. Some boards open a picker first. Select **EFI Firmware Setup** if offered. You can cancel the request before restarting. If unavailable, press the board's setup key at power-on. On the Gigabyte B550 Gaming X V2 this is Delete.
- Firmware changes can affect boot and disk unlock. Keep recovery keys available. ReBit checks settings again before writing and reads the result back. Firmware may reject changes or require a restart. Inspect the native menus before retrying an unverified change.
- Run `rebit-bios` for details and available choices. Use `rebit-bios setup`, `rebit-bios cancel` or `rebit-bios set 'PROVIDER/KEY' 'VALUE'` with an exact entry from the report. Root commands `efibootmgr -n ID`, `efibootmgr -N`, `efibootmgr -t SECONDS` and `efibootmgr -o ID,ID,...` write immediately. Use four-digit hexadecimal IDs and preserve every entry when reordering.
- See [firmware design and compatibility](FIRMWARE.md) for the manufacturer references, data sources and limits.

![Firmware overview under OVMF](bios.png)

## Recovery commands

- `diskpart` is a ReBit compatibility subset. Use `help`, `list disk`, `select disk N`, `list partition`, `select partition N` and `detail partition`. Numbers are local to this session. Always verify device paths and sizes.
- `create partition primary` uses the first gap. `delete partition`, `format fs=ntfs quick`, `extend`, `shrink desired=MiB`, `check` and `repair` use the ReBit queue. Use `list pending`, `undo`, `clear`, `apply` or `exit`. Reopen after Apply.
- `chkdsk /dev/PART` calls read-only Linux checks. Adding `/f` asks before attempting a repair. Back up first. NTFS uses [ntfsfix](https://manpages.debian.org/testing/ntfs-3g/ntfsfix.8.en.html), which only fixes basic problems and can schedule a Windows check. Use Windows Recovery for full CHKDSK. The terminal also includes `ntfsinfo` and `ntfsundelete`.
- `bcdboot`, `bootrec` (also `bootred`), `sfc`, `dism` and `DISM` prepare commands for a separate Windows Recovery environment. Run a name for help. Use `--export /absolute/path/job.cmd` followed by simple Windows arguments. DiskPart and CHKDSK also support export. Paths with spaces and shell syntax are rejected.
- Example — `bootrec --export /tmp/scan.cmd /ScanOs`. Copy the job to writable media before shutdown. Check all drive letters again in recovery. Inspect the file and run it manually in a Windows recovery command prompt with the requested executable and findstr available. It asks for RUN before executing. Export does not run Windows repair software inside ReBit. See the [recovery roadmap](ROADMAP.md).

## Terminal tools

- Click **Export** in the graphical terminal or press **F12**. Choose a writable folder in File System, then **Save here**. The UTF-8 file includes the screen and retained history at the moment of export, even when scrolled up. History is capped at 1,024 lines or 4 MiB of cells. Cleared lines, overwritten output and other consoles are unavailable. Check the file for sensitive text before sharing.

- `rebit-help` lists common tasks. `busybox --list` shows the built-in commands. Use `lsblk -f`, `findmnt` and `blkid` to identify volumes.
- `rebit-disk --help` shows the shared partition manager. Use `rebit-disk /dev/sdX` with the actual whole disk path to list rows. Add `--binary` before the device for MiB/GiB.
- Append `new ROW SIZE`, `rename ROW NAME`, `format ROW ext4|fat32|exfat|ntfs`, `resize ROW SIZE|max`, `move ROW START`, `delete ROW` or `init 1` to request one operation. ROW is the current list index, including free space. List again after each operation. Changes require typing the confirmation in a terminal.
- Run `rebit-disk /dev/sdX queue` for batch mode. Enter the same actions using the original row numbers. Use `list`, `undo`, `clear`, `quit` or `apply`. Review the printed batch and type the displayed confirmation in the terminal. Sizes default to MB.
- Additional commands include `mkntfs`, `ntfsresize`, `ntfslabel`, `ntfsclone`, `ntfscp`, `parted`, `partprobe`, `fdisk`, `cfdisk`, `sfdisk`, `partx`, `wipefs`, `e2fsck`, `resize2fs`, `e2label`, `fatlabel` and `exfatlabel`. Direct root commands bypass ReBit's write switches.

![ReBit desktop](windows.png)

## Windows and Text Editor

- Terminal, Files, Editor, BIOS and Disks each have a window. Drag title bars to arrange them. Click a window to focus it. Hover over an icon to identify it. Only open apps appear on the taskbar. Click an icon to minimize or restore it. Console and power controls stay available. One window per app.
- Each title bar has a settings cog. Change Terminal wheel speed, Files units and hidden files, Editor line numbers, or Disk Management units and the flags/start column on wide windows. Settings last until you exit the desktop.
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
- Linux alternative to KDE ISO Image Writer — connect directly to a separate USB port. Run `lsblk -o NAME,MODEL,SIZE,TRAN,MOUNTPOINTS` and unmount the stick's partitions. From this directory, run `sudo ionice -c 3 python3 flash.py /dev/sdX` with the verified whole USB device. Check model and capacity again before typing the erase confirmation. Wait for **Verified SHA-256**, then safely eject.
- The writer checks the local ISO, requires removable USB media and exclusive access, limits synchronous direct writes to 3 MiB/s and reads the image back. It cannot prevent controller stalls. After reconnecting, unmount and use `sudo python3 flash.py --verify-only /dev/sdX` to compare again. Recheck the device name first.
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

Boot Config, Drivers and BIOS Mod remain preview icons.

## Storage and limits

- GRUB reads the kernel and compressed initramfs from USB. ReBit runs from RAM after boot. Files in the live root disappear at shutdown.
- Run `rebit-usb` for a ten-second USB read/write sample. No continuous monitoring. `rebit-usb check` probes for a single ReBit stick. Opening Reboot can briefly mount its ISO and EFI partition read-only. Choosing **ReBit USB / EFI loader** can create a firmware entry and sets BootNext once.
- No automatic disk mounts at startup or swap activation. Linux still probes devices and reads partition tables. The root shell has full write access. There is no write blocker.
- Includes USB mass storage, AHCI, NVMe, VirtIO block, ext4, Btrfs, FAT, exFAT and NTFS3 drivers. Check `/run/drivers.log` for load errors.
- The GUI draws directly to a 32-bit RGB framebuffer (640×480 minimum) using FreeType, DejaVu Sans Mono and libvterm. Use `cat /proc/partitions` for the full kernel list.
- No networking service, installer, or persistent overlay. Use only on trusted machines. This is an early prototype.

## Virtual USB test

On Linux with Docker and Wayland, run these from the project directory. The first run downloads the QEMU image dependencies. UEFI uses a disposable firmware snapshot. Each VM boots the local ISO read-only with 256 MiB RAM, no host disks and no network. KVM is optional.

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
