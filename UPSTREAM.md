# GParted source and design

- ReBit 0.6 adapts [GParted 1.7.0](https://github.com/GNOME/gparted/tree/61acc5b71811b4f736adf263ef66b97b50b6c132), tag GPARTED_1_7_0. Changes dated 2026-12-30.
- [disk.h](disk.h) adapts creation with an exact geometry constraint, deletion and GPT name changes from [GParted_Core.cc](https://github.com/GNOME/gparted/blob/61acc5b71811b4f736adf263ef66b97b50b6c132/src/GParted_Core.cc). The ReBit implementation uses C, shared GUI and terminal validation, an exclusive disk check and a kernel partition reread.
- [disk-ui.h](disk-ui.h) ports proportional widths, minimum pixel widths and rounding correction from [DrawingAreaVisualDisk.cc](https://github.com/GNOME/gparted/blob/61acc5b71811b4f736adf263ef66b97b50b6c132/src/DrawingAreaVisualDisk.cc) to a flat framebuffer map. Column choices follow [TreeView_Detail.cc](https://github.com/GNOME/gparted/blob/61acc5b71811b4f736adf263ef66b97b50b6c132/src/TreeView_Detail.cc). ReBit reviews up to five operations and applies them sequentially.
- The adapted GParted code retains the original copyright notices and GNU GPL version 2 or later terms. See [COPYING](COPYING). The image includes a copy at /etc/COPYING. GNU Parted and other Alpine packages have their own upstream licenses.

## Preboot integration

- grub-hii.c and grub-route.h are a GRUB 2.12 x86_64-efi module licensed under GPL-3.0-or-later. See [COPYING.GRUB](COPYING.GRUB). The build uses the [GRUB procfs ABI](https://github.com/rhboot/grub2/blob/grub-2.12/include/grub/procfs.h) and [Linux initrd newc support](https://github.com/rhboot/grub2/blob/grub-2.12/grub-core/loader/linux.c).
- Protocol layouts follow [UEFI HII Database](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Protocol/HiiDatabase.h) and [HII Configuration Routing](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Protocol/HiiConfigRouting.h). The Linux-side parser and shared handoff layout are GPL-2.0-or-later.
