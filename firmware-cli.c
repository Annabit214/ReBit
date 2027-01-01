// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include "firmware.h"
#include "fw-plan.h"
#include "guide-linux.h"
#include "live.h"
static int confirm(void) {
  char buf[16];
  printf("Firmware change. Type UEFI to confirm: ");
  fflush(stdout);
  return isatty(0) && fgets(buf, sizeof buf, stdin) && !strcmp(buf, "UEFI\n");
}
int main(int argc, char **argv) {
  if (argc >= 2 && !strcmp(argv[1], "inventory")) {
    inventory_mode = argc > 2 ? argv[2] : "summary";
    if (argc > 3 || !inventory_valid()) {
      puts("rebit-bios inventory [summary|other|stored|preboot|missing|all]");
      return 2;
    }
    fw_options();
    return live_json(0);
  }
  int submit = argc >= 2 && !strcmp(argv[1], "submit");
  if (submit || (argc >= 2 && !strcmp(argv[1], "guide"))) {
    if (argc == 2) {
      int mask = guide_pages();
      struct binding m;
      printf("UEFI direct routes / memory %s / CPU PWM %s\n",
             direct_map(1, &m) ? "available" : "unavailable",
             direct_map(2, &m) ? "available" : "unavailable");
      printf("Firmware browser guide   XMP %s   Fan %s   Pending %s\n",
             mask & 1 ? "available" : "unavailable",
             mask & 2 ? "available" : "unavailable",
             guide_pending() ? "yes" : "no");
      return 0;
    }
    if ((argc != 3 && argc != 11) || strlen(argv[2]) != 1 ||
        !strchr("-012", *argv[2]))
      return puts("rebit-bios guide|submit -|0|1|2 [C1 PWM1 C2 PWM2 C3 PWM3 C4 "
                  "PWM4]"),
             2;
    struct guide g = {{'R', 'B', 'G', 1},
                      *argv[2] == '-' ? 0 : *argv[2] - '0' + 1,
                      argc == 11,
                      {0},
                      {0}};
    for (int i = 3; i < argc; i++) {
      if (!*argv[i] || strlen(argv[i]) > 3 ||
          strspn(argv[i], "0123456789") != strlen(argv[i]) ||
          atoi(argv[i]) > 100)
        return 2;
      (i % 2 ? g.temp : g.speed)[(i - 3) / 2] = atoi(argv[i]);
    }
    int wanted = !!g.profile + 2 * g.fan;
    struct binding m;
    uint8_t block[8];
    if (!guide_valid(&g) ||
        (submit ? (!direct_map(wanted, &m) || !prepare_block(&m, &g, block))
                : (guide_pages() & wanted) != wanted) ||
        guide_pending())
      return puts("No compatible pages, invalid plan or pending guide."), 1;
    if (submit)
      puts(
          "Queue a firmware write. Confirm again during next ReBit UEFI boot.");
    else
      puts(
          "Save a one-time EFI reminder. You must enter and save the values in "
          "setup.");
    if (g.profile)
      printf("XMP %s\n", g.profile == 1   ? "Disabled"
                         : g.profile == 2 ? "Profile 1"
                                          : "Profile 2");
    if (g.fan)
      for (int i = 0; i < 4; i++)
        printf("P%d  %u C  %u%%\n", i + 1, g.temp[i], g.speed[i]);
    if (!confirm())
      return 2;
    if (submit)
      return submit_next(&g) ? (puts("Queued. Boot this USB in UEFI mode."), 0)
                             : (puts("Queue failed."), 1);
    if (!guide_save(&g))
      return puts("Guide not verified."), 1;
    return puts("Guide saved. Boot this ReBit USB in UEFI mode."), 0;
  }
  if (argc == 2 && !strcmp(argv[1], "origin")) {
    unsigned char data[16384];
    uint16_t id;
    if (isatty(1) || efi_value("BootCurrent", &id, 2) != 2)
      return 1;
    char key[12];
    snprintf(key, sizeof key, "Boot%04X", id);
    int n = efi_value(key, data, sizeof data);
    if (n < 8)
      return 1;
    return fwrite(&id, 2, 1, stdout) != 1 ||
           fwrite(data, 1, n, stdout) != (size_t)n;
  }
  if (argc == 2 && !strcmp(argv[1], "stats")) {
    FILE *f = fopen(PREBOOT_INDEX, "r");
    char line[1600], state[96];
    unsigned lists, forms, buffers, bytes, xmp = 0, fan = 0, routed = 0;
    while (f && fgets(line, sizeof line, f)) {
      if (sscanf(line, "H\t%95[^\t]\t%u\t%u\t%u\t%u\t%u\t%u\t%u", state, &lists,
                 &forms, &buffers, &bytes, &xmp, &fan, &routed) >= 5) {
        printf("%s / %u package lists / %u form packages / %u buffers / %u "
               "bytes / read only\n",
               state, lists, forms, buffers, bytes);
        printf("MSI page matches    A-XMP %u    CPU fan %u\nSetup read via HII "
               "driver    %s\n",
               xmp, fan, routed & 1 ? "yes" : "no");
        fw_options();
        struct binding m;
        printf("UEFI direct routes / memory %s / CPU PWM %s\n",
               direct_map(1, &m) ? "available" : "unavailable",
               direct_map(2, &m) ? "available" : "unavailable");
        int profiles = 0, writable = 0, points = 0, point_writes = 0;
        for (int j = 0; j < option_count; j++) {
          FwOption *o = options_fw + j;
          if (profile_label(o->name)) {
            profiles++;
            writable += o->editable;
          }
          if (fan_slot(o->name)) {
            points++;
            point_writes += o->editable;
          }
        }
        printf("Linux driver fields / profiles %d of %d writable / CPU fan %d "
               "of %d writable%s\n",
               writable, profiles, point_writes, points,
               fw_overflow ? " (partial)" : "");
        fclose(f);
        return 0;
      }
    }
    if (f)
      fclose(f);
    puts("No preboot capture. Use UEFI Desktop.");
    return 1;
  }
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
    return puts("rebit-bios [json | preboot | stats | setup | cancel | set "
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
