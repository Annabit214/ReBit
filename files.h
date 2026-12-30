// File browser. Only the selected volume is mounted. A read-only loop
// device prevents filesystem recovery from writing to the source disk.
#include <blkid/blkid.h>
#include <dirent.h>
#include <limits.h>
#include <linux/loop.h>
#include <linux/msdos_fs.h>
#include <linux/openat2.h>
#include <locale.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <wchar.h>

enum { BACK = 32, FORWARD, UP, REFRESH, SHOW, HOME, SIDE = 100, ROW = 1000 };
struct volume {
  char node[80], type[40], label[128];
  unsigned long long size;
};
static struct volume volumes[512];
static int nvol, side_top, selected, top, show_hidden = 1, active = -1;
struct entry {
  char *name;
  off_t size;
  time_t modified;
  int folder, link, secret;
};
static struct entry *items;
static int count;
static char note[256], mountdir[32];
static char preview[8193];
static int viewing, skip, lines;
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
static void release_volume(void) {
  if (active > 0) {
    umount2(mountdir, MNT_DETACH);
    rmdir(mountdir);
    mountdir[0] = 0;
  }
  active = -1;
}
static void clear_entries(void) {
  for (int i = 0; i < count; i++)
    free(items[i].name);
  free(items);
  items = NULL;
  count = 0;
}
static void close_browser(void) {
  release_volume();
  clear_entries();
  viewing = 0;
  pos = end = side_top = top = selected = nvol = 0;
  here = (struct location){.drive = -1};
}
static void scan(void) {
  close_browser();
  note[0] = 0;
  volumes[0] = (struct volume){"ReBit", "Live RAM", "Live system", 0};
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
    snprintf(v.node, sizeof v.node, "/dev/%s", dev);
    v.size = blocks * 1024;
    blkid_probe p = blkid_new_probe_from_filename(v.node);
    if (p) {
      const char *s;
      blkid_probe_enable_partitions(p, 1);
      if (blkid_do_safeprobe(p) == 0) {
        if (!blkid_probe_lookup_value(p, "TYPE", &s, NULL))
          snprintf(v.type, sizeof v.type, "%s", s);
        else if (!blkid_probe_lookup_value(p, "PTTYPE", &s, NULL))
          snprintf(v.type, sizeof v.type, "%s disk", s);
        if (!blkid_probe_lookup_value(p, "LABEL", &s, NULL))
          snprintf(v.label, sizeof v.label, "%s", s);
      }
      blkid_free_probe(p);
    }
    if (!*v.type)
      strcpy(v.type, "Unknown");
    volumes[nvol++] = v;
  }
  fclose(fp);
}
static int attach(int index) {
  if (index == active)
    return 1;
  if (index <= 0) {
    release_volume();
    active = index;
    return 1;
  }
  struct volume *v = &volumes[index];
  const char *fs = v->type, *opts = NULL;
  if (!strcmp(fs, "ntfs"))
    fs = "ntfs3";
  else if (!strcmp(fs, "ext4") || !strcmp(fs, "ext3") || !strcmp(fs, "ext2")) {
    fs = "ext4";
    opts = "noload";
  } else if (strcmp(fs, "vfat") && strcmp(fs, "exfat") &&
             strcmp(fs, "iso9660")) {
    snprintf(note, sizeof note,
             "%s   %s   |   Select a supported, unlocked volume.", v->node, fs);
    return 0;
  }
  int src = open(v->node, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
  int id = ioctl(ctl, LOOP_CTL_GET_FREE);
  if (ctl >= 0)
    close(ctl);
  char path[64];
  snprintf(path, sizeof path, "/dev/loop%d", id);
  int loop = open(path, O_RDONLY | O_CLOEXEC);
  struct loop_config config = {
      .fd = src, .info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR};
  int ok = src >= 0 && id >= 0 && loop >= 0 &&
           ioctl(loop, LOOP_CONFIGURE, &config) == 0;
  // Mount the new drive before detaching the old one, so failures preserve the
  // view.
  char next[] = "/run/rebit.XXXXXX";
  if (ok) {
    ok = mkdtemp(next) != NULL;
    if (ok && mount(path, next, fs,
                    MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, opts) < 0) {
      int err = errno;
      rmdir(next);
      errno = err;
      ok = 0;
    }
  }
  if (!ok)
    snprintf(note, sizeof note, "Cannot open %s read-only (%s).", v->node,
             strerror(errno));
  if (loop >= 0)
    close(loop);
  if (src >= 0)
    close(src);
  if (ok) {
    release_volume();
    strcpy(mountdir, next);
    active = index;
  }
  return ok;
}
static int compare_entry(const void *a, const void *b) {
  const struct entry *l = a, *r = b;
  if (l->folder != r->folder)
    return r->folder - l->folder;
  return strcasecmp(l->name, r->name);
}
static int folder_fd(void) {
  int root =
      open(here.drive ? mountdir : "/", O_PATH | O_DIRECTORY | O_CLOEXEC);
  if (root < 0)
    return -1;
  struct open_how how = {.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC,
                         .resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS};
  int fd = syscall(SYS_openat2, root, *here.path ? here.path : ".", &how,
                   sizeof how);
  close(root);
  return fd;
}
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
  viewing = 0;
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
// Bounded text preview for ordinary files on the selected volume.
// Never open live device nodes, pipes, procfs files or symbolic links.
static void preview_file(const char *name) {
  if (here.drive <= 0)
    return;
  int dir = folder_fd();
  if (dir < 0)
    return;
  struct stat st;
  int fd = -1;
  if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode))
    fd = openat(dir, name, O_NOFOLLOW | O_NONBLOCK | O_RDONLY | O_CLOEXEC);
  close(dir);
  if (fd < 0)
    return;
  int n = read(fd, preview, sizeof preview - 1);
  close(fd);
  if (n <= 0 || memchr(preview, 0, n))
    return;
  preview[n] = 0;
  lines = 1;
  skip = 0;
  for (int i = 0; i < n; i++) {
    if (preview[i] == '\n') {
      preview[i] = 0;
      lines++;
    } else if ((unsigned char)preview[i] < 32)
      preview[i] = ' ';
  }
  viewing = 1;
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
    preview_file(e->name);
    snprintf(note, sizeof note, "%s  |  %lld bytes  |  %s",
             e->link     ? "Link"
             : e->secret ? "Hidden file"
                         : "File",
             (long long)e->size, e->name);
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
  if (viewing) {
    viewing = 0;
    note[0] = 0;
    if (id == BACK || id == UP)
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
  if (y < 85) {
    if (x >= 10 && x < 138)
      return BACK + (x - 10) / 32;
    if (x >= ww - 112)
      return SHOW;
  } else if (x < s) {
    if (y < 121)
      return HOME;
    int i = (y - 121) / 37;
    if (i < side_rows() && i + side_top < nvol)
      return SIDE + i;
  } else if (viewing)
    return BACK;
  else if (y >= 116) {
    int i = (y - 116) / 29;
    if (i < visible() && i + top < total())
      return ROW + i;
  }
  return -1;
}
static void scroll_preview(int delta) {
  int rows = (wh - 155) / 21;
  skip = clamp(skip + delta, 0, lines > rows ? lines - rows : 0);
}
static void file_scroll(int delta) {
  if (viewing && mx >= wx + sidebar()) {
    scroll_preview(delta);
    return;
  }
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
  if (viewing) {
    if (matches(buf, n, "\033[A"))
      scroll_preview(-1);
    else if (matches(buf, n, "\033[B"))
      scroll_preview(1);
    else if (matches(buf, n, "\033[5~"))
      scroll_preview(-visible());
    else if (matches(buf, n, "\033[6~"))
      scroll_preview(visible());
    else
      file_action(BACK);
    return;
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
static void human(char *s, size_t len, unsigned long long bytesize) {
  const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
  double value = bytesize;
  int i = 0;
  while (value >= 1024 && i < 5) {
    value /= 1024;
    i++;
  }
  snprintf(s, len, i ? "%.1f %s" : "%.0f %s", value, units[i]);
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
    unsigned c = (!i && !pos && !viewing) || (i == 1 && pos == end) ||
                         (i == 2 && here.drive < 0)
                     ? 0x63758a
                     : ink;
    if (i == 3) {
      glyph(x + 6, wy + 51, 0x21bb, c, 0);
    } else
      text(x + 14, wy + 51, tools[i], 14, c, 1);
  }
  roundbox(wx + 144, wy + 49, ww - 262, 28, 6, bg);
  if (here.drive < 0)
    strcpy(buf, "This PC");
  else
    snprintf(buf, sizeof buf, "%s / %s", volumes[here.drive].node, here.path);
  const char *tail = buf;
  if (strlen(buf) > (size_t)((ww - 290) / 9)) {
    const char *leaf = strrchr(buf, '/');
    if (leaf)
      tail = leaf;
  }
  fit(wx + 155, wy + 51, ww - 281, tail, ink, 14);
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
  if (viewing) {
    fit(left + 14, wy + 89, right - left - 22, items[selected].name, mint, 14);
    char *p = preview;
    for (int i = 0; i < skip; i++)
      p += strlen(p) + 1;
    for (int i = 0; i < (wh - 155) / 21 && i + skip < lines; i++) {
      fit(left + 14, wy + 121 + 21 * i, right - left - 22, p, ink, 14);
      p += strlen(p) + 1;
    }
    fit(wx + 14, bottom - 30, ww - 28,
        "Text preview   /   First 8 KiB   /   Click to return", dim, 13);
    return;
  }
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
  snprintf(buf, sizeof buf, "%d items    /    Read only    /    %s", total(),
           here.drive < 0 ? "Select a drive to browse"
                          : "Ctrl+H toggles hidden files");
  fit(wx + 14, bottom - 29, ww - 34, *note ? note : buf, *note ? 0xffcb73 : dim,
      13);
}
