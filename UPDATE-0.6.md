# ReBit 0.6 — Disk Management

## Changes and reasons

- Replaced the device list with a selectable partition map, names, filesystem types, flags, sizes and unallocated space. Adapted GParted code for ReBit's framebuffer to keep the live image small. See [source notes](UPSTREAM.md).
- Defaulted to decimal MB/GB for easier comparison with drive capacities. The unit toggle also updates Files. Files falls back to GPT names when a volume has no filesystem label.
- Added GPT initialization on unsigned media with clear edges, primary partition creation, GPT renaming, formatting and deletion. Each change requires target confirmation. Disk writes switch off after applying.
- Added rebit-disk for the same operations in the terminal, rebit-help for command discovery, GNU Parted, util-linux disk commands and ext, FAT and exFAT utilities.

## Checks

- Built a 30.1 MiB ISO and verified its SHA-256 checksum. Tested QEMU with 256 MiB RAM and a separate disposable disk. No host disks attached.
- BIOS — initialized GPT, created partitions, renamed, formatted ext4 and FAT32 from the shell. Tested the map, unit switch, GUI creation, renaming, exFAT formatting, incorrect confirmation, cancel, delete, read-only boot media and the lock on a partition opened in Files. Checked lsblk and Parted output.
- UEFI — verified the command guide, partition creation, exFAT formatting and GPT renames. Checked names and decimal capacities in Files.

## Limits

- Physical hardware and MBR writes remain untested. Extended MBR layouts are view-only. The map hides alignment gaps below 1 MiB. No graphical resize, move, NTFS formatting, batch queue or undo.
- Creating a partition leaves existing bytes in place. A previous filesystem signature can reappear. Formatting is a separate destructive step and does not change the partition type code. Check type compatibility before using a volume with another OS.
- Use only on backed-up, offline devices. Do not disconnect drives or run concurrent disk commands during an operation. Root utilities bypass GUI checks.
