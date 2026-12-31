#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Run inside rebit-builder. No programmer or access to live EFI variables.
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -Wall -Wextra ${CFLAGS:-} bios-image.c -llzma -o "$tmp/scan"
# A formset, one checkbox with no string package, and END.
{
    printf '\053\000\000\002\016\227'
    head -c 21 /dev/zero
    printf '\006\016\001'
    head -c 11 /dev/zero
    printf '\051\002'
} > "$tmp/fixture"
"$tmp/scan" "$tmp/fixture" > "$tmp/output"
grep -q '^T.*String #1' "$tmp/output"
"$tmp/scan" --raw "$tmp/fixture" > "$tmp/raw"
test "$(wc -l < "$tmp/raw")" -eq 3
head -c 42 "$tmp/fixture" > "$tmp/short"
cp "$tmp/fixture" "$tmp/malformed"
printf '\000' | dd of="$tmp/malformed" bs=1 seek=28 conv=notrunc 2>/dev/null
ln -s "$tmp/fixture" "$tmp/link"
for f in short malformed link; do
    if "$tmp/scan" "$tmp/$f" >/dev/null; then exit 1; else
        code=$?
        test "$code" = 1 || test "$code" = 2
    fi
done
if [ -f dist/E7C51AMS.130 ]; then
    "$tmp/scan" dist/E7C51AMS.130 > "$tmp/records"
    grep -q '^I.*A-XMP.*Profile 1.*Profile 2' "$tmp/records"
    grep -q '^I.*CPU Fan1 level 1 Fan Speed' "$tmp/records"
    grep -q '^T.*IFR opcode' "$tmp/records"
fi
echo 'Image checks passed'
