#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Synthetic EFI data only. No access to real boot variables or SPI.
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -Wall -Wextra ${CFLAGS:-} -DFW_SYS='"."' -DLIVE_INDEX='"index"' -DMSI_INDEX='"ref"' firmware-cli.c -ljson-c -o "$tmp/fw"
if [ -f dist/E7C51AMS.130 ]; then
    gcc -Os bios-image.c -llzma -o "$tmp/scan"
    printf 'MSI 7C51 v1.30 reference\nfixture\n' > "$tmp/ref"
    "$tmp/scan" dist/E7C51AMS.130 >> "$tmp/ref"
fi
cd "$tmp"
mkdir -p class/dmi/id firmware/efi/efivars
echo 'Micro-Star International Co., Ltd.' > class/dmi/id/board_vendor
echo 'A320M-A PRO (MS-7C51)' > class/dmi/id/board_name
echo '1.30' > class/dmi/id/bios_version
echo '11/08/2019' > class/dmi/id/bios_date
key=Setup-ec87d643-eba4-4bb5-a1e5-3f3e36b20da9
store=firmware/efi/efivars/$key
printf '\007\000\000\000' > "$store"
head -c 1428 /dev/zero >> "$store"
printf '\002' | dd of="$store" bs=1 seek=304 conv=notrunc 2>/dev/null
printf '\114' | dd of="$store" bs=1 seek=680 conv=notrunc 2>/dev/null
if [ -f ref ]; then
    ./fw json > result
    grep -q '"name":"A-XMP".*"current":"Profile 2".*Q009B' result
    grep -q '"name":"CPU Fan1 level 1 Fan Speed".*"current":"76"' result
    echo 1.31 > class/dmi/id/bios_version
    ./fw json > result
    ! grep -q 'A-XMP' result || exit 1
fi
{
    printf 'Chip\nfixture\n'
    printf 'I\tSwitch\tTest\tChoice  |  One  |  Two\t%s 1428 300 1 5 1 2\n' "$key"
    printf 'I\tOverflow\tTest\tNumber\t%s 1428 1427 2 7\n' "$key"
    printf 'I\tSecret\tTest\tNumber\t%s 1428 300 1 7\n' "$key"
    printf 'I\tUnknown\tTest\tNumber\tOther 1428 300 1 7\n'
} > index
./fw json > result
grep -q '"name":"Switch".*"current":"Two"' result
test "$(grep -c '"group":"definition".*"current":null' result)" = 3
sed -i '1s/Chip/File/' index
./fw json > result
grep -q '"name":"Switch".*"current":null' result
sed -i '1s/File/Chip/' index
printf x >> "$store"
./fw json > result
grep -q '"name":"Switch".*"current":null' result
printf 'T\tString #0\tSetup\tQ0102  /  Checkbox  /  fixture\t\n' >> index
printf 'T\tIFR opcode 0x5F\tSetup\tDEADBEEF\t\n' >> index
./fw inventory other > list
grep -q 'Unnamed switches.*Checkbox.*no label.*Q0102' list
grep -q 'Vendor extensions.*Opcode.*undecoded' list
if grep -Eq 'DEADBEEF|Switch' list; then exit 1; fi
./fw inventory stored > list
grep -q 'Switch' list
if grep -Eq 'String #0|Two' list; then exit 1; fi
./fw inventory missing | grep -q 'Overflow'
./fw inventory preboot | grep -q '^0 records'
./fw inventory all | grep -q 'Variable.*metadata'
if ./fw inventory invalid; then exit 1; fi
echo 'Live firmware fixture and inventory checks passed'
