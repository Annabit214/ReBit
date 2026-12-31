// SPDX-License-Identifier: GPL-2.0-or-later
#include "guide.h"
#ifndef GUIDE_INDEX
#define GUIDE_INDEX "/run/preboot-index"
#endif
static int guide_pages(void) {
  char board[160], version[128], date[64], maker[160];
  if (!fw_line(FW_SYS "/class/dmi/id/board_name", board, sizeof board) ||
      !fw_line(FW_SYS "/class/dmi/id/board_vendor", maker, sizeof maker) ||
      !fw_line(FW_SYS "/class/dmi/id/bios_version", version, sizeof version) ||
      !fw_line(FW_SYS "/class/dmi/id/bios_date", date, sizeof date) ||
      (!strcasestr(maker, "micro-star") && strcasecmp(maker, "MSI")) ||
      strcmp(board, "A320M-A PRO (MS-7C51)") || strcmp(version, "1.30") ||
      strcmp(date, "11/08/2019"))
    return 0;
  FILE *f = fopen(GUIDE_INDEX, "r");
  char line[1600];
  int pages = 0;
  while (f && fgets(line, sizeof line, f)) {
    unsigned x, fan;
    if (sscanf(line, "H\tUEFI snapshot\t%*u\t%*u\t%*u\t%*u\t%u\t%u", &x,
               &fan) == 2) {
      pages = (x == 1) + 2 * (fan == 1);
      break;
    }
  }
  if (f)
    fclose(f);
  return pages;
}
static int guide_pending(void) {
  struct guide check;
  return efi_file_value(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX, &check,
                        sizeof check) != -1;
}
static int guide_save(const struct guide *g) {
  int wanted = !!g->profile + 2 * g->fan;
  if (!guide_valid(g) || (guide_pages() & wanted) != wanted || guide_pending())
    return 0;
  uint8_t record[4 + sizeof *g] = {7};
  memcpy(record + 4, g, sizeof *g);
  int fd = open(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX,
                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0)
    return 0;
  int ok = write(fd, record, sizeof record) == sizeof record;
  struct guide check;
  return !close(fd) && ok &&
         efi_file_value(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX, &check,
                        sizeof check) == sizeof check &&
         !memcmp(g, &check, sizeof check);
}
