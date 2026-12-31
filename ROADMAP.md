# Recovery roadmap

- **Boot Config**
  - [ ] Discover Windows installations and EFI system partitions without assuming drive letters.
  - [ ] Add BCDBoot job review for UEFI boot files and BCD recovery.
  - [ ] Add Bootrec scanning, BCD rebuild and separate legacy MBR recovery with backups and explicit target review.
- **Disk Management**
  - [x] Add DiskPart-style selection, review and queued changes.
  - [x] Add Linux filesystem checks and limited offline repairs.
  - [ ] Add a handoff for full Windows CHKDSK and show its results separately from ntfsfix.
- **File System**
  - [ ] Add an offline Windows repair panel for SFC system file verification and repair.
  - [ ] Add DISM image health checks, repair source selection and servicing logs.
- **Windows Recovery**
  - [x] Export reviewed command files for manual execution in a separate recovery environment.
  - [ ] Test jobs under Windows Recovery using expendable installations. Validate OS, drive letters and tool availability before enabling writes.
