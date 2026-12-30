# ReBit

A small x86-64 live Linux system for offline maintenance. Boot from USB into a BusyBox root shell. Run `gui` for a keyboard-driven graphical terminal with a drive list.

![ReBit graphical terminal](terminal.png)

## Boot

- Build with `sh build.sh` on an x86-64 Linux machine with Docker running and internet access. The builder uses Alpine 3.23 packages. Package revisions can change between builds.
- Verify with `(cd dist && sha256sum -c ReBit.iso.sha256)`.
- Use a disk image writer in raw mode to write **dist/ReBit.iso** to a spare USB stick. Verify the target by model and capacity first. Writing the image erases the selected device.
- Select the stick in the PC boot menu. Supports legacy BIOS and x86-64 UEFI without Secure Boot. The image is unsigned.
- Choose Terminal (default) or Graphical terminal. Allow 256 MiB RAM for initial testing. Try Text fallback if the firmware framebuffer fails.

## Controls

| Command or key | Action |
| --- | --- |
| `gui` | Start a new graphical shell from the console |
| Ctrl+G | Switch between terminal and drives |
| `exit` | Leave the graphical shell |
| `fdisk -l` | Print disks and partitions |
| `free -m` | Show memory in MiB |
| `mount` | List mounts |
| `poweroff` | Shut down |

## Storage and limits

- GRUB reads the kernel and compressed initramfs from USB. ReBit runs from RAM after boot. Files in the live root disappear at shutdown.
- No automatic disk mounts or swap activation. Linux still probes devices and reads partition tables. The root shell has full write access. There is no write blocker.
- Includes USB mass storage, AHCI, NVMe, VirtIO block, ext4, FAT, exFAT and NTFS3 drivers. Check `/run/drivers.log` for load errors.
- The GUI draws directly to a 32-bit RGB framebuffer (640×480 minimum) using FreeType, DejaVu Sans Mono and libvterm. The drive list shows the first devices that fit. Use `cat /proc/partitions` for the full list.
- No desktop, networking service, installer, persistent overlay or graphical partition editor. Use only on trusted machines. This is an early prototype.

## Virtual USB test

Run from the project directory with QEMU installed. The VM has no host disks attached.

```sh
qemu-system-x86_64 -m 256 -nic none -device qemu-xhci \
  -drive file=dist/ReBit.iso,format=raw,if=none,id=stick,readonly=on \
  -device usb-storage,drive=stick,bootindex=1
```

For UEFI, add `-bios /path/to/OVMF.fd` using a combined OVMF firmware image. Test the terminal, switch views with Ctrl+G, return to the shell and check `mount` before touching any real disk.
