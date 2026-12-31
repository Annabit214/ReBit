# ReBit 1.4 — Preboot firmware pages and reboot destinations

## Changes and reasons

- Added explicit UEFI USB menu commands for MSI 7C51 A-XMP and CPU fan controls. The motherboard's own form browser handles edits and saving when the live page matches. Several selectors share a label, so the reader cannot infer the active one from the name.
- Added an OVMF test page and a separate setup shortcut. The normal preboot reader remains read-only. Manual Tune drafts are labeled and never copied to firmware.
- Added a reboot dropdown with normal startup, firmware setup where supported and active registered boot entries. Capture the current EFI option in RAM at startup and prefer its USB path when identifiable. Preserve existing scheduled requests by default. Verify a new one-time request before restarting.
- Kept the BIOS list visible on click, moved help below the results, labeled XMP question IDs, added Shift+1 for full-screen details and put Review immediately before Setup.
- Moved capture counts and matching MSI page counts to `rebit-bios stats` to free space in the browser.

## Tests

- QEMU UEFI and legacy USB boot. Confirmed the UEFI USB default, one-time reboot back to the desktop, firmware menu destination and normal-only legacy fallback.
- Replaced the virtual USB media with version 1.3 while 1.4 ran in RAM. Rebooting to the same virtual USB loaded 1.3.
- Used the VM firmware page to save a 1024x768 display preference. Verified the value after a reset with disposable OVMF variables. Tested inline help, full-screen help, Escape and stats.
- Matched both pages in form bytes from the local MSI v1.30 image and rejected a changed form-set GUID with test-pages.py.
- Passed preboot, live values, image and firmware fixture checks. Verified the ISO checksum.

## Limits

- MSI hardware editing has not been verified. The firmware must publish the expected page, implement SendForm and support its callbacks outside normal setup. A page can be unavailable, incomplete or unresponsive. Use normal firmware setup if needed. No automatic XMP, fan, chip or setup-buffer writes.
- Boot entries can be stale. The USB path is not a serial number. Reinsert the verified stick in the same port. Unregistered OS partitions and legacy one-time routing are unsupported.
