// Volumes stay mounted while browsing. Write access is opt-in per volume.
#include <blkid/blkid.h>
#include <dirent.h>
#include <limits.h>
#include <linux/fs.h>
#include <linux/loop.h>
#include <linux/msdos_fs.h>
#include <linux/openat2.h>
#include <locale.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <wchar.h>

enum {
  BACK = 32,
  FORWARD,
  UP,
  REFRESH,
  SHOW,
  HOME,
  ACCESS,
  MENU,
  CONFIRM,
  DISMISS,
  EDIT_SAVE,
  EDIT_BACK,
  EDIT_NEW,
  EDIT_AS,
  EDIT_PLACE,
  PICK_HERE,
  PICK_CANCEL,
  SAVE_NAME,
  RESET_DOC,
  SIDE = 100,
  ROW = 1000
};
struct volume {
  char node[80], type[40], label[128];
  unsigned long long size, seq;
  char dir[32];
  int rw, boot;
};
static struct volume volumes[512];
static int nvol, side_top, selected, top, show_hidden = 1;
struct entry {
  char *name;
  off_t size;
  time_t modified;
  int folder, link, secret;
};
static struct entry *items;
static int count;
static char note[512];
static void reset_clip(void);
static void open_editor(const char *name);
static void do_command(int id);
static void file_overlay(void);
static void fit(int, int, int, const char *, unsigned, int);
static int prompt, menu, picking;
enum { PICK_DOC = 1, PICK_TERM, PICK_REPORT, PICK_COMPARE };
static void compare_report(const char *);
static void finish_export(int saved);
static char *export_data;
static size_t export_length;
static const char *export_name;
static void clear_export(void) {
  free(export_data);
  export_data = NULL;
  export_length = 0;
  picking = 0;
}
enum {
  OPEN_ITEM = 60,
  COPY_ITEM,
  CUT_ITEM,
  PASTE_ITEM,
  RENAME_ITEM,
  DELETE_ITEM,
  NEW_FOLDER,
  NEW_TEXT,
  PROPS,
  DISCARD_EDIT
};
static char clipname[NAME_MAX + 1];
static int cutting;
struct location {
  int drive;
  char path[PATH_MAX];
};
static struct location visits[32] = {{.drive = -1}};
static int pos, end;
#define here visits[pos]
static int sidebar(void) { return ww < 600 ? 130 : 185; }
static int visible(void) { return (wh - 150) / 29; }
static int side_rows(void) { return (wh - 155) / 37; }
static int total(void) { return here.drive < 0 ? nvol : count; }
static int writable(void) { return here.drive > 0 && volumes[here.drive].rw; }
static int unmount_volume(struct volume *v) {
  if (!*v->dir)
    return 1;
  if (umount(v->dir) < 0) {
    snprintf(note, sizeof note, "Cannot unmount %s: %s", v->node,
             strerror(errno));
    return 0;
  }
  rmdir(v->dir);
  v->dir[0] = 0;
  v->rw = 0;
  return 1;
}
static int release_volume(void) {
  for (int i = 1; i < nvol; i++)
    if (!unmount_volume(&volumes[i]))
      return 0;
  return 1;
}
static void identify(struct volume *v) {
  int root = open(v->dir, O_DIRECTORY | O_PATH | O_CLOEXEC);
  if (root < 0)
    return;
  struct open_how how = {.flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC,
                         .resolve = RESOLVE_IN_ROOT | RESOLVE_NO_MAGICLINKS |
                                    RESOLVE_NO_XDEV};
  const char *paths[] = {"etc/os-release",
                         "usr/lib/os-release",
                         "@/etc/os-release",
                         "@/usr/lib/os-release",
                         "Windows/System32/config/SYSTEM",
                         "EFI/BOOT"};
  for (int i = 0; i < 6; i++) {
    int fd = syscall(SYS_openat2, root, paths[i], &how, sizeof how);
    if (fd < 0)
      continue;
    if (i >= 4) {
      if (!v->boot)
        snprintf(v->label, sizeof v->label, "%s",
                 i == 4 ? "Windows" : "EFI system volume");
      close(fd);
      break;
    }
    char buf[4096];
    int n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0)
      continue;
    buf[n] = 0;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
      if (strncmp(line, "PRETTY_NAME=", 12))
        continue;
      line += 12;
      line += strspn(line, "\"'");
      line[strcspn(line, "\"'\r")] = 0;
      if (*line)
        snprintf(v->label, sizeof v->label, "%.127s", line);
      break;
    }
    break;
  }
  close(root);
}
static int mount_volume(int index, int rw) {
  struct volume *v = &volumes[index];
  if (*v->dir && rw == v->rw)
    return 1;
  const char *fs = v->type, *opts = NULL;
  if (!strcmp(fs, "ntfs"))
    fs = "ntfs3";
  else if (!strcmp(fs, "ext4") || !strcmp(fs, "ext3") || !strcmp(fs, "ext2")) {
    fs = "ext4";
    if (!rw)
      opts = "noload";
  } else if (!strcmp(fs, "btrfs")) {
    if (!rw)
      opts = "nologreplay";
  } else if (strcmp(fs, "vfat") && strcmp(fs, "exfat") &&
             strcmp(fs, "iso9660")) {
    snprintf(note, sizeof note,
             "%s  |  %s  |  Unsupported or unformatted. Choose a filesystem.",
             v->node, fs);
    return 0;
  }
  if (rw && v->boot) {
    strcpy(note, "Boot media is protected.");
    return 0;
  }
  if (rw && !strcmp(fs, "ntfs3")) {
    int root = open(v->dir, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    int file = openat(root, "hiberfil.sys", O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    unsigned signature = 0;
    int unsafe = file < 0 ? errno != ENOENT
                          : read(file, &signature, 4) != 4 || signature;
    if (file >= 0)
      close(file);
    if (root >= 0)
      close(root);
    if (unsafe) {
      strcpy(note, "Possible hibernation. Shut Windows down fully first.");
      return 0;
    }
  }
  int src = open(v->node, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  unsigned long long seq = 0;
  if (src < 0 || ioctl(src, BLKGETDISKSEQ, &seq) || seq != v->seq) {
    if (src >= 0)
      close(src);
    strcpy(note, "Device changed. Refresh This PC.");
    return 0;
  }
  if (!unmount_volume(v)) {
    close(src);
    return 0;
  }
  char next[] = "/run/rebit.XXXXXX";
  int ok = mkdtemp(next) != NULL;
  int loop = -1;
  char path[96];
  snprintf(path, sizeof path, "/proc/self/fd/%d", src);
  if (ok && !rw && strcmp(fs, "btrfs") && strcmp(fs, "iso9660")) {
    int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    int id = ioctl(ctl, LOOP_CTL_GET_FREE);
    if (ctl >= 0)
      close(ctl);
    snprintf(path, sizeof path, "/dev/loop%d", id);
    loop = open(path, O_RDONLY | O_CLOEXEC);
    struct loop_config config = {
        .fd = src, .info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR};
    ok = loop >= 0 && !ioctl(loop, LOOP_CONFIGURE, &config);
  }
  if (ok)
    ok = !mount(path, next, fs,
                (rw ? 0 : MS_RDONLY) | MS_NOSUID | MS_NODEV | MS_NOEXEC, opts);
  int err = errno;
  if (loop >= 0)
    close(loop);
  close(src);
  if (!ok) {
    rmdir(next);
    snprintf(note, sizeof note, "Cannot mount %s %s: %s", v->node,
             rw ? "for writing" : "read-only", strerror(err));
    return 0;
  }
  strcpy(v->dir, next);
  v->rw = rw;
  identify(v);
  return 1;
}
static int attach(int index) {
  return index <= 0 || *volumes[index].dir || mount_volume(index, 0);
}
static void clear_entries(void) {
  for (int i = 0; i < count; i++)
    free(items[i].name);
  free(items);
  items = NULL;
  count = 0;
}
static int close_browser(void) {
  reset_clip();
  if (!release_volume())
    return 0;
  clear_entries();

  pos = end = side_top = top = selected = nvol = 0;
  here = (struct location){.drive = -1};
  return 1;
}
static void scan(void) {
  if (!close_browser())
    return;
  note[0] = 0;
  volumes[0] = (struct volume){
      .node = "ReBit", .type = "RAM", .label = "Live system", .boot = 1};
  nvol = 1;
  FILE *fp = fopen("/proc/partitions", "r");
  if (!fp)
    return;
  char line[256], dev[64];
  unsigned long long blocks;
  while (nvol < 512 && fgets(line, sizeof line, fp)) {
    if (sscanf(line, "%*u %*u %llu %63s", &blocks, dev) != 2 ||
        !strncmp(dev, "ram", 3) || !strncmp(dev, "loop", 4) || strchr(dev, '/'))
      continue;
    struct volume v = {0};
    char sys[128], real[PATH_MAX];
    snprintf(sys, sizeof sys, "/sys/class/block/%s", dev);
    if (realpath(sys, real)) {
      char *last = strrchr(real, '/');
      if (last)
        *last = 0;
      last = strrchr(real, '/');
      int skip = 0;
      for (int j = 1; j < nvol; j++)
        if (volumes[j].boot && last && !strcmp(last + 1, volumes[j].node + 5))
          skip = 1;
      if (skip)
        continue;
    }
    snprintf(v.node, sizeof v.node, "/dev/%s", dev);
    v.size = blocks * 1024;
    blkid_probe p = blkid_new_probe_from_filename(v.node);
    if (p) {
      const char *s;
      blkid_probe_enable_partitions(p, 1);
      blkid_probe_set_partitions_flags(p, BLKID_PARTS_ENTRY_DETAILS);
      if (blkid_do_safeprobe(p) == 0) {
        if (!blkid_probe_lookup_value(p, "TYPE", &s, NULL))
          snprintf(v.type, sizeof v.type, "%s", s);
        else if (!blkid_probe_lookup_value(p, "PTTYPE", &s, NULL))
          snprintf(v.type, sizeof v.type, "%s disk", s);
        if (!blkid_probe_lookup_value(p, "LABEL", &s, NULL) ||
            !blkid_probe_lookup_value(p, "PART_ENTRY_NAME", &s, NULL))
          snprintf(v.label, sizeof v.label, "%s", s);
      }
      blkid_free_probe(p);
    }
    if (!*v.type)
      strcpy(v.type, "Unknown");
    int fd = open(v.node, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
      ioctl(fd, BLKGETDISKSEQ, &v.seq);
      close(fd);
    }
    if (!strcmp(v.type, "iso9660")) {
      v.boot = 1;
      if (!strcmp(v.label, "REBIT"))
        strcpy(v.label, "ReBit boot media");
    }

    if (!*v.label)
      snprintf(v.label, sizeof v.label, "%s volume", v.type);
    volumes[nvol++] = v;
  }
  fclose(fp);
}
static int compare_entry(const void *a, const void *b) {
  const struct entry *l = a, *r = b;
  if (l->folder != r->folder)
    return r->folder - l->folder;
  return strcasecmp(l->name, r->name);
}
static int location_fd(struct location loc) {
  if (loc.drive < 0) {
    errno = ENOENT;
    return -1;
  }
  int root = open(loc.drive ? volumes[loc.drive].dir : "/",
                  O_PATH | O_DIRECTORY | O_CLOEXEC);
  if (root < 0)
    return -1;
  struct open_how how = {.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC,
                         .resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS |
                                    (loc.drive ? RESOLVE_NO_XDEV : 0)};
  int fd =
      syscall(SYS_openat2, root, *loc.path ? loc.path : ".", &how, sizeof how);
  close(root);
  return fd;
}
static int folder_fd(void) { return location_fd(here); }
static int is_hidden(int dir, const char *name, mode_t mode) {
  if (name[0] == '.')
    return 1;
  if (!here.drive || (!S_ISDIR(mode) && !S_ISREG(mode)))
    return 0;
  const char *type = volumes[here.drive].type;
  if (strcmp(type, "ntfs") && strcmp(type, "vfat") && strcmp(type, "exfat"))
    return 0;
  int f = openat(dir, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  if (f < 0)
    return 0;
  uint32_t flags = 0;
  if (!strcmp(type, "ntfs"))
    fgetxattr(f, "system.ntfs_attrib", &flags, sizeof flags);
  else
    ioctl(f, FAT_IOCTL_GET_ATTRIBUTES, &flags);
  close(f);
  return (flags & 2) != 0;
}
static void read_dir(void) {

  clear_entries();
  selected = top = 0;
  note[0] = 0;
  if (here.drive < 0)
    return;
  int fd = folder_fd();
  DIR *d = fd < 0 ? NULL : fdopendir(fd);
  if (!d) {
    snprintf(note, sizeof note, "Cannot read folder (%s)", strerror(errno));
    if (fd >= 0)
      close(fd);
    return;
  }
  struct dirent *de;
  int cap = 0;
  while ((de = readdir(d))) {
    char *name = de->d_name;
    if (!strcmp(name, ".") || !strcmp(name, ".."))
      continue;
    struct stat st;
    if (fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW))
      continue;
    int secret = is_hidden(fd, name, st.st_mode);
    if (secret && !show_hidden)
      continue;
    if (count == cap) {
      int next = cap ? cap * 2 : 64;
      struct entry *tmp =
          cap >= 65536 ? NULL : realloc(items, next * sizeof(*items));
      if (!tmp) {
        strcpy(note, "Partial list   /   Directory exceeds memory limit");
        break;
      }
      items = tmp;
      cap = next;
    }
    char *copy = strdup(name);
    if (!copy) {
      strcpy(note, "Partial list   /   Low memory");
      break;
    }
    items[count++] = (struct entry){copy,
                                    st.st_size,
                                    st.st_mtime,
                                    S_ISDIR(st.st_mode),
                                    S_ISLNK(st.st_mode),
                                    secret};
  }
  closedir(d);
  if (count > 1)
    qsort(items, count, sizeof(*items), compare_entry);
}
static void navigate(struct location loc, int target) {
  if (!attach(loc.drive))
    return;
  if (target < 0) {
    if (pos == 31) {
      memmove(visits, visits + 1, 31 * sizeof(*visits));
      pos--;
    }
    end = ++pos;
    here = loc;
  } else
    pos = target;
  read_dir();
}
static void move_selection(int i) {
  selected = clamp(i, 0, total() ? total() - 1 : 0);
  top = clamp(top, selected - visible() + 1, selected);
  if (top < 0)
    top = 0;
  note[0] = 0;
}
static void open_item(int i) {
  if (i < 0 || i >= total())
    return;
  move_selection(i);
  if (here.drive < 0) {
    navigate((struct location){.drive = i}, -1);
    return;
  }
  struct entry *e = &items[i];
  if (!e->folder) {
    if (picking == PICK_COMPARE)
      compare_report(e->name);
    else if (picking)
      strcpy(note, "Choose a folder, then Save here.");
    else
      open_editor(e->name);
    return;
  }
  struct location loc = {.drive = here.drive};
  if (snprintf(loc.path, sizeof loc.path, "%s%s%s", here.path,
               *here.path ? "/" : "", e->name) >= (int)sizeof loc.path) {
    strcpy(note, "Path too long");
    return;
  }
  navigate(loc, -1);
}
static void file_action(int id) {
  if (id >= ACCESS && id < SIDE) {
    do_command(id);
    return;
  }
  if (id >= ROW)
    open_item(top + id - ROW);
  else if (id >= SIDE)
    navigate((struct location){.drive = side_top + id - SIDE}, -1);
  else if (id == HOME)
    navigate((struct location){.drive = -1}, -1);
  else if (id == BACK && pos)
    navigate(visits[pos - 1], pos - 1);
  else if (id == FORWARD && pos < end)
    navigate(visits[pos + 1], pos + 1);
  else if (id == UP && here.drive >= 0) {
    struct location loc = here;
    char *p = strrchr(loc.path, '/');
    if (p)
      *p = 0;
    else if (*loc.path)
      loc.path[0] = 0;
    else
      loc.drive = -1;
    navigate(loc, -1);
  } else if (id == REFRESH) {
    if (here.drive < 0)
      scan();
    else
      read_dir();
  } else if (id == SHOW) {
    show_hidden = !show_hidden;
    read_dir();
  }
}
static int file_hit(void) {
  int x = mx - wx, y = my - wy, s = sidebar();
  if (picking && y >= wh - 34) {
    if (x >= ww - 121)
      return picking == PICK_COMPARE ? OPEN_ITEM : PICK_HERE;
    if (x >= ww - 209)
      return PICK_CANCEL;
    return -1;
  }
  if (y < 85) {
    if (x >= 10 && x < 138)
      return BACK + (x - 10) / 32;
    if (x >= ww - 220 && x < ww - 112 && here.drive > 0)
      return ACCESS;
    if (x >= ww - 112)
      return SHOW;
  } else if (x < s) {
    if (y < 121)
      return HOME;
    int i = (y - 121) / 37;
    if (i < side_rows() && i + side_top < nvol)
      return SIDE + i;
  } else if (y >= 116) {
    int i = (y - 116) / 29;
    if (i < visible() && i + top < total())
      return ROW + i;
  }
  return -1;
}
static void file_scroll(int delta) {
  if (mx < wx + sidebar())
    side_top =
        clamp(side_top + delta, 0, nvol > side_rows() ? nvol - side_rows() : 0);
  else
    top = clamp(top + delta, 0, total() > visible() ? total() - visible() : 0);
}
static int matches(const char *buf, int n, const char *seq) {
  return n == (int)strlen(seq) && !memcmp(buf, seq, n);
}
static void file_key(char *buf, int n) {
  if (picking >= PICK_TERM && n == 1 && buf[0] == 27) {
    finish_export(0);
    return;
  }
  if (matches(buf, n, "\033[3~")) {
    do_command(DELETE_ITEM);
    return;
  }
  if (matches(buf, n, "\033[[B") || matches(buf, n, "\033[12~")) {
    do_command(RENAME_ITEM);
    return;
  }
  if (n == 1) {
    int cmd = *buf == 3    ? COPY_ITEM
              : *buf == 24 ? CUT_ITEM
              : *buf == 22 ? PASTE_ITEM
              : *buf == 14 ? NEW_FOLDER
              : *buf == 23 ? ACCESS
                           : 0;
    if (cmd) {
      do_command(cmd);
      return;
    }
  }
  if (matches(buf, n, "\033[A"))
    move_selection(selected - 1);
  else if (matches(buf, n, "\033[B"))
    move_selection(selected + 1);
  else if (matches(buf, n, "\033[5~"))
    move_selection(selected - visible());
  else if (matches(buf, n, "\033[6~"))
    move_selection(selected + visible());
  else if (matches(buf, n, "\033[D"))
    file_action(BACK);
  else if (matches(buf, n, "\033[C"))
    file_action(FORWARD);
  else if (n == 1)
    switch (*buf) {
    case 13:
      open_item(selected);
      break;
    case 127:
      file_action(UP);
      break;
    case 8:
      file_action(SHOW);
      break;
    case 18:
      file_action(REFRESH);
      break;
    case 27:
      file_action(HOME);
      break;
    }
}
// Clip by rendered width and decode UTF-8 without interpreting filenames as
// markup.
static void fit(int x, int y, int w, const char *p, unsigned color, int size) {
  face = ui;
  FT_Set_Pixel_Sizes(ui, 0, size);
  int edge = x + w;
  mbstate_t state = {0};
  while (*p) {
    wchar_t c;
    size_t len = mbrtowc(&c, p, MB_CUR_MAX, &state);
    if (len > (size_t)MB_CUR_MAX) {
      len = 1;
      c = '?';
      memset(&state, 0, sizeof state);
    }
    p += len;
    if (c < 32)
      c = '?';
    if (FT_Load_Char(ui, c, FT_LOAD_DEFAULT))
      continue;
    int advance = ui->glyph->advance.x >> 6;
    if (x + advance > edge - (*p ? 15 : 0)) {
      glyph(x, y, 0x2026, color, 0);
      break;
    }
    glyph(x, y, c, color, 0);
    x += advance;
  }
  face = mono;
}
// Keep the insertion point visible for long filenames and UTF-8 input.
static void input_text(int x, int y, int w, const char *value) {
  FT_Set_Pixel_Sizes(ui, 0, 15);
  const char *p = value + strlen(value);
  int used = 0;
  while (p > value) {
    const char *start = p - 1;
    while (start > value && (*start & 192) == 128)
      start--;
    wchar_t c;
    mbstate_t st = {0};
    if (mbrtowc(&c, start, p - start, &st) > (size_t)(p - start))
      c = '?';
    int advance =
        FT_Load_Char(ui, c, FT_LOAD_DEFAULT) ? 0 : ui->glyph->advance.x >> 6;
    if (used + advance > w - 18)
      break;
    used += advance;
    p = start;
  }
  fit(x, y, w, p, mint, 15);
  box(x + used + 2, y + 3, 2, 18, mint);
}

static int binary_units;
static void human(char *s, size_t len, unsigned long long bytesize) {
  const char *units[][6] = {{"B", "kB", "MB", "GB", "TB", "PB"},
                            {"B", "KiB", "MiB", "GiB", "TiB", "PiB"}};
  int base = binary_units ? 1024 : 1000;
  double value = bytesize;
  int i = 0;
  while (value >= base && i < 5) {
    value /= base;
    i++;
  }
  snprintf(s, len, i ? "%.1f %s" : "%.0f %s", value, units[binary_units][i]);
}
static void file_draw(void) {
  int left = wx + sidebar(), right = wx + ww, bottom = wy + wh,
      h = modal || !inside(wx, wy + 42, ww, wh - 42) ? -1 : file_hit();
  int wide = ww > 660;
  char buf[PATH_MAX + 256], size[48];
  box(wx, wy + 42, ww, 43, 0x16202e);
  const char *tools[] = {"<", ">", "Up", "R"};
  for (int i = 0; i < 4; i++) {
    int x = wx + 10 + i * 32;
    roundbox(x, wy + 49, 29, 28, 5, h == BACK + i ? 0x36566c : 0x203147);
    unsigned c =
        (!i && !pos) || (i == 1 && pos == end) || (i == 2 && here.drive < 0)
            ? 0x63758a
            : ink;
    if (i == 3) {
      glyph(x + 6, wy + 51, 0x21bb, c, 0);
    } else
      text(x + 14, wy + 51, tools[i], 14, c, 1);
  }
  int pathwidth = ww - (here.drive > 0 ? 369 : 262);
  roundbox(wx + 144, wy + 49, pathwidth, 28, 6, bg);
  if (here.drive > 0) {
    int locked = volumes[here.drive].boot;
    roundbox(right - 216, wy + 49, 101, 28, 6,
             h == ACCESS  ? 0x36566c
             : writable() ? 0x584428
                          : 0x203147);
    text(right - 166, wy + 51,
         locked       ? "Protected"
         : writable() ? "Writing on"
                      : "Allow writes",
         13, writable() ? 0xffcb73 : ink, 1);
  }
  if (here.drive < 0)
    strcpy(buf, "This PC");
  else
    snprintf(buf, sizeof buf, "%s / %s", volumes[here.drive].label, here.path);
  const char *tail = buf;
  if (strlen(buf) > (size_t)((pathwidth - 20) / 9)) {
    const char *leaf = strrchr(buf, '/');
    if (leaf && leaf[1])
      tail = leaf;
  }
  fit(wx + 155, wy + 51, pathwidth - 18, tail, ink, 14);
  roundbox(right - 109, wy + 49, 99, 28, 6, h == SHOW ? 0x37506a : 0x203147);
  text(right - 60, wy + 51, show_hidden ? "Hidden on" : "Hidden off", 14,
       show_hidden ? mint : dim, 1);
  box(wx, wy + 85, sidebar(), wh - 115, 0x131e2c);
  if (here.drive < 0 || h == HOME)
    roundbox(wx + 6, wy + 89, sidebar() - 12, 29, 6, 0x244256);
  text(wx + 18, wy + 91, "This PC", 14, mint, 0);
  side_top = clamp(side_top, 0, nvol > side_rows() ? nvol - side_rows() : 0);
  for (int i = 0; i < side_rows() && i + side_top < nvol; i++) {
    int y = wy + 121 + i * 37, j = side_top + i;
    struct volume *v = &volumes[j];
    if (j == here.drive || h == SIDE + i)
      roundbox(wx + 6, y, sidebar() - 12, 36, 5, 0x253e52);
    roundbox(wx + 14, y + 11, 17, 13, 3, j == here.drive ? mint : 0x80add3);
    box(wx + 24, y + 19, 4, 2, bg);
    fit(wx + 39, y - 3, sidebar() - 52, *v->label ? v->label : v->node, ink,
        13);
    snprintf(buf, sizeof buf, "%s  %s", *v->label && j ? v->node : "", v->type);
    fit(wx + 39, y + 12, sidebar() - 52, buf, dim, 11);
  }
  box(left, wy + 85, right - left, 31, 0x101b28);
  text(left + 12, wy + 89, "Name", 13, dim, 0);
  if (wide)
    text(right - 286, wy + 89, here.drive < 0 ? "Device" : "Modified (UTC)", 13,
         dim, 0);
  text(right - 155, wy + 89, "Size", 13, dim, 0);
  text(right - 73, wy + 89, "Type", 13, dim, 0);
  top = clamp(top, 0, total() > visible() ? total() - visible() : 0);
  for (int i = 0; i < visible() && i + top < total(); i++) {
    int j = top + i, y = wy + 116 + i * 29;
    const char *name, *type;
    int folder = 0, secret = 0;
    if (here.drive < 0) {
      struct volume *v = &volumes[j];
      name = *v->label ? v->label : v->node;
      type = v->type;
      snprintf(buf, sizeof buf, "%s", v->node);
      if (j)
        human(size, sizeof size, v->size);
      else
        strcpy(size, "-");
    } else {
      struct entry *e = &items[j];
      name = e->name;
      folder = e->folder;
      secret = e->secret;
      type = e->link ? "Link" : folder ? "Folder" : "File";
      strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", gmtime(&e->modified));
      if (folder)
        strcpy(size, "-");
      else
        human(size, sizeof size, e->size);
    }
    if (h == ROW + i || selected == j)
      roundbox(left + 4, y, right - left - 12, 28, 5,
               h == ROW + i ? 0x27475a : 0x1c3246);
    unsigned c = secret ? dim : ink;
    int x = left + 13;
    if (folder) {
      roundbox(x, y + 6, 9, 7, 2, 0xe4a545);
      roundbox(x, y + 9, 18, 13, 2, secret ? 0xaa925e : 0xffca72);
    } else if (here.drive < 0) {
      roundbox(x, y + 7, 18, 14, 3, 0x82baf2);
      box(x + 11, y + 16, 4, 2, bg);
    } else {
      roundbox(x + 2, y + 5, 13, 17, 2, c);
      box(x + 5, y + 10, 7, 2, panel);
      box(x + 5, y + 14, 6, 2, panel);
    }
    if (secret)
      roundbox(x + 13, y + 17, 6, 6, 3, mint);
    fit(x + 26, y + 2, right - (wide ? 295 : 165) - x - 26, name, c, 14);
    if (wide)
      fit(right - 286, y + 2, 124, buf, dim, 12);
    fit(right - 155, y + 2, 78, size, c, 12);
    fit(right - 73, y + 2, 61, type, dim, 12);
  }
  if (!total())
    text(left + 20, wy + 133, "No items to display", 14, dim, 0);
  if (total() > visible()) {
    int track = visible() * 29,
        thumb = clamp(track * visible() / total(), 12, track);
    roundbox(right - 7,
             wy + 116 + top * (track - thumb) / (total() - visible()), 4, thumb,
             2, dim);
  }
  box(wx + 2, bottom - 30, ww - 4, 26, panel);
  if (picking) {
    fit(wx + 12, bottom - 29, ww - 228,
        *note                     ? note
        : picking == PICK_COMPARE ? "Open your previous ReBit BIOS report"
        : picking >= PICK_TERM && !writable()
            ? "Select a data drive and allow writes"
        : picking == PICK_TERM   ? "Export terminal history and screen"
        : picking == PICK_REPORT ? "Save BIOS report to this folder"
        : writable()             ? "Save As  /  Choose folder"
                                 : "Save As  /  Enable writes first",
        ink, 13);
    text(right - 165, bottom - 29, "Cancel", 14, ink, 1);
    roundbox(right - 120, bottom - 31, 110, 27, 5,
             picking == PICK_COMPARE || writable() ? mint : 0x384860);
    text(right - 65, bottom - 29,
         picking == PICK_COMPARE ? "Open" : "Save here", 14,
         picking == PICK_COMPARE || writable() ? bg : dim, 1);
    return;
  }
  snprintf(buf, sizeof buf, "%d items    /    %s    /    %s%s", total(),
           writable() ? "Read & write" : "Read only",
           *clipname        ? (cutting ? "Move: " : "Copy: ")
           : here.drive < 0 ? "Select a volume"
                            : "Right-click for actions",
           clipname);
  fit(wx + 14, bottom - 29, ww - 34, *note ? note : buf, *note ? 0xffcb73 : dim,
      13);
}
