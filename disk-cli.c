// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include "disk.h"
#include "diskpart.h"
int main(int argc, char **argv) {
  static Layout l;
  const char *prog = strrchr(argv[0], '/');
  prog = prog ? prog + 1 : argv[0];
  if (argc > 1 && !strcmp(argv[1], "--export") &&
      (!strcmp(prog, "diskpart") || !strcmp(prog, "chkdsk"))) {
    argv[0] = !strcmp(prog, "diskpart") ? "/etc/diskpart" : "/etc/chkdsk";
    execv(argv[0], argv);
    perror("Export");
    return 2;
  }
  if (!strcasecmp(prog, "diskpart")) {
    if (argc != 1 || !isatty(0))
      return 2;
    if (diskpart(&l))
      return 0;
    goto review;
  }
  if (!strcasecmp(prog, "chkdsk")) {
    if (dp_check(argc, argv, &l))
      return 2;
    puts(
        "Linux filesystem tools. NTFS uses ntfsfix, not a full Windows check.");
    puts(plan[0].summary);
    if (argc == 3 && !isatty(0))
      return 2;
    goto review;
  }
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
        "ext4|fat32|exfat|ntfs,\n"
        "Delete ROW, init 1 (new GPT on a blank disk). --binary uses MiB.\n"
        "Resize ROW MB|max, Move ROW START_MB (absolute offset).\n"
        "Check ROW, Repair ROW (NTFS limited). Log /run/rebit-resize.log.\n"
        "Use queue instead of ACTION for interactive review.\n"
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

  int interactive = argc == 3 && !strcmp(argv[2], "queue");
  if (!isatty(0))
    return 2;
  if (interactive)
    puts("Enter actions using original rows. list / undo / clear / apply / "
         "quit");
  for (;;) {
    char line[192], *verb, *number, *value;
    if (interactive) {
      printf("queue[%d]> ", queued);
      fflush(stdout);
      if (!fgets(line, sizeof line, stdin))
        return 0;
      if (!strchr(line, '\n'))
        return 2;
      line[strcspn(line, "\n")] = 0;
      verb = strtok(line, " ");
      if (!verb)
        continue;
      if (!strcmp(verb, "quit"))
        return 0;
      if (!strcmp(verb, "clear")) {
        queued = 0;
        continue;
      }
      if (!strcmp(verb, "undo")) {
        if (queued)
          queued--;
        continue;
      }
      if (!strcmp(verb, "list") || !strcmp(verb, "apply")) {
        for (int i = 0; i < queued; i++)
          puts(plan[i].summary);
        if (!queued || strcmp(verb, "apply"))
          continue;
        break;
      }
      number = strtok(NULL, " ");
      value = strtok(NULL, "");
    } else {
      if (argc < 4 || argc > 5)
        return 2;
      verb = argv[2];
      number = argv[3];
      value = argv[4];
    }
    int op = 0;
    while (op < DM_COUNT &&
           strcasecmp(verb, op == DM_INIT ? "init" : dm_verbs[op]))
      op++;
    char *end;
    long n = strtol(number ? number : "", &end, 10);
    if (op == DM_COUNT || *end || n < 1 || n > l.count ||
        !!value == (op == DM_DELETE || op == DM_INIT || op == DM_CHECK ||
                    op == DM_REPAIR))
      puts("Invalid action, row or value. See rebit-disk --help.");
    else if (!enqueue(&l, n - 1, op, value ? value : "", binary))
      puts(dm_error);
    else {
      puts(plan[queued - 1].summary);
      if (!interactive)
        break;
    }
    if (!interactive)
      return 2;
  }
review:
  if (queued == 1 && plan[0].op == DM_CHECK) {
    int done;
    int ok = apply_plan(&l, &done);
    puts(ok ? "Check completed. See /run/rebit-resize.log" : dm_error);
    return !ok;
  }
  char answer[96], token[96];
  snprintf(token, sizeof token, "APPLY %.74s", l.node + 5);
  printf("Permanent loss possible. No rollback. Type %s to commit: ", token);
  fflush(stdout);
  if (!fgets(answer, sizeof answer, stdin) || !strchr(answer, '\n'))
    return 2;
  answer[strcspn(answer, "\n")] = 0;
  if (strcmp(answer, token))
    return 2;
  int done;
  if (!apply_plan(&l, &done)) {
    printf("%d verified. Stopped: %s\n", done, dm_error);
    return 1;
  }
  puts("Applied. Refresh the disk list.");
  return 0;
}
