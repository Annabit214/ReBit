# SPDX-License-Identifier: GPL-3.0-or-later
"""No hardware access. Exercise Linux discovery through GRUB RouteConfig."""
import os
import pty
from pathlib import Path
from struct import pack
from subprocess import run, check_output, DEVNULL
from tempfile import TemporaryDirectory


def package(kind, data):
    return pack("<I", (kind << 24) + len(data) + 4) + data


def fixture(fan, flags=0, wrong=False):
    guid = bytes(range(16))
    names = ["Settings"]
    store = b"ThermalConfig" if fan else b"DRAMConfig"
    size = 8 if fan else 1
    forms = bytes([14, 151]) + guid + bytes(5)
    forms += bytes([36, 23 + len(store)]) + guid + pack("<HH", 9, size) + store + bytes(1)
    forms += bytes([1, 134]) + pack("<HH", 529, 1)
    end = bytes([41, 2])
    if fan:
        for j in (2, 4, 6, 0, 1, 3, 5, 7):
            unit = "PWM (%)" if j % 2 else "Temperature (C)"
            names.append(f"CPU Fan Point {1 + j//2} {unit}")
            forms += bytes([7, 17]) + pack("<HHHHH", len(names), 0, 500+j, 9, 7-j)
            forms += bytes([flags, 16, 0, 100, 1])
        before = bytes([100, 70, 75, 65, 20, 20, 20, 0])
    else:
        names += ["Memory Profile", "Select XMP profile", "Profile 2", "Disabled", "Profile 1"]
        forms += bytes([5, 145]) + pack("<HHHHH", 2, 3, 412, 9, 0)
        forms += bytes([flags, 16, 0, 255, 0])
        for i, code in enumerate((31, 2, 71)):
            forms += bytes([9, 7, i+4, 0, 0, 0, code])
        forms += end
        before = bytes([2])
    if wrong:
        names[2] = "Wrong setting"
    strings = pack("<II", 52, 52) + bytes(34) + b"en-US\0"
    for name in names:
        strings += b"\x14" + name.encode("utf-16le") + bytes(2)
    packages = package(2, forms + end*2) + package(4, strings + bytes(1))
    packages += package(8, bytes([1, 1, 6, 0, 0, 2, 127, 255, 4, 0])) + package(223, b"")
    return guid + pack("<I", len(packages)+20) + packages, before


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    for name, source, args in [
        ("decode", "bios-image.c", ["-llzma"]),
        ("test", "test-route.c", ["-ffunction-sections", "-Wl,--gc-sections"]),
        ("fw", "firmware-cli.c", ['-DFW_SYS="."', '-DGUIDE_INDEX="idx"', '-DPREBOOT_ERROR="err"', '-DPREBOOT_INDEX="idx"', "-ljson-c"]),
    ]:
        run(["gcc", "-Wall", "-Wextra", "-O2", source, *args, "-o", root/name], check=True)
    for fan in (False, True):
        def decode(flags=0, wrong=False, duplicate=False, routed=True):
            hii, before = fixture(fan, flags, wrong)
            if duplicate:
                hii *= 2
            sizes = [0]*25
            sizes[7] = len(before)
            data = pack("<4sIII25I", b"RBH2", 0, len(hii), 128 if routed else 0, *sizes)
            (root/"hii").write_bytes(hii)
            (root/"capture").write_bytes(data+hii+before)
            return check_output(["./decode", "--preboot", "capture"], cwd=root)

        for kwargs in [dict(flags=4), dict(flags=1), dict(wrong=True), dict(duplicate=True), dict(routed=False)]:
            assert b"HMAP" not in decode(**kwargs), kwargs
        index = decode()
        assert b"HMAP" in index, index[:200]
        (root/"idx").write_bytes(index)
        status = check_output(["./fw", "submit"], cwd=root)
        assert (b"CPU PWM available" if fan else b"memory available") in status, status
        assert (b"Fan available" if fan else b"XMP available") in status, status
        efivars = root/"firmware/efi/efivars"
        efivars.mkdir(parents=True, exist_ok=True)
        args = ["./fw", "submit"] + ("- 0 20 20 25 65 75 70 100".split() if fan else ["1"])
        if fan:
            unsafe = args.copy()
            unsafe[6] = "15"
            assert run(unsafe, cwd=root, stdin=DEVNULL, capture_output=True).returncode == 1
        master, slave = pty.openpty()
        try:
            os.write(master, b"UEFI\n")
            run(args, cwd=root, stdin=slave, check=True, timeout=3)
            assert b"Pending yes" in check_output(["./fw", "submit"], cwd=root)
        finally:
            os.close(slave)
            os.close(master)
        record, = efivars.glob("ReBitGuide-*")
        (root/"queue").write_bytes(record.read_bytes()[4:])
        record.unlink()
        run(["./test", "hii", "queue"], cwd=root, check=True)
