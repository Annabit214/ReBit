// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include "firmware.h"
#include "fw-plan.h"
#include "live.h"
static int confirm(void) {
  char buf[16];
  printf("Firmware change. Type UEFI to confirm: ");
  fflush(stdout);
  return isatty(0) && fgets(buf, sizeof buf, stdin) && !strcmp(buf, "UEFI\n");
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "preboot"))
    return live_json(1);
  int setup = fw_setup_state();
  if (argc == 2 && (!strcmp(argv[1], "setup") || !strcmp(argv[1], "cancel"))) {
    int enable = !strcmp(argv[1], "setup");
    if (setup != !enable)
      return puts("Unavailable or already requested."), 1;
    puts(enable ? "Open motherboard setup on next restart."
                : "Cancel the setup request.");
    if (!confirm())
      return 2;
    if (!fw_setup(enable))
      return puts("Could not verify the firmware request."), 1;
    return puts("Request verified. No restart performed."), 0;
  }
  fw_options();
  if (argc == 2 && !strcmp(argv[1], "json"))
    return live_json(0);
  if (argc >= 4 && !(argc % 2) && !strcmp(argv[1], "set")) {
    for (int a = 2; a < argc; a += 2) {
      int old = planned;
      for (int i = 0; i < option_count; i++) {
        FwOption *o = options_fw + i;
        char key[280], val[128];
        snprintf(key, sizeof key, "%.95s/%.159s", o->provider, o->key);
        if (strcmp(key, argv[a]))
          continue;
        for (int j = 0; fw_choice(o, j, val); j++)
          if (!strcmp(argv[a + 1], val)) {
            fw_stage(o, j);
            break;
          }
        break;
      }
      if (planned == old)
        return puts("Unavailable, unchanged, duplicate or over 16 changes."), 1;
      printf("%s  %s -> %s\n", argv[a], fw_queue[old].before.value,
             fw_queue[old].after);
    }
    puts("Writes in order. No rollback. Memory changes can prevent startup.");
    if (!confirm())
      return 2;
    char msg[200];
    int ok = fw_apply_plan(msg, sizeof msg);
    puts(msg);
    return !ok;
  }
  if (argc != 1)
    return puts("rebit-bios [json | preboot | setup | cancel | set "
                "PROVIDER/KEY VALUE ...]"),
           2;
  unsigned char secure;
  printf("Firmware setup   %s\n", setup < 0 ? "Manual entry"
                                  : setup   ? "Next restart"
                                            : "Available");
  printf("Secure Boot      %s\n", efi_value("SecureBoot", &secure, 1) == 1
                                      ? (secure ? "Enabled" : "Disabled")
                                      : "Unknown");
  fw_sensors();
  for (int i = 0; i < sensor_count; i++)
    printf("%-34s %s\n", sensors_fw[i].label, sensors_fw[i].value);
  printf("%d board options%s%s\n", option_count,
         fw_overflow ? " (truncated)" : "",
         fw_pending ? " (restart pending)" : "");
  for (int i = 0; i < option_count; i++) {
    FwOption *o = options_fw + i;
    printf("%s/%s  %s  [%s]\n", o->provider, o->key, o->value,
           o->editable ? o->choices : "read only");
  }
  return 0;
}
