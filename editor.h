// One document per editor session. Keep the original identity for conflict
// checks.
enum { TEXT_LIMIT = 256 * 1024 };
static struct {
  char *data, name[NAME_MAX + 1], message[160];
  int length, cursor, first, column, binary, dirty;
  struct stat st;
} doc;
static void leave_editor(void) {
  free(doc.data);
  memset(&doc, 0, sizeof doc);
  drives = FILES;
  hidden = 0;
}
static void open_editor(const char *name) {
  if (here.drive <= 0) {
    strcpy(note, "Open a file on a mounted volume to edit it.");
    return;
  }
  int dir = folder_fd();
  if (dir < 0)
    return;
  struct stat st;
  if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) {
    strcpy(note, "Only regular files can be opened.");
    close(dir);
    return;
  }
  int f = openat(dir, name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
  close(dir);
  if (f < 0) {
    snprintf(note, sizeof note, "Open failed: %s", strerror(errno));
    return;
  }
  char *data = malloc(TEXT_LIMIT + 1);
  if (!data) {
    close(f);
    strcpy(note, "Not enough memory.");
    return;
  }
  int n = 0;
  while (n < TEXT_LIMIT && n < st.st_size) {
    ssize_t r = read(f, data + n, TEXT_LIMIT - n);
    if (r <= 0) {
      free(data);
      close(f);
      strcpy(note, "Read failed. Refresh the folder.");
      return;
    }
    n += r;
  }
  close(f);
  data[n] = 0;
  doc.data = data;
  doc.length = n;
  doc.st = st;
  strcpy(doc.name, name);
  doc.binary = memchr(data, 0, n) != NULL || st.st_size > TEXT_LIMIT ||
               mbstowcs(NULL, data, 0) == (size_t)-1;
  drives = EDITOR;
}
static int editable(void) {
  return writable() && !doc.binary && doc.st.st_nlink == 1;
}
static void save_text(void) {
  if (!editable() || !doc.dirty)
    return;
  int dir = folder_fd();
  if (dir < 0) {
    strcpy(doc.message, "Folder unavailable");
    return;
  }
  char tmp[64];
  int f = temporary(dir, tmp), err = 0;
  if (f < 0)
    err = errno;
  else {
    const char *type = volumes[here.drive].type;
    int unixmode = !strncmp(type, "ext", 3) || !strcmp(type, "btrfs");
    if (all_bytes(f, doc.data, doc.length) ||
        (unixmode && (fchown(f, doc.st.st_uid, doc.st.st_gid) ||
                      fchmod(f, doc.st.st_mode & 0777))))
      err = errno;
    if (!err && !unixmode) {
      int src =
          openat(dir, doc.name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
      uint32_t flags = 0;
      if (src < 0)
        err = errno;
      else {
        if (!strcmp(type, "ntfs")) {
          if (fgetxattr(src, "system.ntfs_attrib", &flags, 4) == 4 &&
              (flags & 7) && fsetxattr(f, "system.ntfs_attrib", &flags, 4, 0))
            err = errno;
        } else if (!ioctl(src, FAT_IOCTL_GET_ATTRIBUTES, &flags) &&
                   (flags & 7) && ioctl(f, FAT_IOCTL_SET_ATTRIBUTES, &flags))
          err = errno;
        close(src);
      }
    }
    if (!err && fsync(f))
      err = errno;
    if (close(f) && !err)
      err = errno;
    if (!err && (!unchanged(dir, doc.name, &doc.st) ||
                 renameat(dir, tmp, dir, doc.name)))
      err = errno;
    if (err)
      unlinkat(dir, tmp, 0);
    else if (fstatat(dir, doc.name, &doc.st, AT_SYMLINK_NOFOLLOW) ||
             fsync(dir) || syncfs(dir))
      err = errno;
  }
  close(dir);
  if (err)
    snprintf(doc.message, sizeof doc.message, "Save error: %s", strerror(err));
  else {
    doc.dirty = 0;
    strcpy(doc.message, "Saved");
    read_dir();
  }
}
static void edit_action(int id) {
  if (id == EDIT_SAVE)
    save_text();
  if (id == EDIT_BACK) {
    if (doc.dirty)
      ask(DISCARD_EDIT, doc.name);
    else
      leave_editor();
  }
}
static int editor_rows(void) { return (wh - 126) / 21; }
static int line_start(int p) {
  while (p > 0 && doc.data[p - 1] != '\n')
    p--;
  return p;
}
static int line_end(int p) {
  while (p < doc.length && doc.data[p] != '\n')
    p++;
  return p;
}
static int prev_char(int p) {
  if (!p)
    return 0;
  do {
    p--;
  } while (p && ((doc.data[p] & 192) == 128));
  if (p && doc.data[p] == '\n' && doc.data[p - 1] == '\r')
    p--;
  return p;
}
static int next_char(int p) {
  if (p == doc.length)
    return p;
  if (doc.data[p] == '\r' && doc.data[p + 1] == '\n')
    return p + 2;
  do {
    p++;
  } while (p < doc.length && ((doc.data[p] & 192) == 128));
  return p;
}
static void editor_scroll(int d) {
  if (doc.binary) {
    doc.first = clamp(doc.first + d, 0, doc.length / 8);
    return;
  }
  while (d > 0) {
    int e = line_end(doc.first);
    if (e == doc.length)
      break;
    doc.first = e + 1;
    d--;
  }
  while (d < 0 && doc.first) {
    doc.first = line_start(doc.first - 1);
    d++;
  }
}
static void edit_key(char *buf, int n) {
  if (n == 1 && *buf == 27) {
    edit_action(EDIT_BACK);
    return;
  }
  if (n == 1 && *buf == 19) {
    save_text();
    return;
  }
  if (matches(buf, n, "\033[5~")) {
    editor_scroll(-editor_rows());
    return;
  }
  if (matches(buf, n, "\033[6~")) {
    editor_scroll(editor_rows());
    return;
  }
  if (doc.binary || !editable()) {
    if (matches(buf, n, "\033[A"))
      editor_scroll(-1);
    if (matches(buf, n, "\033[B"))
      editor_scroll(1);
    return;
  }
  int p = doc.cursor, start = line_start(p), stop = line_end(p);
  doc.message[0] = 0;
  if (matches(buf, n, "\033[D"))
    p = prev_char(p);
  else if (matches(buf, n, "\033[C"))
    p = next_char(p);
  else if (matches(buf, n, "\033[A") || matches(buf, n, "\033[B")) {
    int at = buf[2] == 'A' ? (start ? line_start(start - 1) : 0)
                           : (stop < doc.length ? stop + 1 : start);
    int limit = line_end(at);
    p = clamp(at + p - start, at, limit);
    while (p > at && ((doc.data[p] & 192) == 128))
      p--;
  } else if (matches(buf, n, "\033[1~") || *buf == 1)
    p = start;
  else if (matches(buf, n, "\033[4~") || *buf == 5)
    p = stop;
  else if (*buf == 127 || *buf == 8 || matches(buf, n, "\033[3~")) {
    int a = *buf == 127 || *buf == 8 ? prev_char(p) : p;
    int b = *buf == 127 || *buf == 8 ? p : next_char(p);
    memmove(doc.data + a, doc.data + b, doc.length - b + 1);
    doc.length -= b - a;
    p = a;
    doc.dirty |= b != a;
  } else if ((unsigned char)*buf >= 32 || *buf == 13 || *buf == 9) {
    if (n == 1 && *buf == 13) {
      buf = strstr(doc.data, "\r\n") ? "\r\n" : "\n";
      n = strlen(buf);
    }
    if (doc.length + n > TEXT_LIMIT) {
      strcpy(doc.message, "Size limit reached");
      return;
    }
    memmove(doc.data + p + n, doc.data + p, doc.length - p + 1);
    memcpy(doc.data + p, buf, n);
    doc.length += n;
    p += n;
    doc.dirty = 1;
  }
  if (p > 0 && doc.data[p] == '\n' && doc.data[p - 1] == '\r')
    p--;
  doc.cursor = p;
  if (p < doc.first)
    doc.first = line_start(p);
  int row = 0;
  for (int i = doc.first; i < p; i++)
    row += doc.data[i] == '\n';
  if (row >= editor_rows())
    editor_scroll(row - editor_rows() + 1);
  int col = 0;
  for (int i = line_start(p); i < p; i = next_char(i))
    col++;
  doc.column = clamp(doc.column, col - (ww - 80) / 10, col);
}
static int editor_hit(void) {
  if (inside(wx + 10, wy + 48, 95, 31))
    return EDIT_BACK;
  if (inside(wx + ww - 104, wy + 48, 94, 31))
    return EDIT_SAVE;
  return -1;
}
static void editor_draw(void) {
  int y = wy + 48;
  roundbox(wx + 10, y, 95, 31, 6, 0x253951);
  text(wx + 57, y + 3, "<  Files", 14, ink, 1);
  fit(wx + 119, y + 4, ww - 235, doc.name, ink, 15);
  roundbox(wx + ww - 104, y, 94, 31, 6, 0x253951);
  text(wx + ww - 57, y + 3, "Save", 14, editable() ? mint : dim, 1);
  char line[256];
  int p = doc.first, ln = 1;
  if (!doc.binary)
    for (int i = 0; i < p; i++)
      ln += doc.data[i] == '\n';
  for (int j = 0; j < editor_rows(); j++) {
    int yy = wy + 91 + 21 * j;
    if (doc.binary) {
      int i = 8 * (doc.first + j);
      if (i >= doc.length)
        break;
      int z = snprintf(line, sizeof line, "%06X   ", i);
      for (int k = i; k < i + 8 && k < doc.length; k++)
        z += snprintf(line + z, sizeof line - z, "%02X ",
                      (unsigned char)doc.data[k]);
      label(wx + 14, yy, line, dim, bg);
      if (ww > 470)
        for (int k = i; k < i + 8 && k < doc.length; k++) {
          unsigned char c = doc.data[k];
          glyph(wx + 360 + 10 * (k - i), yy, c >= 32 && c < 127 ? c : '.', mint,
                bg);
        }
      continue;
    }
    if (p > doc.length)
      break;
    snprintf(line, sizeof line, "%4d", ln++);
    label(wx + 7, yy, line, dim, bg);
    int e = line_end(p), x = wx + 65;
    for (int i = 0; i < doc.column && p < e; i++)
      p = next_char(p);
    while (p <= e && x < wx + ww - 12) {
      if (p == doc.cursor && editable())
        box(x, yy + 2, 2, 18, mint);
      if (p == e)
        break;
      wchar_t c;
      if (mbtowc(&c, doc.data + p, doc.length - p) > 0)
        glyph(x, yy, c, ink, bg);
      x += 10;
      p = next_char(p);
    }
    p = e + 1;
  }
  snprintf(line, sizeof line, "%s   /   %lld bytes   /   %s",
           doc.binary   ? "Hex view (first 256 KiB)"
           : editable() ? (doc.dirty ? "Modified" : "Text")
                        : "Read only",
           (long long)doc.st.st_size,
           *doc.message ? doc.message
           : editable() ? "Ctrl+S saves"
                        : "Esc returns to Files");
  fit(wx + 16, wy + wh - 31, ww - 32, line, dim, 13);
}
