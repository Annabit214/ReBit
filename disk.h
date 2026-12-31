/* Copyright (C) 2004 Bart 'plors' Hakvoort
 * Copyright (C) 2008, 2009, 2010, 2011, 2012 Curtis Gedak
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

// GPL-2.0-or-later. ReBit, 2026-12-30. C adaptation of GParted 1.7.0
// GParted_Core.cc create_partition, delete_partition and name_partition.
// Shared by the framebuffer desktop and rebit-disk. See UPSTREAM.md.
#include <blkid/blkid.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <parted/parted.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
  DM_CREATE,
  DM_RENAME,
  DM_FORMAT,
  DM_DELETE,
  DM_INIT,
  DM_RESIZE,
  DM_MOVE,
  DM_CHECK,
  DM_REPAIR,
  DM_COUNT
};
static const char *dm_verbs[] = {"New",    "Rename",  "Format",
                                 "Delete", "New GPT", "Resize",
                                 "Move",   "Check",   "Repair"};
typedef unsigned long long Bytes;
typedef struct {
  char path[96], name[144], fs[40], label[144], uuid[80], flags[80];
  Bytes start, size;
  int number;
} Slice;
typedef struct {
  char node[80], model[96], table[32], id[80], lock[112];
  Bytes seq, size, sector;
  int count;
  Slice parts[256];
} Layout;
static char dm_error[256];
static int dm_fail(const char *msg) {
  snprintf(dm_error, sizeof dm_error, "%s", msg);
  return 0;
}
static void dm_size(char out[32], Bytes size, int binary) {
  const char *units[][5] = {{"B", "kB", "MB", "GB", "TB"},
                            {"B", "KiB", "MiB", "GiB", "TiB"}};
  double v = size, base = binary ? 1024 : 1000;
  int u = 0;
  while (v >= base && u < 4) {
    v /= base;
    u++;
  }
  snprintf(out, 32, "%.2f %s", v, units[binary][u]);
}
static PedExceptionOption dm_exception(PedException *ex) {
  // Never auto-repair a damaged table, even during discovery.
  dm_fail(ex->message);
  if (ex->options & PED_EXCEPTION_CANCEL)
    return PED_EXCEPTION_CANCEL;
  if (ex->options & PED_EXCEPTION_NO)
    return PED_EXCEPTION_NO;
  if (ex->options & PED_EXCEPTION_OK)
    return PED_EXCEPTION_OK;
  return PED_EXCEPTION_UNHANDLED;
}
static void dm_field(blkid_probe p, const char *key, char *dst, size_t len) {
  const char *s;
  if (!blkid_probe_lookup_value(p, key, &s, NULL)) {
    snprintf(dst, len, "%s", s);
    for (; *dst; dst++)
      if (iscntrl((unsigned char)*dst))
        *dst = '?';
  }
}
static int dm_probe(const char *node, Slice *s, Layout *disk) {
  blkid_probe p = blkid_new_probe_from_filename(node);
  if (!p)
    return 0;
  blkid_probe_enable_partitions(p, 1);
  int rc = blkid_do_safeprobe(p);
  if (!rc) {
    dm_field(p, "TYPE", s->fs, sizeof s->fs);
    dm_field(p, "LABEL", s->label, sizeof s->label);
    dm_field(p, "UUID", s->uuid, sizeof s->uuid);
    if (disk) {
      dm_field(p, "PTTYPE", disk->table, sizeof disk->table);
      dm_field(p, "PTUUID", disk->id, sizeof disk->id);
    }
  }
  blkid_free_probe(p);
  return rc == 0 || rc == 1;
}
static int dm_whole(const char *node) {
  if (strncmp(node, "/dev/", 5) || strchr(node + 5, '/'))
    return 0;
  const char *base = node + 5;
  char path[144];
  snprintf(path, sizeof path, "/sys/block/%s/size", base);
  return strlen(node) < 80 && !access(path, R_OK) &&
         (!strncmp(base, "sd", 2) || !strncmp(base, "vd", 2) ||
          !strncmp(base, "nvme", 4) || !strncmp(base, "mmcblk", 6) ||
          !strncmp(base, "hd", 2) || !strncmp(base, "xvd", 3)) &&
         !strstr(base, "boot") && !strstr(base, "rpmb");
}
static Bytes dm_sys(const char *path, const char *key) {
  char file[180];
  snprintf(file, sizeof file, "/sys/class/block/%s/%s", path + 5, key);
  FILE *f = fopen(file, "r");
  Bytes val = ~0ULL;
  if (f) {
    if (fscanf(f, "%llu", &val) != 1)
      val = ~0ULL;
    fclose(f);
  }
  return val;
}
static int dm_kernel_matches(Slice *s) {
  return dm_sys(s->path, "start") == s->start / 512 &&
         dm_sys(s->path, "size") == s->size / 512 &&
         dm_sys(s->path, "partition") == (Bytes)s->number;
}
static void dm_lock(Layout *l, const char *msg) {
  if (!*l->lock)
    snprintf(l->lock, sizeof l->lock, "%s", msg);
}
static int dm_scan(Layout *l, const char *node) {
  memset(l, 0, sizeof *l);
  dm_error[0] = 0;
  if (!dm_whole(node))
    return dm_fail("Select a whole physical disk.");
  strcpy(l->node, node);
  int fd = open(node, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  int ro = 1, ss = 0;
  if (fd < 0 || ioctl(fd, BLKGETDISKSEQ, &l->seq) ||
      ioctl(fd, BLKGETSIZE64, &l->size) || ioctl(fd, BLKSSZGET, &ss) ||
      ss < 512 || !l->size) {
    if (fd >= 0)
      close(fd);
    return dm_fail("Drive unavailable. Refresh.");
  }
  l->sector = ss;
  if (ioctl(fd, BLKROGET, &ro) || ro)
    dm_lock(l, "Read-only device");
  close(fd);
  Slice *whole = &l->parts[0];
  strcpy(whole->path, node);
  whole->size = l->size;
  l->count = 1;
  if (!dm_probe(node, whole, l))
    dm_lock(l, "Ambiguous or unreadable disk");
  if (*whole->fs || !strcmp(whole->label, "REBIT")) {
    dm_lock(l, "Protected media or whole-disk filesystem");
    return 1;
  }
  if (!*l->table) {
    strcpy(l->table, "none");
    strcpy(whole->fs, "No table");
    return 1;
  }
  if (strcmp(l->table, "gpt") && strcmp(l->table, "dos")) {
    dm_lock(l, "Unsupported partition table");
    return 1;
  }
  ped_exception_set_handler(dm_exception);
  PedDevice *dev = ped_device_get(node);
  PedDisk *disk = dev ? ped_disk_new(dev) : NULL;
  if (!disk ||
      strcmp(disk->type->name, !strcmp(l->table, "dos") ? "msdos" : "gpt")) {
    dm_lock(l, "Inconsistent table. Inspect with parted.");
  } else {
    snprintf(l->model, sizeof l->model, "%s", dev->model ? dev->model : "");
    memset(whole, 0, sizeof *whole);
    l->count = 0;
    if (ped_disk_extended_partition(disk))
      dm_lock(l, "Extended MBR layouts are view only");
    for (PedPartition *p = NULL; (p = ped_disk_next_partition(disk, p));) {
      if (p->type & (PED_PARTITION_METADATA | PED_PARTITION_EXTENDED))
        continue;
      if (l->count == 256) {
        dm_lock(l, "Too many partitions");
        break;
      }
      // Ignore gaps too small for a new aligned partition, as in GParted.
      if ((p->type & PED_PARTITION_FREESPACE) &&
          p->geom.length * l->sector < 1048576)
        continue;
      Slice *s = &l->parts[l->count++];
      s->start = p->geom.start * l->sector;
      s->size = p->geom.length * l->sector;
      if (p->type & PED_PARTITION_FREESPACE) {
        strcpy(s->path, "Unallocated");
        continue;
      }
      s->number = p->num;
      char *path = ped_partition_get_path(p);
      if (!path || strlen(path) >= sizeof s->path) {
        free(path);
        dm_lock(l, "Unknown partition node");
        continue;
      }
      strcpy(s->path, path);
      free(path);
      if (!dm_kernel_matches(s) || !dm_probe(s->path, s, NULL))
        dm_lock(l, "Partition scan incomplete. Refresh.");
      if (!strcmp(s->fs, "vfat") && p->fs_type &&
          (!strcmp(p->fs_type->name, "fat32") ||
           !strcmp(p->fs_type->name, "fat16")))
        strcpy(s->fs, p->fs_type->name);
      if (!strcmp(s->fs, "iso9660") || !strcmp(s->label, "REBIT"))
        dm_lock(l, "Protected live media");
      if (!strcmp(l->table, "gpt")) {
        const char *name = ped_partition_get_name(p);
        if (name) {
          snprintf(s->name, sizeof s->name, "%s", name);
          for (char *c = s->name; *c; c++)
            if (iscntrl((unsigned char)*c))
              *c = '?';
        }
      }
      for (PedPartitionFlag f = ped_partition_flag_next(0); f;
           f = ped_partition_flag_next(f))
        if (ped_partition_get_flag(p, f)) {
          size_t n = strlen(s->flags);
          snprintf(s->flags + n, sizeof s->flags - n, "%s%s", n ? "," : "",
                   ped_partition_flag_get_name(f));
        }
    }
  }
  if (disk)
    ped_disk_destroy(disk);
  if (dev)
    ped_device_destroy(dev);
  if (*dm_error)
    dm_lock(l, "Parted reported a warning. Inspect before writing.");
  return 1;
}
static int dm_in_use(const Layout *l) {
  // Files uses read-only loop devices. These can evade mount checks on
  // /dev/sdX.
  DIR *d = opendir("/sys/block");
  if (!d)
    return 1;
  struct dirent *e;
  int busy = 0;
  while ((e = readdir(d))) {
    if (strncmp(e->d_name, "loop", 4))
      continue;
    char path[340], back[512];
    snprintf(path, sizeof path, "/sys/block/%s/loop/backing_file", e->d_name);
    FILE *f = fopen(path, "r");
    if (!f)
      continue;
    if (fgets(back, sizeof back, f)) {
      back[strcspn(back, "\n")] = 0;
      if (!strcmp(back, l->node))
        busy = 1;
      for (int i = 0; i < l->count; i++)
        if (!strcmp(back, l->parts[i].path))
          busy = 1;
    }
    fclose(f);
  }
  closedir(d);
  return busy;
}
static int dm_range(Slice *s, Bytes sector, const char *arg, int binary,
                    Bytes *begin, Bytes *len) {
  const Bytes align = 1048576;
  *begin = (s->start + align - 1) / align * align;
  Bytes end = s->start + s->size;
  if (*begin >= end)
    return 0;
  if (!strcmp(arg, "max"))
    *len = end - *begin;
  else {
    Bytes unit = binary ? align : 1000000;
    char *tail;
    Bytes amount = strtoull(arg, &tail, 10);
    if (!isdigit((unsigned char)*arg) || *tail || !amount ||
        amount > (end - *begin) / unit)
      return 0;
    *len = amount * unit / sector * sector;
  }
  return *len >= 1000000;
}
#include "geometry.h"
static int dm_allowed(Layout *l, int row, int op) {
  if (*l->lock || !l->size)
    return 0;
  if (!strcmp(l->table, "none"))
    return op == DM_INIT;
  if (row < 0 || row >= l->count)
    return 0;
  Slice *s = &l->parts[row];
  if (!s->number)
    return op == DM_CREATE;
  if (op == DM_RENAME)
    return !strcmp(l->table, "gpt");
  if (op == DM_CHECK || op == DM_REPAIR)
    return dm_ext(s) || !strcmp(s->fs, "ntfs") || !strcmp(s->fs, "exfat") ||
           !strcmp(s->fs, "vfat") || !strcmp(s->fs, "fat16") ||
           !strcmp(s->fs, "fat32");
  if (op == DM_RESIZE || op == DM_MOVE)
    return dm_ext(s) || !strcmp(s->fs, "ntfs");
  return op == DM_FORMAT || op == DM_DELETE;
}
static int dm_valid(Layout *l, int row, int op, const char *arg, int binary) {
  if (!dm_allowed(l, row, op))
    return dm_fail("Action unavailable on this selection.");
  Slice *s = &l->parts[row];
  Bytes start, length;
  if (!dm_geometry(l, row, op, arg, binary, &start, &length))
    return 0;
  if (op == DM_RENAME &&
      (!*arg || strlen(arg) > 36 ||
       strspn(arg, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456"
                   "789 ._+-") != strlen(arg)))
    return dm_fail("Use 1-36 letters, numbers, spaces or . _ + -");
  if (op == DM_FORMAT) {
    if (strcmp(arg, "ext4") && strcmp(arg, "fat32") && strcmp(arg, "exfat") &&
        strcmp(arg, "ntfs"))
      return dm_fail("Choose ext4, fat32, exfat or ntfs.");
    if (s->size < 16777216 ||
        (!strcmp(arg, "fat32") && s->size < l->sector * 131072))
      return dm_fail("Partition too small for this format.");
  }
  return 1;
}
static int dm_format(Slice *s, const char *arg) {
  pid_t pid = fork();
  if (pid < 0)
    return dm_fail("Cannot start formatter.");
  if (!pid) {
    int out = open("/run/rebit-format.log",
                   O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (out < 0)
      _exit(126);
    dup2(out, 1);
    dup2(out, 2);
    int in = open("/dev/null", O_RDONLY);
    dup2(in, 0);
    if (!strcmp(arg, "ext4"))
      execl("/sbin/mkfs.ext4", "mkfs.ext4", "-F", "-E", "nodiscard", s->path,
            NULL);
    else if (!strcmp(arg, "ntfs"))
      execl("/usr/sbin/mkntfs", "mkntfs", "-Q", s->path, NULL);
    else if (!strcmp(arg, "fat32"))
      execl("/sbin/mkfs.fat", "mkfs.fat", "-F", "32", s->path, NULL);
    else
      execl("/usr/sbin/mkfs.exfat", "mkfs.exfat", s->path, NULL);
    _exit(127);
  }
  int status;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      return dm_fail("Cannot verify formatter.");
  if (status)
    return dm_fail("Format failed. See /run/rebit-format.log");
  sync();
  Slice check = {0};
  if (!dm_probe(s->path, &check, NULL) ||
      strcmp(check.fs, !strcmp(arg, "fat32") ? "vfat" : arg))
    return dm_fail(
        "Format finished but signature unclear. Inspect before use.");
  return 1;
}
static int dm_edges_clear(int fd, Bytes size) {
  // Only offer initialisation on media without known signatures or table data.
  if (size < 4194304)
    return 0;
  unsigned char block[4096];
  for (Bytes i = 0; i < 2097152; i += sizeof block) {
    Bytes at = i < 1048576 ? i : size - 2097152 + i;
    if (pread(fd, block, sizeof block, at) != sizeof block)
      return 0;
    for (size_t j = 0; j < sizeof block; j++)
      if (block[j])
        return 0;
  }
  return 1;
}
static int dm_commit(Layout *l, int row, int op, const char *arg, int binary,
                     int *claim, int prepared) {
  int fd = *claim;
  Slice *s = &l->parts[row];
  if (op == DM_INIT && !dm_edges_clear(fd, l->size))
    return dm_fail("Disk edges contain data or could not be read.");
  ped_exception_set_handler(dm_exception);
  PedDevice *dev = ped_device_get(l->node);
  if (!dev)
    return dm_fail("Cannot access device.");
  PedDisk *d = op == DM_INIT ? ped_disk_new_fresh(dev, ped_disk_type_get("gpt"))
                             : ped_disk_new(dev);
  int ok = 0;
  Bytes new_size = 0;
  if (d && !*dm_error) {
    if (op == DM_INIT)
      ok = 1;
    else if (op == DM_CREATE) {
      Bytes begin, len;
      if (dm_range(s, l->sector, arg, binary, &begin, &len)) {
        PedSector start = begin / l->sector, count = len / l->sector;
        PedPartition *p = ped_partition_new(d, PED_PARTITION_NORMAL,
                                            ped_file_system_type_get("ext2"),
                                            start, start + count - 1);
        if (p) {
          PedGeometry *geom = ped_geometry_new(dev, start, count);
          PedConstraint *constraint = geom ? ped_constraint_exact(geom) : NULL;
          if (geom)
            ped_geometry_destroy(geom);
          if (constraint) {
            ok = ped_disk_add_partition(d, p, constraint);
            ped_constraint_destroy(constraint);
          }
          if (!ok)
            ped_partition_destroy(p);
        }
      }
    } else {
      PedPartition *p =
          ped_disk_get_partition_by_sector(d, s->start / l->sector);
      if (p && p->num == s->number && p->geom.start * l->sector == s->start &&
          p->geom.length * l->sector == s->size) {
        if (op == DM_DELETE)
          ok = ped_disk_delete_partition(d, p);
        else if (op == DM_RENAME)
          ok = ped_partition_set_name(p, arg);
        else if (op == DM_RESIZE || op == DM_MOVE)
          ok = dm_change_geom(l, row, op, arg, binary, fd, d, p, &new_size);
      }
    }
    if (!prepared && ok && !*dm_error && new_size) {
      // Filesystem utilities need their own exclusive access. Discard the
      // trial geometry and re-check the layout before changing the partition.
      ped_disk_destroy(d);
      ped_device_destroy(dev);
      close(fd);
      *claim = -1;
      if (new_size > s->size) {
        int safe =
            dm_ext(s)
                ? dm_tool((char *[]){"/sbin/e2fsck", "-fn", s->path, NULL}, 0)
                : dm_tool(
                      (char *[]){"/usr/sbin/ntfsresize", "-n", s->path, NULL},
                      0);
        if (!safe)
          return dm_fail(
              "Check failed before growth. See /run/rebit-resize.log");
      } else if (!dm_resize_fs(s, new_size))
        return dm_fail("Shrink stopped. Check /run/rebit-resize.log");
      static Layout check;
      fd = *claim = open(l->node, O_RDWR | O_EXCL | O_CLOEXEC | O_NOFOLLOW);
      if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) || dm_in_use(l) ||
          !dm_scan(&check, l->node) || memcmp(l, &check, sizeof check))
        return dm_fail("Disk changed or busy. Table unchanged. Inspect FS.");
      return dm_commit(l, row, op, arg, binary, claim, 1);
    }
    if (ok && !*dm_error) {
      ok = ped_disk_commit_to_dev(d);
      if (!ok)
        dm_fail("Table write failed. Check disk before continuing.");
      else if (fsync(fd) || ioctl(fd, BLKRRPART))
        ok = dm_fail("Table written. Reboot to refresh kernel partitions.");
    } else
      ok = 0;
  }
  if (d)
    ped_disk_destroy(d);
  ped_device_destroy(dev);
  if (ok && new_size > s->size) {
    close(fd);
    *claim = -1;
    Slice after = *s;
    after.size = new_size;
    if (dm_sys(l->node, "diskseq") != l->seq || !dm_kernel_matches(&after) ||
        !dm_resize_fs(s, new_size))
      return dm_fail(
          "Partition grown. FS growth failed. See /run/rebit-resize.log");
  }
  if (!ok && !*dm_error)
    dm_fail("Parted rejected the change.");
  return ok;
}
static int dm_apply(Layout *l, int row, int op, const char *arg, int binary) {
  if (!dm_valid(l, row, op, arg, binary))
    return 0;
  int fd = open(l->node, (op == DM_CHECK ? O_RDONLY : O_RDWR) | O_EXCL |
                             O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return dm_fail("Busy or protected. Unmount every partition first.");
  static Layout fresh;
  int ok = 0;
  if (flock(fd, LOCK_EX | LOCK_NB) || dm_in_use(l))
    dm_fail("Disk in use. Close Files and unmount volumes.");
  else if (!dm_scan(&fresh, l->node) || memcmp(&fresh, l, sizeof fresh))
    dm_fail("Disk changed. Refresh and review the layout.");
  else if (op == DM_FORMAT || op == DM_CHECK || op == DM_REPAIR) {
    // mkfs takes its own exclusive partition claim. Release the parent claim.
    close(fd);
    Slice *s = &l->parts[row];
    unsigned long long seq = 0;
    int target = open(s->path, (op == DM_CHECK ? O_RDONLY : O_RDWR) | O_EXCL |
                                   O_NOFOLLOW | O_CLOEXEC);
    if (target < 0)
      return dm_fail("Partition in use or read only.");
    int same = !ioctl(target, BLKGETDISKSEQ, &seq) && seq == l->seq &&
               dm_kernel_matches(s);
    close(target);
    if (!same)
      return dm_fail("Partition changed. Refresh.");
    if (op == DM_FORMAT)
      return dm_format(s, arg);
    int repair = op == DM_REPAIR;
    const char *tool = dm_ext(s)                 ? "/sbin/e2fsck"
                       : !strcmp(s->fs, "ntfs")  ? "/usr/bin/ntfsfix"
                       : !strcmp(s->fs, "exfat") ? "/usr/sbin/fsck.exfat"
                                                 : "/sbin/fsck.fat";
    char *flag = !repair                   ? "-n"
                 : dm_ext(s)               ? "-p"
                 : !strcmp(s->fs, "ntfs")  ? NULL
                 : !strcmp(s->fs, "exfat") ? "-p"
                                           : "-a";
    char *args[] = {(char *)tool, flag, s->path, NULL};
    if (!flag) {
      args[1] = s->path;
      args[2] = NULL;
    }
    return dm_tool(args, 0) ||
           dm_fail("Check needed. Inspect /run/rebit-resize.log");
  } else
    ok = dm_commit(l, row, op, arg, binary, &fd, 0);
  if (fd >= 0)
    close(fd);
  return ok;
}

#include "queue.h"
