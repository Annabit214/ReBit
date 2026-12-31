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
        header = struct.pack('<4sII', b'RBH1', 0, size) + bytes(72)
        capture = pathlib.Path(work) / 'capture'
        capture.write_bytes(header + bytes(16) + struct.pack('<I', size) +
                            package + bytes([4, 0, 0, 223]))
        result = subprocess.check_output([exe, '--preboot', capture], text=True)
        expected = f'\t{match}\t{match}\t0'
        assert any(row.startswith('H\t') and row.endswith(expected)
                   for row in result.splitlines())
print('MSI form signatures and mismatched GUID passed')
