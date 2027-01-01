# SPDX-License-Identifier: GPL-2.0-or-later
"""Synthetic live UEFI forms independent of the optional board reference."""
import struct
import subprocess
import tempfile
from pathlib import Path


def pack(fmt, *args):
    return struct.pack("<" + fmt, *args)


def package(kind, body):
    return pack("I", (kind << 24) + len(body) + 4) + body


def capture(gate, profile, pwm, missing=False):
    guid = bytes(range(16))
    store = b"LabThermalSetup\0"
    end = bytes([41, 2])
    forms = bytes([14, 151]) + guid + bytes(5)
    forms += bytes([36, 22 + len(store)]) + guid + pack("HH", 11, 3) + store
    forms += bytes([1, 134]) + pack("HH", 12, 1)

    def question(op, name, identifier, offset, callback=0):
        return bytes([op, 145]) + pack("HHHHH", name, 0, identifier, 11, offset) + bytes([callback, 16, 0, 100, 1])

    forms += question(7, 2, 88, 0) + end
    for identifier, hidden in [(90, 0), (91, 1)]:
        forms += bytes([10, 130, 18, 6]) + pack("HH", 88, hidden)
        forms += question(5, 3, identifier, 1, 4)
        for i in range(2):
            forms += bytes([9, 7, i + 4, 0, 0, 0, i])
        forms += end * 2
    forms += question(7, 6, 99, 2, 4) + end * 3
    strings = pack("II", 52, 52) + bytes(34) + b"en-US\0"
    for prompt in ["Lab", "Gate", "EXPO", "Off", "Preset", "Pump PWM"]:
        strings += b"\x14" + prompt.encode("utf-16le") + bytes(2)
    packages = package(2, forms) + package(4, strings + bytes(1)) + package(223, b"")
    hii = guid + pack("I", len(packages) + 20) + packages
    data = b"" if missing else bytes([gate, profile, pwm])
    sizes = [0] * 25
    sizes[7] = len(data)
    return pack("4sIII25I", b"RBH2", 0, len(hii), 0, *sizes) + hii + data


with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    scan = root / "decode"
    subprocess.run(["gcc", "bios-image.c", "-llzma", "-o", scan], check=True)
    script = root / "probe"
    script.write_text(Path("rebit-probe").read_text().replace("/run/preboot-index", str(root / "index")).replace(
        "/bin/rebit-bios stats", "echo 'Fixture stats'"))

    def probe(data, *args):
        temp = root / "capture"
        temp.write_bytes(data)
        (root / "index").write_bytes(subprocess.check_output([scan, "--preboot", temp]))
        return subprocess.check_output(["sh", script, *args], text=True)

    base = capture(1, 0, 55)
    assert "Hide no Q0058 Gate = 0" in probe(base)
    assert "Hide yes Q0058 Gate" in probe(base)
    assert "Hide ? Q0058 Gate" in probe(capture(0, 0, 55, True))
    assert "Likely selector: Q005A" in probe(base), probe(base)
    assert "Likely selector: Q005B" in probe(capture(0, 0, 55))
    assert "Selector unresolved" in probe(capture(0, 0, 55, True))
    probe(base, "save", root / "baseline")
    report = probe(capture(1, 0, 62), "compare", root / "baseline")
    assert "Q0063 Pump PWM 55 -> 62" in report and "1 changed" in report, report
    print("Independent EXPO visibility, missing data and fan comparison passed")

    full = root / "before.txt"
    full.write_text(probe(base, "report"))
    original = full.read_text()
    assert "Fixture stats" in original and "# End readings 3" in original
    after = capture(1, 1, 60)
    changes = probe(after, "compare", full)
    assert "55 -> 60" in changes and "Off -> Preset" in changes
    assert "0 changed" in probe(base, "compare", full)
    for invalid in [original.replace("# System ", "# System Other model "),
                    original.split("# End readings")[0], "wrong file"]:
        full.write_text(invalid)
        try:
            probe(base, "compare", full)
        except subprocess.CalledProcessError:
            continue
        raise AssertionError("Invalid report accepted")
    print("Full report round-trip, changes and rejection tests passed")

    # Plans are data only. IDs must remain unique across boots.
    target = root / "targets.txt"
    target.write_text(probe(base, "plan", "1"))
    assert "Profile DIFF" in probe(base, "compare", target)
    assert "Profile unverified" in probe(capture(0, 0, 55, True), "compare", target)
    for args in [("3",), ("-",), ("1", "0", "20", "20", "10", "65", "75", "70", "100")]:
        try:
            probe(base, "plan", *args)
        except subprocess.CalledProcessError:
            continue
        raise AssertionError("Invalid targets accepted")

    def readings(mode="PWM Mode", duty=20):
        points = [(0, 20), (20, duty), (65, 75), (70, 100)]
        rows = [("CPU Fan1 fan type select", mode), ("CPU Fan1 Smart Fan Control", "Enabled")]
        for n, (t, speed) in enumerate(points, 1):
            rows.extend([(f"CPU Fan1 level {n} Temperature", t), (f"CPU Fan1 level {n} Fan Speed", speed)])
        (root / "index").write_text("".join(
            f"P\t{name}\tMonitor\tPreboot / Q{i:04X}  /  Number  /  test  /  candidate lock? callback  /  ABCD-F1234\t{value}\n"
            for i, (name, value) in enumerate(rows, 1)))

    readings()
    target.write_text(subprocess.check_output(
        ["sh", script, "plan", "-", "0", "20", "20", "25", "65", "75", "70", "100"], text=True))
    def check_targets():
        return subprocess.check_output(["sh", script, "compare", target], text=True)
    assert "P2 PWM% DIFF" in check_targets()
    readings(duty=25)
    assert check_targets().count(" MATCH ") == 8
    readings("DC Mode")
    assert "Fan unverified" in check_targets()
    readings(duty=25)
    target.write_text(target.read_text() + "# Targets 1\n")
    try:
        check_targets()
    except subprocess.CalledProcessError:
        pass
    else:
        raise AssertionError("Duplicate targets accepted")
    print("Target validation, ambiguous selectors, zero baseline and fan mode checks passed")
