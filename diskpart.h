// SPDX-License-Identifier: GPL-2.0-or-later
// Interactive compatibility subset. Use the same queue and validation as ReBit.
static int dp_num(const char *s) {
  if (!s || !*s || strspn(s, "0123456789") != strlen(s) || strlen(s) > 5)
    return -1;
  return atoi(s);
}
static void dp_list(Layout *l) {
  for (int i = 0; i < l->count; i++) {
    Slice *p = l->parts + i;
    char size[32];
    dm_size(size, p->size, 1);
    printf("Row %d   Partition %d   %s   %s   %s   %s\n", i + 1, p->number,
           p->path, p->fs, size, p->name);
  }
}
static int dp_check(int argc, char **argv, Layout *disk) {
  static Layout l;
  if (argc < 2 || argc > 3 || (argc == 3 && strcasecmp(argv[2], "/f")) ||
      strncmp(argv[1], "/dev/", 5) || strlen(argv[1]) >= 80 ||
      strchr(argv[1] + 5, '/')) {
    puts("chkdsk /dev/PART [/f]   Linux checks. NTFS support is limited to "
         "ntfsfix.");
    return 2;
  }
  char node[80];
  strcpy(node, argv[1]);
  while (strlen(node) > 5 && !dm_whole(node))
    node[strlen(node) - 1] = 0;
  if (!dm_scan(&l, node))
    return puts("No parent disk found."), 1;
  for (int i = 0; i < l.count; i++)
    if (l.parts[i].number && !strcmp(l.parts[i].path, argv[1])) {
      if (!enqueue(&l, i, argc == 3 ? DM_REPAIR : DM_CHECK, "", 0))
        return puts(dm_error), 1;
      *disk = l;
      return 0;
    }
  return puts("Select a partition on an offline disk."), 1;
}
static int diskpart(Layout *l) {
  char nodes[128][80], line[192];
  Bytes seq[128];
  int count = 0, selected = -1, row = -1;
  DIR *d = opendir("/sys/block");
  struct dirent *e;
  while (d && count < 128 && (e = readdir(d))) {
    if (strlen(e->d_name) > 73)
      continue;
    snprintf(nodes[count], 80, "/dev/%.73s", e->d_name);
    if (dm_whole(nodes[count])) {
      seq[count] = dm_sys(nodes[count], "diskseq");
      count++;
    }
  }
  if (d)
    closedir(d);
  puts("ReBit DiskPart subset. Changes are queued. Type help.");
  for (;;) {
    printf("DISKPART [%d]> ", queued);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || !strchr(line, '\n'))
      return 1;
    line[strcspn(line, "\n")] = 0;
    char *a = strtok(line, " "), *b = strtok(NULL, " "), *c = strtok(NULL, " "),
         *extra = strtok(NULL, " ");
    if (!a)
      continue;
    if (extra) {
      puts("Too many arguments.");
      continue;
    }
    if (!strcasecmp(a, "exit"))
      return 1;
    if (!strcasecmp(a, "help")) {
      puts("list disk | select disk N | list partition | select partition "
           "N\ndetail disk | detail partition | create partition primary "
           "(first gap)\nformat fs=ntfs quick | delete partition | extend | "
           "shrink desired=MiB\ncheck | repair | list pending | undo | clear | "
           "apply | exit");
      continue;
    }
    if (!strcasecmp(a, "list") && b && !strcasecmp(b, "disk")) {
      for (int i = 0; i < count; i++)
        printf("%c Disk %d  %s  %llu MiB\n", i == selected ? '*' : ' ', i,
               nodes[i], dm_sys(nodes[i], "size") / 2048);
      continue;
    }
    if (!strcasecmp(a, "select") && b && !strcasecmp(b, "disk")) {
      int n = dp_num(c);
      row = -1;
      if (!queued)
        selected = -1;
      if (queued || n < 0 || n >= count) {
        puts("Clear queue or select a listed disk.");
        continue;
      }
      selected = row = -1;
      if (!dm_scan(l, nodes[n]) || l->seq != seq[n]) {
        puts("Disk changed. Restart diskpart.");
        continue;
      }
      selected = n;
      printf("%s %s %s %s\n", l->node, l->model, l->table, l->lock);
      continue;
    }
    if (selected < 0) {
      puts("Select a disk first.");
      continue;
    }
    if (!strcasecmp(a, "list") && b && !strcasecmp(b, "pending")) {
      for (int i = 0; i < queued; i++)
        puts(plan[i].summary);
      continue;
    }
    if (!strcasecmp(a, "list") && b && !strcasecmp(b, "partition")) {
      dp_list(l);
      continue;
    }
    if (!strcasecmp(a, "detail") && b && !strcasecmp(b, "disk")) {
      printf("%s %s %s %s\n", l->node, l->model, l->table, l->lock);
      dp_list(l);
      continue;
    }
    if (!strcasecmp(a, "select") && b && !strcasecmp(b, "partition")) {
      row = -1;
      for (int i = 0; i < l->count; i++)
        if (l->parts[i].number && l->parts[i].number == dp_num(c))
          row = i;
      puts(row < 0 ? "Invalid partition." : l->parts[row].path);
      continue;
    }
    if (!strcasecmp(a, "undo") && !b) {
      if (queued)
        queued--;
      continue;
    }
    if (!strcasecmp(a, "clear") && !b) {
      queued = 0;
      continue;
    }
    if (!strcasecmp(a, "apply") && !b && queued) {
      for (int i = 0; i < queued; i++)
        puts(plan[i].summary);
      return 0;
    }
    int target = row, op = -1;
    char arg[80] = "";
    if (!strcasecmp(a, "create") && b && c && !strcasecmp(b, "partition") &&
        !strcasecmp(c, "primary")) {
      target = -1;
      for (int i = 0; i < l->count; i++)
        if (!l->parts[i].number) {
          target = i;
          break;
        }
      op = DM_CREATE;
      strcpy(arg, "max");
    } else if (row >= 0) {
      Slice *p = l->parts + row;
      if (!strcasecmp(a, "detail") && b && !strcasecmp(b, "partition")) {
        printf("%s %s %s %s %llu bytes at %llu\n", p->path, p->label, p->fs,
               p->flags, p->size, p->start);
        continue;
      }
      if (!strcasecmp(a, "format") && b && c && !strncasecmp(b, "fs=", 3) &&
          strlen(b) < 75 && !strcasecmp(c, "quick")) {
        op = DM_FORMAT;
        strcpy(arg, b + 3);
        for (char *t = arg; *t; t++)
          *t = tolower((unsigned char)*t);
      }
      if (!strcasecmp(a, "delete") && b && !strcasecmp(b, "partition") && !c)
        op = DM_DELETE;
      if (!strcasecmp(a, "check") && !b)
        op = DM_CHECK;
      if (!strcasecmp(a, "repair") && !b)
        op = DM_REPAIR;
      if (!strcasecmp(a, "extend") && !b) {
        op = DM_RESIZE;
        strcpy(arg, "max");
      }
      if (!strcasecmp(a, "shrink") && b && !c &&
          !strncasecmp(b, "desired=", 8) && dp_num(b + 8) > 0) {
        Bytes delta = (Bytes)dp_num(b + 8) * 1048576;
        if (delta < p->size) {
          op = DM_RESIZE;
          snprintf(arg, sizeof arg, "%lluB", p->size - delta);
        }
      }
    }
    if (target < 0 || op < 0)
      puts("Unsupported command or no target. Type help.");
    else if (!enqueue(l, target, op, arg, 1))
      puts(dm_error);
    else
      puts(plan[queued - 1].summary);
  }
}
