// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include "disk.h"
int main(int argc, char **argv) {
  static Layout l;
  int binary = argc > 1 && !strcmp(argv[1], "--binary");
  if (binary) {
    argc--;
    argv++;
  }
  if (argc < 2 || !strcmp(argv[1], "--help")) {
    puts(
        "rebit-disk [--binary] /dev/DISK [ACTION ROW [VALUE]]\n"
        "List the disk first. ROW is the displayed row, not a partition "
        "number.\n"
        "Actions: New ROW MB|max, Rename ROW NAME, Format ROW "
        "ext4|fat32|exfat,\n"
        "Delete ROW, init 1 (new GPT on a blank disk). --binary uses MiB.\n"
        "All changes require interactive confirmation. List disks with lsblk.");
    return argc < 2;
  }
  if (!dm_scan(&l, argv[1])) {
    puts(dm_error);
    return 1;
  }
  char size[32];
  dm_size(size, l.size, binary);
  printf("%s  %s  %s  %s  %s\n", l.node, l.model, size, l.table, l.lock);
  for (int i = 0; i < l.count; i++) {
    Slice *s = &l.parts[i];
    dm_size(size, s->size, binary);
    printf("%3d  %-16s %12s  %-9s  %s  %s  %s  start=%llu B\n", i + 1, s->path,
           size, s->fs, s->name, s->label, s->flags, s->start);
  }
  if (argc == 2)
    return 0;
  int op = 0;
  while (op < DM_INIT && strcasecmp(argv[2], dm_verbs[op]))
    op++;
  if (argc != (op <= DM_FORMAT ? 5 : 4) ||
      (op == DM_INIT && strcasecmp(argv[2], "init")))
    return 2;
  char *end;
  long n = strtol(argv[3], &end, 10);
  const char *arg = argc == 5 ? argv[4] : "";
  if (*end || n < 1 || n > l.count || !dm_valid(&l, n - 1, op, arg, binary)) {
    puts(*dm_error ? dm_error : "Invalid row.");
    return 2;
  }
  char answer[96], token[96];
  snprintf(token, sizeof token, "APPLY %.74s", l.node + 5);
  printf(
      "%s %s on %s %s %s. Data may be lost permanently.\nType %s to commit: ",
      dm_verbs[op], l.parts[n - 1].path, l.node, arg,
      op == DM_CREATE ? (binary ? "MiB" : "MB") : "", token);
  fflush(stdout);
  if (!isatty(0) || !fgets(answer, sizeof answer, stdin) ||
      !strchr(answer, '\n'))
    return 2;
  answer[strcspn(answer, "\n")] = 0;
  if (strcmp(answer, token))
    return 2;
  if (!dm_apply(&l, n - 1, op, arg, binary)) {
    puts(dm_error);
    return 1;
  }
  puts("Applied. Refresh the disk list.");
  return 0;
}
