# ReBit 1.8

## Changes and reasons

- **BIOS → Reports → Save inventory** exports the full catalog independently of the tuning report. The tab-separated file records the origin, topic, type, status, question ID when present, menu and label. It omits current values, raw bytes and help strings. Review labels before sharing.
- **rebit-bios inventory** summarizes the same catalog. Use `other`, `stored`, `preboot`, `missing` or `all` for detailed lists. This avoids losing rows to the terminal scrollback limit.
- Separate firmware navigation, actions, vendor extensions, unnamed numbers and unnamed choices. The decoder now recognizes 475 additional menu links in the optional MSI reference. Links are navigation records and do not represent new editable controls.
- **Memory** has separate counters and shortcuts to preboot and stored timings, profiles and fabric settings. Exclude RAM disk options from those counts. Show when all selectors are hidden instead of treating a stored fallback as active.
- Probe reports distinguish hiding, graying out and disabling controls. Simple conditions include the referenced question, label when available and comparison against a firmware constant. A question mark means the condition could not be evaluated.

## Tests and limitations

- Verified the ISO checksum and booted QEMU with 256 MiB in UEFI and legacy modes. Read back a GUI inventory export from a virtual FAT USB. The first VM run exposed a RAM disk classification error, now covered by a regression test.
- Passed image, live catalog, preboot, firmware, guide, topic and report tests. Tested six simulated states against the MSI reference forms and an independent EXPO and pump fixture.
- No physical firmware writes or real USB tests. The probe cannot establish the meaning of unnamed flags, execute vendor callbacks or confirm automatic XMP and fan writes. Use the motherboard setup for unsupported changes.
- Classification uses English prompts and menu names. Some headings and variable names may be identifying. GUI exports have a 4 MiB limit. Check for a PARTIAL footer when the reader reaches its limits.
