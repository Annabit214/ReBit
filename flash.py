#!/usr/bin/env python3
"""Write the local ReBit ISO to one explicitly confirmed USB stick on Linux."""

import argparse
import fcntl
import hashlib
import mmap
import os
from pathlib import Path
import stat
import struct
import time

ISO = Path(__file__).resolve().parent / "dist" / "ReBit.iso"
CHUNK = 256 * 1024
RATE = 3 * 1024 * 1024
BLKGETDISKSEQ = 0x80081280
BLKGETSIZE64 = 0x80081272


def transfer(fd, image, expected, verify_only):
    size = len(image)
    with mmap.mmap(-1, CHUNK) as buffer:
        if not verify_only:
            for offset in range(0, size, CHUNK):
                started = time.monotonic()
                chunk = image[offset:offset + CHUNK]
                buffer[:len(chunk)] = chunk
                if os.pwrite(fd, memoryview(buffer)[:len(chunk)], offset) != len(chunk):
                    raise OSError("Short write")
                print(f"\rWriting {(offset + len(chunk)) * 100 // size}%", end="", flush=True)
                time.sleep(max(0, started + len(chunk) / RATE - time.monotonic()))
            os.fsync(fd)
        print("\nReading back the full ISO...")
        digest = hashlib.sha256()
        for offset in range(0, size, CHUNK):
            n = min(CHUNK, size - offset)
            if os.preadv(fd, [memoryview(buffer)[:n]], offset) != n:
                raise OSError("Short read")
            digest.update(buffer[:n])
        if digest.hexdigest() != expected:
            raise OSError("USB checksum mismatch. Do not boot this copy.")
        print("Verified SHA-256", expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device", type=Path, help="whole removable USB disk")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    node = args.device.resolve(strict=True)
    info = Path("/sys/block") / node.name
    if (node.parent != Path("/dev") or not stat.S_ISBLK(node.stat().st_mode)
            or not info.exists() or "/usb" not in str(info.resolve())
            or (info / "removable").read_text().strip() != "1"):
        raise SystemExit("Select a whole removable USB disk. No partitions or files.")
    seq = int((info / "diskseq").read_text())
    model = (info / "device/model").read_text().strip()
    size = int((info / "size").read_text()) * 512
    sector = int((info / "queue/logical_block_size").read_text())
    image = ISO.read_bytes()
    expected = ISO.with_suffix(".iso.sha256").read_text().split()[0]
    if not image or hashlib.sha256(image).hexdigest() != expected:
        raise SystemExit("Local ISO checksum mismatch.")
    if len(image) > size or len(image) % sector or CHUNK % sector:
        raise SystemExit("Incompatible size or sector alignment.")
    print(f"{node}  {model}  {size / 1e9:.2f} GB")
    flags = os.O_RDONLY
    if not args.verify_only:
        token = f"ERASE {node.name}"
        if input(f"All data on {node} may be lost. Type {token} to proceed: ") != token:
            raise SystemExit("Cancelled.")
        flags = os.O_RDWR | os.O_SYNC
    os.nice(15)
    fd = os.open(node, flags | os.O_EXCL | os.O_DIRECT | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        for request, value in ((BLKGETDISKSEQ, seq), (BLKGETSIZE64, size)):
            if struct.unpack("Q", fcntl.ioctl(fd, request, bytes(8)))[0] != value:
                raise SystemExit("Device changed. Aborting.")
        transfer(fd, image, expected, args.verify_only)
    finally:
        os.close(fd)


if __name__ == "__main__":
    try:
        main()
    except (OSError, EOFError, KeyboardInterrupt) as error:
        raise SystemExit(f"Stopped without verification. {error}")
