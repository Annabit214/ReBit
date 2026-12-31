#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Disposable test image only. Build the normal ISO first.
cd "$(dirname "$0")" || exit 1
set -e
mkdir -p dist/tests/driver
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -a COPYING* *.c *.h *.sh rebit-* windows-recovery session startup grub.cfg "$tmp"
sed -i 's@#define FW_CLASS .*@#define FW_CLASS "/mock"@' "$tmp/firmware.h"
cat >"$tmp/fixture" <<'F'
a="$r/mock/VM"
mkdir -p "$a/authentication/Admin"
echo 0 > "$a/authentication/Admin/is_enabled"
field() {
 dir="$a/attributes/$1"
 mkdir -p "$dir"
 echo enumeration >"$dir/type"
 echo "$2" >"$dir/current_value"
 echo "$3" >"$dir/possible_values"
}
field XMP Disabled 'Disabled;Profile 1;Profile 2'
for i in 1 2 3 4; do
 field "CPU Fan1 level $i Temperature" "$((15+i*15)) C" "$((14+i*15)) C;$((15+i*15)) C"
 field "CPU Fan1 level $i Fan Speed" "$((20+i*20))%" '40%;50%;60%;70%;80%;90%;100%'
done
F
sed -i '/^(cd "\$r"; find/i. ./fixture' "$tmp/assemble.sh"
sed -i 's/CPU Fan1   \/   Driver PWM/VM fixture   \/   Driver PWM/' "$tmp/bios-tune.h"
docker run --rm -v "$tmp:/src:ro" -v "$PWD/dist/tests/driver:/out" -e OWNER="$(id -u):$(id -g)" rebit-builder sh assemble.sh
