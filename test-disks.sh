#!/bin/sh
# Prepare disposable VM fixtures. Never takes a block device as input.
set -eu
cd "$(dirname "$0")"
mkdir -p dist
work=$(mktemp -d "$PWD/dist/fixtures.XXXXXX")
trap 'rm -rf "$work"' EXIT
cd "$work"
mkdir -p root/Documents root/.config root/Pictures
echo 'ReBit hidden file test' > root/.hidden
echo 'ReBit file preview works.' > root/Documents/Readme.txt
for n in $(seq 1 70); do touch "root/Documents/File-$n.txt"; done
truncate -s 32M linux.img
mkfs.ext4 -q -L Linux -d root linux.img
truncate -s 32M fat.img
mkfs.fat -n BACKUP fat.img
mcopy -i fat.img root/.hidden ::SECRET.TXT
mattrib -i fat.img +h ::SECRET.TXT
mcopy -i fat.img root/Documents/Readme.txt ::README.TXT
truncate -s 64M windows.img
mkfs.ntfs -QF -L Windows windows.img
ntfscp -f windows.img root/Documents/Readme.txt /desktop.ini
# Mark desktop.ini as a Windows hidden system file in the disposable image.
cc -x c - -o set-attributes -lntfs-3g <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <ntfs-3g/volume.h>
#include <ntfs-3g/dir.h>
int main(){
ntfs_volume *v=ntfs_mount("windows.img",0);
if(!v)return 1;
ntfs_inode *file=ntfs_pathname_to_inode(v,NULL,"/desktop.ini");
if(!file)return 2;
file->flags|=FILE_ATTR_HIDDEN|FILE_ATTR_SYSTEM;
ntfs_inode_mark_dirty(file);
if(ntfs_inode_close(file))return 3;
return ntfs_umount(v,0);
}
C
./set-attributes
sha256sum *.img > hashes
mkdir -p ../tests
mv *.img hashes ../tests/
