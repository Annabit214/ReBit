# SPDX-License-Identifier: GPL-2.0-or-later
"""Check page matching with local MSI form bytes, without running firmware."""
import pathlib
import struct
import subprocess
import tempfile

rom = pathlib.Path('dist/E7C51AMS.130')
if not rom.exists():
    raise SystemExit('Provide the optional MSI reference first')
with tempfile.TemporaryDirectory() as work:
    exe = pathlib.Path(work) / 'scan'
    subprocess.run(['gcc', 'bios-image.c', '-llzma', '-o', exe], check=True)
    raw = subprocess.check_output([exe, '--raw', rom], text=True)
    forms = b''.join(bytes.fromhex(line.split()[2]) for line in raw.splitlines()
                     if line.startswith('009170E0/003B1728+'))
    assert len(forms) == 0x125CC - 4
    for match in (1, 0):
        if not match:
            forms = forms[:2] + bytes(16) + forms[18:]
        package = struct.pack('<I', (2 << 24) + len(forms) + 4) + forms
        size = len(package) + 24
        header = struct.pack('<4sII', b'RBH2', 0, size) + bytes(104)
        capture = pathlib.Path(work) / 'capture'
        capture.write_bytes(header + bytes(16) + struct.pack('<I', size) +
                            package + bytes([4, 0, 0, 223]))
        result = subprocess.check_output([exe, '--preboot', capture], text=True)
        expected = f'\t{match}\t{match}\t0'
        assert any(row.startswith('H\t') and row.endswith(expected)
                   for row in result.splitlines())
print('MSI form signatures and mismatched GUID passed')

# Replay real IFR with test labels and synthetic values, without DMI or a
# reference index. Validate the generic evaluator on every selector branch.
with tempfile.TemporaryDirectory() as work:
    exe = pathlib.Path(work) / 'scan'
    subprocess.run(['gcc', 'bios-image.c', '-llzma', '-o', exe], check=True)
    rows = [bytes.fromhex(line.split()[2]) for line in raw.splitlines()
            if line.startswith('009170E0/003B1728+')]
    labels = {}
    for row in rows:
        if row[0] in (5, 7):
            q = int.from_bytes(row[6:8], 'little')
            if q in (0x9b, 0x29e7, 0x2a40, 0x2ab6, 0x28cb):
                labels[int.from_bytes(row[2:4], 'little')] = 'CPU Fan' if q == 0x28cb else 'A-XMP'
    strings = struct.pack('<II', 52, 52) + bytes(34) + b'en-US\0'
    for k in range(1, max(labels)+1):
        strings += b'\x14' + labels.get(k,'').encode('utf-16le') + bytes(2)
    forms = b''.join(rows)
    forms_pkg = struct.pack('<I', (2 << 24) + len(forms) + 4) + forms
    text_pkg = struct.pack('<I', (4 << 24) + len(strings) + 5) + strings + bytes(1)
    size = len(forms_pkg) + len(text_pkg) + 24
    hii = bytes(16) + struct.pack('<I', size) + forms_pkg + text_pkg + bytes([4,0,0,223])
    lengths = [0]*25
    lengths[0], lengths[8] = 1428, 177
    header = struct.pack('<4sIII25I', b'RBH2', 0, size, 0, *lengths)
    cases = [(i, 3, name) for i, name in enumerate(['', 'Q29E7', 'Q2A40', 'Q29E7', 'Q2AB6'])]
    cases.append((2, 0, ''))  # Q033F allows the second selector but Q034A hides it
    for branch, enable, expected in cases:
        flags = bytearray(177)
        flags[1], flags[112] = branch, enable
        setup = bytearray(1428)
        setup[666] = 1
        capture = pathlib.Path(work) / 'capture'
        capture.write_bytes(header+hii+setup+flags)
        result = subprocess.check_output([exe, '--preboot', capture], text=True)
        lines = [r for r in result.splitlines() if 'A-XMP' in r and 'candidate' in r]
        assert len(lines)==bool(expected) and (not lines or expected in lines[0]), lines
        if not enable:
            row = next(r for r in result.splitlines() if 'Q2A40  /' in r)
            assert 'Hide yes Q034A unnamed = 0' in row and 'Hide no Q033F unnamed != 2' in row
            assert 'hidden lock? callback' in row
        assert any('Q28CB' in r and 'candidate' in r and 'callback' in r for r in result.splitlines())
print('MSI IFR visibility across six simulated flag states passed')
