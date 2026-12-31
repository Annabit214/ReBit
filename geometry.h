// SPDX-License-Identifier: GPL-2.0-or-later
static int dm_ext(Slice *s) {
  return !strcmp(s->fs, "ext2") || !strcmp(s->fs, "ext3") ||
         !strcmp(s->fs, "ext4");
}
static int dm_geometry(Layout *l, int row, int op, const char *arg, int binary,
                       Bytes *start, Bytes *length) {
  Slice *s = &l->parts[row];
  *start = s->start;
  *length = s->size;
  if (op == DM_CREATE)
    return dm_range(s, l->sector, arg, binary, start, length) ||
           dm_fail("Enter whole units that fit after alignment, or max.");
  if (op != DM_MOVE && op != DM_RESIZE)
    return 1;
  Bytes unit = binary ? 1048576 : 1000000;
  char *tail;
  Bytes value = strtoull(arg, &tail, 10);
  if (!strcmp(tail, "B")) {
    unit = 1;
    tail++;
  }
  int maximum = op == DM_RESIZE && !strcmp(arg, "max");
  if (!maximum && (!isdigit((unsigned char)*arg) || *tail || !value ||
                   value > l->size / unit))
    return dm_fail("Enter a positive whole number within the disk.");
  value = value * unit / l->sector * l->sector;
  if (op == DM_MOVE) {
    if (value < 1048576)
      return dm_fail("Leave at least 1 MiB before the partition.");
    for (int i = 0; i < l->count; i++) {
      Slice *gap = &l->parts[i];
      if (!gap->number && gap->start <= value &&
          value <= gap->start + gap->size &&
          s->size <= gap->start + gap->size - value) {
        *start = value;
        return 1;
      }
    }
    return dm_fail("Select a start in a full, non-overlapping free span.");
  }
  Bytes limit = s->size;
  if (row + 1 < l->count && !s[1].number && s[1].start == s->start + s->size)
    limit += s[1].size;
  *length = maximum ? limit : value;
  if (*length < 16777216 || *length > limit || *length == s->size)
    return dm_fail("Size unchanged, below 16 MiB or beyond free space.");
  return 1;
}
static int dm_copy(int fd, Slice *s, Bytes start) {
  static unsigned char a[262144], b[262144];
  for (int verify_pass = 0; verify_pass < 2; verify_pass++) {
    for (Bytes i = 0; i < s->size;) {
      size_t n = s->size - i > sizeof a ? sizeof a : s->size - i;
      if (pread(fd, a, n, s->start + i) != (ssize_t)n ||
          (verify_pass
               ? pread(fd, b, n, start + i) != (ssize_t)n || memcmp(a, b, n)
               : pwrite(fd, a, n, start + i) != (ssize_t)n))
        return dm_fail("Move copy or verification failed. Table unchanged.");
      i += n;
    }
    if (fsync(fd))
      return dm_fail("Move sync failed. Table unchanged.");
    posix_fadvise(fd, start, s->size, POSIX_FADV_DONTNEED);
  }
  return 1;
}
static int dm_tool(char *const args[], int confirm) {
  int input[2];
  if (pipe(input))
    return 0;
  if (confirm && write(input[1], "y\n", 2) != 2) {
    close(input[1]);
    close(input[0]);
    return 0;
  }
  close(input[1]);
  pid_t child = fork();
  if (!child) {
    int logfd = open((!strcmp(args[0], "/usr/sbin/efibootmgr") ||
                      !strcmp(args[0], "/bin/rebit-usb"))
                         ? "/run/rebit-efi.log"
                         : "/run/rebit-resize.log",
                     O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0600);
    if (logfd < 0 || dup2(input[0], 0) < 0 || dup2(logfd, 1) < 0 ||
        dup2(logfd, 2) < 0)
      _exit(126);
    execv(args[0], args);
    _exit(127);
  }
  close(input[0]);
  int status;
  if (child < 0)
    return 0;
  while (waitpid(child, &status, 0) < 0)
    if (errno != EINTR)
      return 0;
  // fsck status 1 means errors corrected only for these repair modes.
  return status == 0 ||
         (WIFEXITED(status) && WEXITSTATUS(status) == 1 &&
          (!strcmp(args[0], "/sbin/e2fsck") ||
           !strcmp(args[0], "/usr/sbin/fsck.exfat") ||
           !strcmp(args[0], "/sbin/fsck.fat")) &&
          args[1] && (!strcmp(args[1], "-p") || !strcmp(args[1], "-a")));
}
static int dm_resize_fs(Slice *s, Bytes length) {
  int shrinking = length < s->size;
  char size[40];
  if (dm_ext(s)) {
    snprintf(size, sizeof size, "%lluK", length / 4096 * 4);
    return dm_tool((char *[]){"/sbin/e2fsck", "-fp", s->path, NULL}, 0) &&
           dm_tool((char *[]){"/usr/sbin/resize2fs", s->path,
                              shrinking ? size : NULL, NULL},
                   0);
  }
  snprintf(size, sizeof size, "%llu", length);
  char *dry[] = {"/usr/sbin/ntfsresize", "-n", "-s", size, s->path, NULL};
  char *run[] = {"/usr/sbin/ntfsresize", "-s", size, s->path, NULL};
  if (!shrinking) {
    dry[2] = run[1] = s->path;
    dry[3] = run[2] = NULL;
  }
  return dm_tool(dry, 0) && dm_tool(run, 1);
}
static int dm_change_geom(Layout *l, int row, int op, const char *arg,
                          int binary, int fd, PedDisk *d, PedPartition *p,
                          Bytes *new_size) {
  Bytes start, len;
  if (!dm_geometry(l, row, op, arg, binary, &start, &len))
    return 0;
  Slice *s = &l->parts[row];
  PedGeometry *g = ped_geometry_new(d->dev, start / l->sector, len / l->sector);
  PedConstraint *c = g ? ped_constraint_exact(g) : NULL;
  int ok = c && ped_disk_set_partition_geom(d, p, c, g->start, g->end) &&
           p->geom.start == g->start && p->geom.end == g->end && !*dm_error;
  if (c)
    ped_constraint_destroy(c);
  if (g)
    ped_geometry_destroy(g);
  if (!ok)
    return 0;
  if (op == DM_MOVE)
    return dm_copy(fd, s, start);
  *new_size = len;
  return 1;
}
