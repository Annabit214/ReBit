#!/bin/sh
set -eu
r=/tmp/root
iso=/tmp/image
k=$(ls /lib/modules)
mkdir -p "$iso/boot/grub"
for dir in bin dev etc proc sys root tmp run mnt modules usr/bin usr/sbin sbin lib usr/lib; do mkdir -p "$r/$dir"; done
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
    nls_iso8859-1 nls_utf8 exfat ntfs3 btrfs; do
    modprobe -S "$k" --show-depends "$mod" >> /tmp/deps
done
awk '$1=="insmod" && !seen[$2]++ {print $2}' /tmp/deps | while read -r file; do
    cp "$file" "$r/modules/"
    basename "$file" >> "$r/etc/modules"
done
if [ -f gui.c ]; then
    gcc -Os -Wall -Wextra -s -I/usr/include/freetype2 gui.c -o "$r/bin/gui" -lvterm -lfreetype -lm -lblkid
    ldd "$r/bin/gui" | awk '{print ($2=="=>" ? $3 : $1)}' | while read -r f; do
        cp -L "$f" "$r$f"
    done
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
