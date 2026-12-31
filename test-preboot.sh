#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Temporary fixtures. No firmware service calls or devices.
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -Wall -Wextra ${CFLAGS:-} -DRB_DMI='"dmi/"' -DRB_INDEX='"reference"' bios-image.c -llzma -o "$tmp/decode"
gcc -Wall -Wextra ${CFLAGS:-} -DFW_SYS='"."' -DPREBOOT_INDEX='"snapshot"' -DPREBOOT_ERROR='"error"' -DLIVE_INDEX='"offline"' -DMSI_INDEX='"unused"' firmware-cli.c -ljson-c -o "$tmp/report"
if [ -f dist/E7C51AMS.130 ]; then
    "$tmp/decode" dist/E7C51AMS.130 > "$tmp/reference"
fi
cd "$tmp"
mkdir -p firmware/efi dmi
echo 'Micro-Star International Co., Ltd.' > dmi/board_vendor
echo 'A320M-A PRO (MS-7C51)' > dmi/board_name
echo '1.30' > dmi/bios_version
echo '11/08/2019' > dmi/bios_date
# Version 2 header, one empty list, a 1428-byte Setup and SecureBoot.
{
    printf 'RBH2\000\000\000\000\030\000\000\000\000\000\000\000'
    printf '\224\005\000\000'
    head -c 56 /dev/zero
    printf '\001\000\000\000'
    head -c 36 /dev/zero
    head -c 16 /dev/zero
    printf '\030\000\000\000\004\000\000\337'
    head -c 300 /dev/zero
    printf '\002'
    head -c 1127 /dev/zero
    printf '\001'
} > capture
"$tmp/decode" --preboot capture > snapshot
"$tmp/report" preboot > report.json
"$tmp/report" stats | grep -q "A-XMP 0    CPU fan 0"
grep -q '"package_lists":1' report.json
grep -q '"name":"SecureBoot".*"current":"Enabled"' report.json
if [ -f reference ]; then
    grep -q '"name":"A-XMP".*"current":"Profile 2".*Q009B' report.json
    echo '1.31' > dmi/bios_version
    "$tmp/decode" --preboot capture > snapshot
    if grep -q 'A-XMP' snapshot; then exit 1; fi
fi
head -c 100 capture > short
cp capture malformed
printf '\000' | dd of=malformed bs=1 seek=136 conv=notrunc 2>/dev/null
for input in short malformed; do
    if "$tmp/decode" --preboot "$input" >/dev/null; then exit 1; else test "$?" = 1; fi
done
rm snapshot
"$tmp/report" preboot > report.json
grep -q '"preboot":"Reader skipped or unavailable"' report.json
echo 'Preboot checks passed'
