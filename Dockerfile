FROM alpine:3.23
RUN apk add --no-cache gcc musl-dev linux-headers libvterm-dev freetype-dev font-dejavu \
    kmod grub-efi grub-bios xorriso mtools xz cpio zstd busybox-static && \
    apk fetch --no-cache linux-lts && tar -xzf linux-lts-*.apk boot lib/modules && rm linux-lts-*.apk
WORKDIR /src
RUN apk add --no-cache util-linux-dev
RUN apk add --no-cache parted-dev parted util-linux e2fsprogs e2fsprogs-extra dosfstools exfatprogs ncurses-terminfo-base
RUN apk add --no-cache ntfs-3g-progs
RUN apk add --no-cache efibootmgr

RUN apk add --no-cache xz-dev flashrom-dev
RUN apk add --no-cache json-c-dev
