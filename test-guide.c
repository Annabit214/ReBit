// SPDX-License-Identifier: GPL-2.0-or-later
// Tests operate on a local tree, never host firmware.
#define _GNU_SOURCE
#define FW_SYS "."
#define GUIDE_INDEX "preboot"
#include "firmware.h"
#include "guide-linux.h"
#include <assert.h>
static void field(const char *name, const char *value) {
  FILE *f = fopen(name, "w");
  assert(f);
  fputs(value, f);
  assert(!fclose(f));
}
int main(void) {
  char dir[] = "/tmp/rebit-guide-XXXXXX";
  assert(mkdtemp(dir) && !chdir(dir));
  assert(!system("mkdir -p class/dmi/id firmware/efi/efivars"));
  struct guide g = {
      {'R', 'B', 'G', 1}, 2, 1, {30, 45, 60, 75}, {40, 60, 80, 100}};
  assert(!guide_save(&g));
  field("class/dmi/id/board_vendor", "Micro-Star International Co., Ltd.");
  field("class/dmi/id/board_name", "A320M-A PRO (MS-7C51)");
  field("class/dmi/id/bios_version", "1.30");
  field("class/dmi/id/bios_date", "11/08/2019");
  field("preboot", "H\tUEFI snapshot\t16\t12\t11\t200\t2\t1\t1\n");
  assert(guide_pages() == 2 && !guide_save(&g));
  field("preboot", "H\tUEFI snapshot\t16\t12\t11\t200\t1\t1\t1\n");
  assert(guide_pages() == 3);
  g.temp[1] = 29;
  assert(!guide_save(&g));
  g.temp[1] = 45;
  g.speed[1] = 200;
  assert(!guide_save(&g));
  g.speed[1] = 60;
  g.temp[0] = 0;
  assert(guide_valid(&g));
  g.temp[0] = 5;
  assert(!guide_valid(&g));
  g.temp[0] = 0;
  assert(guide_save(&g) && guide_pending() && !guide_save(&g));
  assert(!system("rm -r firmware class preboot") && !chdir("/") && !rmdir(dir));
  puts("Guide checks passed");
}
