# ReBit 1.10

- Added experimental UEFI driver submission for memory presets and CPU PWM curves on machines without a writable Linux interface. Use `rebit-bios submit` to check availability.
- Added **Review → Queue UEFI** and a one-time preboot confirmation. GRUB consumes the request, rechecks the live layout and values, asks for uppercase Y, then checks driver readback. This prevents silent replay and rejects stale plans.
- Extended **Save guide** to discover native pages across vendors. Names and help can identify candidate pages. Direct submission additionally requires a unique, fully described, isolated buffer. See [tuning and review](FIRMWARE.md#tuning-and-review).

## Tests

- Built and checked the ISO checksum. Booted the desktop in QEMU with legacy BIOS and OVMF UEFI at 256 MiB. OVMF reported no compatible routes.
- Ran preboot, live inventory, image, firmware, guide, topics, probe and MSI page checks.
- Ran `python3 test-route.py` against simulated firmware for both change types. Covered nonordinal choices, reordered fan fields, unsupported layouts, queue creation, cancellation, replay, stale values, firmware refusal and readback failure.

## Limits

- Experimental. No physical firmware writes tested. One block per restart. Firmware can reject a change or reset values later. Memory settings can prevent startup. No automatic rollback.
- Hidden A-XMP questions and callback-driven fan fields on MS-7C51 v1.30 remain manual. A browser page may omit controls. Confirm changes in motherboard setup.
