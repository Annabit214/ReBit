// SPDX-License-Identifier: GPL-3.0-or-later
#include "guide.h"
extern int grub_efi_set_variable(const char *, const struct rb_guid *, void *,
                                 size_t);
static void *guide_command;
static int show_guide(void *cmd, int argc, char **argv) {
  (void)cmd;
  (void)argc;
  (void)argv;
  const struct rb_guid guid = {
      0x0b41032f,
      0x6ffa,
      0x4176,
      {0x85, 0xe4, 0xe8, 0x62, 0x2b, 0xb2, 0x51, 0xe3}};
  size_t n = 0;
  void *data = NULL;
  if (grub_efi_get_variable(GUIDE_NAME, &guid, &n, &data) || !data)
    return 0;
  struct guide g = {0};
  if (n == sizeof g)
    grub_memmove(&g, data, n);
  grub_free(data);
  if (!guide_valid(&g))
    return 0;
  if (grub_efi_set_variable(GUIDE_NAME, &guid, NULL, 0)) {
    grub_printf("ReBit could not clear the guide. Skipping.\n");
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    if (i ? !g.fan : !g.profile)
      continue;
    grub_printf("\nReBit  /  Reviewed targets    (manual entry required)\n");
    if (!i)
      grub_printf("A-XMP   %s\n", g.profile == 1   ? "Disabled"
                                  : g.profile == 2 ? "Profile 1"
                                                   : "Profile 2");
    else
      for (unsigned k = 0; k < 4; k++)
        grub_printf("CPU Fan1  P%u    %u C    %u%% PWM\n", k + 1,
                    (unsigned)g.temp[k], (unsigned)g.speed[k]);
    grub_printf(
        "Enter and save these in the firmware browser. Nothing applied "
        "automatically.\nEnter opens the page. Any other key skips it.\n");
    int key = grub_getkey();
    if (key == 13 || key == 10) {
      char *page = i ? "fan" : "xmp";
      open_form(NULL, 1, &page);
    }
  }
  return 0;
}
