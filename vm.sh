#!/bin/sh
set -eu
cd "$(dirname "$0")"
[ -f dist/ReBit.iso ] || sh build.sh
docker build -f Dockerfile.vm -t rebit-vm .
case ${1:-bios} in
    bios) set -- ;;
    uefi) set -- -bios /usr/share/OVMF/OVMF.fd ;;
    *) echo 'Usage: sh vm.sh [bios|uefi]' >&2; exit 2 ;;
esac
set -- rebit-vm "$@" -name ReBit-0.4 -m 256 -nic none -vga std \
    -device qemu-xhci -drive file=/ReBit.iso,format=raw,if=none,id=stick,readonly=on \
    -device usb-storage,drive=stick,bootindex=1
if [ "${TEST_DISKS:-0}" = 1 ]; then
    for disk in linux fat windows; do
        image="$PWD/dist/tests/$disk.img"
        [ -f "$image" ] || { echo 'Run sh test-disks.sh first' >&2; exit 1; }
        set -- -v "$image:/$disk.img:ro" "$@" -drive "file=/$disk.img,format=raw,if=virtio,snapshot=on"
    done
fi
if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    set -- --device=/dev/kvm --group-add "$(stat -c %g /dev/kvm)" "$@" -accel kvm
fi
if [ "${HEADLESS:-0}" = 1 ]; then
    set -- -i "$@" -display none -monitor stdio
else
    socket="${XDG_RUNTIME_DIR:?}/${WAYLAND_DISPLAY:?Wayland desktop required}"
    test -S "$socket"
    set -- -v "$socket:/tmp/rebit-wayland" -e WAYLAND_DISPLAY=rebit-wayland -e XDG_RUNTIME_DIR=/tmp \
        -e GDK_BACKEND=wayland -e HOME=/tmp "$@" -display gtk,gl=off
fi
# The bind mount keeps this inode open. Builds replace the ISO atomically.
exec docker run --rm --network none --user "$(id -u):$(id -g)" \
    -v "$PWD/dist/ReBit.iso:/ReBit.iso:ro" "$@"
