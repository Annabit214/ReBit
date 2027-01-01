#!/bin/sh
set -eu
r=/tmp/root
iso=/tmp/image
k=$(ls /lib/modules)
mkdir -p "$iso/boot/grub"
for dir in bin dev etc proc sys root tmp run mnt modules usr/bin usr/sbin sbin lib usr/lib; do mkdir -p "$r/$dir"; done
# Keep the optional module beside the config, outside GRUB's own module tree.
gcc -Os -Wall -Wextra -ffreestanding -fno-stack-protector -fno-pic -fno-pie \
    -fno-asynchronous-unwind-tables -mno-red-zone -mcmodel=large -mgeneral-regs-only \
    -maccumulate-outgoing-args -c grub-hii.c -o "$iso/boot/rebithii.mod"
cp grub.cfg "$iso/boot/grub"
cp /boot/vmlinuz-lts "$iso/boot/linux"
cp /bin/busybox.static "$r/bin/busybox"
for a in $(busybox.static --list-full); do
    [ "$a" = bin/busybox ] || ln -s /bin/busybox "$r/$a"
done
cp startup "$r/init"
cp session "$r/bin/session"
chmod +x "$r/init" "$r/bin/session"
echo 'root:x:0:0:root:/root:/bin/sh' > "$r/etc/passwd"
echo 'root:x:0:' > "$r/etc/group"
cat > "$r/etc/inittab" <<'INIT'
tty1::respawn:/bin/session
::ctrlaltdel:/sbin/reboot
::shutdown:/bin/umount -a -r
INIT

# Preserve dependency order, then discard each module's archive after loading.
for mod in xhci_pci ehci_pci uhci_hcd ohci_pci usbhid hid_generic psmouse mousedev loop isofs \
    sd_mod usb_storage uas ahci nvme virtio_pci virtio_blk ext4 vfat nls_cp437 \
    nls_iso8859-1 nls_utf8 exfat ntfs3 btrfs efivarfs k10temp coretemp nct6775 gigabyte_wmi tpm_crb tpm_tis \
    dell_wmi_sysman think_lmi; do
    modprobe -S "$k" --show-depends "$mod" >> /tmp/deps
done
awk '$1=="insmod" && !seen[$2]++ {print $2}' /tmp/deps | while read -r file; do
    cp "$file" "$r/modules/"
    basename "$file" >> "$r/etc/modules"
done
# Replace selected BusyBox links without ever writing through a symlink.
# Copy just the tools and their shared library closure into the RAM image.
libraries() {
    ldd "$1" | awk '{print ($2=="=>" ? $3 : $1)}' | while read -r f; do
        cp -L "$f" "$r$f"
    done
}
for tool in efibootmgr ntfsfix ntfsinfo ntfsundelete parted partprobe lsblk blkid fdisk cfdisk sfdisk partx findmnt wipefs \
    blockdev lscpu losetup mountpoint uuidgen lslocks dmesg e2label dumpe2fs \
    mkntfs ntfsresize ntfslabel ntfsclone ntfscp e2fsck mke2fs tune2fs resize2fs fatlabel mkfs.fat fsck.fat exfatlabel mkfs.exfat fsck.exfat; do
    f=$(command -v "$tool")
    for dir in bin sbin usr/bin usr/sbin; do rm -f "$r/$dir/$tool"; done
    cp -L "$f" "$r$f"
    libraries "$f"
done
for fs in ext2 ext3 ext4; do
    ln -sf mke2fs "$r/sbin/mkfs.$fs"
    ln -sf e2fsck "$r/sbin/fsck.$fs"
done
ln -sf mkntfs "$r/usr/sbin/mkfs.ntfs"
ln -sf mkfs.fat "$r/sbin/mkfs.vfat"
ln -sf fsck.fat "$r/sbin/fsck.vfat"
cp /etc/mke2fs.conf "$r/etc/"
mkdir -p "$r/etc/terminfo/x" "$r/etc/terminfo/l"
cp /etc/terminfo/x/xterm "$r/etc/terminfo/x/"
cp /etc/terminfo/l/linux "$r/etc/terminfo/l/"
cp COPYING "$r/etc/COPYING"
cat >"$r/bin/rebit-help" <<\HELP
#!/bin/sh
cat <<EOF
ReBit 1.10   /   Command guide
  gui                   Start the desktop from the text console
  rebit-disk --help     View and edit partitions with review
  rebit-disk DEVICE queue    Plan, review and apply offline edits
  diskpart              ReBit interactive disk shell (help for subset)
  chkdsk /dev/PART      Offline filesystem check. Use /f for limited repair
  rebit-bios            Firmware details and UEFI boot entries
  rebit-bios preboot    Firmware snapshot taken by GRUB (JSON)
  rebit-bios guide      Check one-time preboot guide availability
  rebit-bios inventory [other|stored|preboot|missing|all]   List records
  rebit-bios submit      Check direct preboot write support
  rebit-bios probe       Check profile visibility and fan callbacks
  rebit-bios probe report    Print shareable BIOS readings and stats
  rebit-bios probe plan -|0|1|2 [C1 PWM1 ... C4 PWM4]   Print target report
  rebit-bios probe compare /path/before.txt    Compare saved values
  rebit-usb             Measure USB block activity for 10 seconds
  rebit-bios stats      Preboot counts and MSI page detection
  rebit-bios json       Live firmware values and unknown settings
  rebit-bios inspect    Read BIOS image or request a chip read
  bcdboot bootrec sfc dism   Export commands for Windows Recovery
  mkntfs ntfsresize ntfslabel ntfsclone ntfscp   NTFS tools
  lsblk -f              Filesystems, labels and UUIDs
  findmnt               Mounted volumes
  ls -la                Include hidden dotfiles
  cp, mv, rm, mkdir     Copy, move/rename, delete and create directories
  vi FILE               Edit text. :w saves, :w NAME writes a copy
  hexdump -C FILE       Binary view (pipe through less)
  free -m, top, lscpu   Memory, processes and CPU
  busybox --list        List the built-in tools
  poweroff, reboot      System controls
Root tools bypass desktop safeguards. Use only on backed-up, offline disks.
EOF
HELP
chmod +x "$r/bin/rebit-help"
gcc -Os -Wall -Wextra -s disk-cli.c -o "$r/bin/rebit-disk" -lparted -lblkid
libraries "$r/bin/rebit-disk"
ln -s rebit-disk "$r/bin/diskpart"
ln -s rebit-disk "$r/bin/chkdsk"
gcc -Os -Wall -Wextra -s firmware-cli.c -o "$r/bin/rebit-firmware" -ljson-c
libraries "$r/bin/rebit-firmware"
gcc -Os -Wall -Wextra -s bios-image.c -llzma -o "$r/bin/rebit-image"
gcc -Os -Wall -Wextra -s chip-read.c -lflashrom -o "$r/bin/rebit-chip"
libraries "$r/bin/rebit-image"
libraries "$r/bin/rebit-chip"
cp rebit-inspect "$r/bin/"
chmod +x "$r/bin/rebit-inspect"
# Optional local reference. Do not bundle the vendor ROM itself.
if [ -f /out/E7C51AMS.130 ]; then
    hash=ffefcd3255e04aeedee9c120779f4c09078a3bbeef4f840915d403fdd1558639
    echo "$hash  /out/E7C51AMS.130" | sha256sum -c -
    printf 'MSI 7C51 v1.30 reference\n%s\n' "$hash" > "$r/etc/msi-index"
    "$r/bin/rebit-image" /out/E7C51AMS.130 >> "$r/etc/msi-index"
fi
cp rebit-probe rebit-usb "$r/bin/"
chmod +x "$r/bin/rebit-probe" "$r/bin/rebit-usb"
cp rebit-bios "$r/bin/"
chmod +x "$r/bin/rebit-bios"
for tool in diskpart chkdsk; do
    cp windows-recovery "$r/etc/$tool"
    chmod +x "$r/etc/$tool"
done
for tool in bcdboot bootrec bootred sfc dism DISM; do
    cp windows-recovery "$r/bin/$tool"
    chmod +x "$r/bin/$tool"
done
if [ -f gui.c ]; then
    gcc -Os -Wall -Wextra -s -I/usr/include/freetype2 gui.c -o "$r/bin/gui" -ljson-c -lvterm -lfreetype -lm -lblkid -lparted
    libraries "$r/bin/gui"
    cp /usr/share/fonts/dejavu/DejaVuSansMono.ttf "$r/etc/mono.ttf"
    cp /usr/share/fonts/dejavu/DejaVuSans.ttf "$r/etc/ui.ttf"
fi
(cd "$r"; find . | cpio -o -H newc > /tmp/root.cpio)
xz --check=crc32 -2 -c /tmp/root.cpio > "$iso/boot/root.xz"
grub-mkrescue --locales="" --fonts=ascii -o /out/ReBit.new.iso "$iso" -volid REBIT
cd /out
mv ReBit.new.iso ReBit.iso
sha256sum ReBit.iso > ReBit.iso.sha256
chown "$OWNER" ReBit.iso ReBit.iso.sha256
du -h /tmp/root.cpio "$iso"/boot/* ReBit.iso
