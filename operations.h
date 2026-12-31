// Clipboard holds a directory descriptor and file identity, never file
// contents.
static int clipdir = -1, clipdrive = -1, menux, menuy, menu_count, commands[12];
static struct stat original;
static char input[NAME_MAX + 1], reason[256];
static int replace_input;
static void leave_editor(void);
static int new_document(void);
static void save_as(void);
static void edit_action(int);
static const char *command_name(int id) {
  switch (id) {
  case OPEN_ITEM:
    return "Open";
  case COPY_ITEM:
    return "Copy";
  case CUT_ITEM:
    return "Cut";
  case PASTE_ITEM:
    return "Paste";
  case RENAME_ITEM:
    return "Rename";
  case DELETE_ITEM:
    return "Delete";
  case NEW_FOLDER:
    return "New folder";
  case NEW_TEXT:
    return "New text file";
  case PROPS:
    return "Properties";
  case ACCESS:
    return writable() ? "Switch to read only" : "Allow writes";
  case SAVE_NAME:
    return "Save As";
  case RESET_DOC:
  case DISCARD_EDIT:
    return "Discard unsaved changes?";
  default:
    return "Cancel";
  }
}
static void reset_clip(void) {
  if (clipdir >= 0)
    close(clipdir);
  clipdir = clipdrive = -1;
  clipname[0] = 0;
  cutting = 0;
}
static int same_file(struct stat *a, struct stat *b) {
  return a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
         a->st_size == b->st_size && a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
         a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
         a->st_ctim.tv_sec == b->st_ctim.tv_sec &&
         a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}
static int unchanged(int fd, const char *name, struct stat *expected) {
  struct stat st;
  if (fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW))
    return 0;
  if (!same_file(&st, expected)) {
    errno = ESTALE;
    return 0;
  }
  return 1;
}
static int valid_name(const char *s) {
  return *s && strcmp(s, ".") && strcmp(s, "..") && !strchr(s, '/') &&
         strlen(s) <= NAME_MAX;
}
static int no_replace(int src, const char *from, int dst, const char *to) {
  return syscall(SYS_renameat2, src, from, dst, to, RENAME_NOREPLACE);
}
static int all_bytes(int fd, const void *data, size_t n) {
  const char *p = data;
  while (n) {
    ssize_t done = write(fd, p, n);
    if (done < 0 && errno == EINTR)
      continue;
    if (done <= 0) {
      if (!done)
        errno = EIO;
      return -1;
    }
    p += done;
    n -= done;
  }
  return 0;
}
static int temporary(int dir, char *name) {
  static unsigned serial;
  for (int i = 0; i < 32; i++) {
    snprintf(name, 64, ".rebit-%d-%u.tmp", getpid(), ++serial);
    int fd = openat(dir, name,
                    O_CREAT | O_EXCL | O_CLOEXEC | O_WRONLY | O_NOFOLLOW, 0600);
    if (fd >= 0 || errno != EEXIST)
      return fd;
  }
  return -1;
}
static int paste_file(int dest) {
  if (clipdir < 0) {
    errno = ENODATA;
    return -1;
  }
  if (!unchanged(clipdir, clipname, &original))
    return -1;
  if (cutting && clipdrive == here.drive) {
    if (no_replace(clipdir, clipname, dest, clipname))
      return -1;
    fsync(dest);
    fsync(clipdir);
    reset_clip();
    return 0;
  }
  int in =
      openat(clipdir, clipname, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
  if (in < 0)
    return -1;
  struct stat st;
  if (fstat(in, &st) || !same_file(&st, &original) || !S_ISREG(st.st_mode)) {
    close(in);
    errno = ESTALE;
    return -1;
  }
  char tmp[64];
  int out = temporary(dest, tmp);
  if (out < 0) {
    int err = errno;
    close(in);
    errno = err;
    return -1;
  }
  static char buffer[131072];
  off_t done = 0;
  int err = 0;
  while (done < original.st_size) {
    ssize_t n = read(in, buffer, sizeof buffer);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0 || all_bytes(out, buffer, n)) {
      err = n == 0 ? EIO : errno;
      break;
    }
    done += n;
  }
  if (!err && (!unchanged(clipdir, clipname, &original) || fsync(out)))
    err = errno;
  if (close(out) && !err)
    err = errno;
  close(in);
  if (!err && no_replace(dest, tmp, dest, clipname))
    err = errno;
  if (err) {
    unlinkat(dest, tmp, 0);
    errno = err;
    return -1;
  }
  // Only remove a move source once both data and the new directory entry are
  // durable.
  if (fsync(dest) || syncfs(dest))
    return 1;
  if (cutting) {
    if (!unchanged(clipdir, clipname, &original) ||
        unlinkat(clipdir, clipname, 0))
      return 1;
    fsync(clipdir);
    reset_clip();
  }
  return 0;
}
static int naming(void) {
  return prompt == SAVE_NAME || prompt == NEW_FOLDER || prompt == NEW_TEXT ||
         prompt == RENAME_ITEM;
}
static void ask(int id, const char *s) {
  prompt = id;
  replace_input = id == RENAME_ITEM || id == SAVE_NAME;
  reason[0] = 0;
  snprintf(input, sizeof input, "%s", s);
}
static struct stat pending;
static void do_command(int id);
static void confirm_file(void) {
  int cmd = prompt;
  if (cmd == SAVE_NAME) {
    save_as();
    return;
  }
  if (cmd == RESET_DOC) {
    prompt = 0;
    new_document();
    return;
  }
  if (cmd == PASTE_ITEM) {
    do_command(PASTE_ITEM);
    prompt = 0;
    return;
  }
  if (cmd == DISCARD_EDIT) {
    prompt = 0;
    leave_editor();
    return;
  }
  if (cmd == ACCESS) {
    int index = here.drive;
    if (index <= 0)
      return;
    if (clipdrive == index)
      reset_clip();
    int rw = !writable();
    prompt = 0;
    if (!mount_volume(index, rw)) {
      char why[sizeof note];
      strcpy(why, note);
      if (!attach(index)) {
        here = (struct location){.drive = -1};
      }
      read_dir();
      strcpy(note, why);
    } else
      read_dir();
    return;
  }
  if (!writable())
    return;
  if (naming() && !valid_name(input)) {
    strcpy(reason, "Enter a valid name without slashes.");
    return;
  }
  int dir = folder_fd(), ok = -1;
  if (dir >= 0) {
    if (cmd == NEW_FOLDER)
      ok = mkdirat(dir, input, 0755);
    else if (cmd == NEW_TEXT) {
      int f =
          openat(dir, input,
                 O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
      if (f >= 0)
        ok = close(f);
    } else if (selected < count &&
               unchanged(dir, items[selected].name, &pending)) {
      const char *old = items[selected].name;
      if (cmd == DELETE_ITEM)
        ok = unlinkat(dir, old, items[selected].folder ? AT_REMOVEDIR : 0);
      if (cmd == RENAME_ITEM)
        ok = no_replace(dir, old, dir, input);
    }
    int saved = errno;
    if (!ok)
      fsync(dir);
    close(dir);
    errno = saved;
  }
  if (ok) {
    snprintf(reason, sizeof reason, "%s", strerror(errno));
    return;
  }
  prompt = 0;
  read_dir();
  if (cmd == NEW_TEXT)
    open_editor(input);
}
static void do_command(int id) {
  menu = 0;
  if (id == DISMISS) {
    prompt = 0;
    return;
  }
  if (id == CONFIRM) {
    confirm_file();
    return;
  }
  if (id >= EDIT_SAVE && id <= PICK_CANCEL) {
    edit_action(id);
    return;
  }
  if (id == OPEN_ITEM) {
    open_item(selected);
    return;
  }
  if (here.drive < 0)
    return;
  struct volume *v = &volumes[here.drive];
  if (id == ACCESS) {
    if (!here.drive || v->boot) {
      strcpy(note, "Live system and boot media are protected.");
      return;
    }
    ask(id, v->node);
    return;
  }
  if (id != COPY_ITEM && id != PROPS && !writable()) {
    strcpy(note, "Read only. Select Allow writes on this drive first.");
    return;
  }
  if (id == NEW_FOLDER || id == NEW_TEXT) {
    ask(id, "");
    return;
  }
  if (id != PASTE_ITEM && selected >= count)
    return;
  int d = folder_fd();
  if (d < 0) {
    snprintf(note, sizeof note, "%s", strerror(errno));
    return;
  }
  if (id == PASTE_ITEM) {
    if (cutting && clipdrive != here.drive && prompt != PASTE_ITEM) {
      close(d);
      ask(PASTE_ITEM, clipname);
      return;
    }
    int result = paste_file(d), err = errno;
    close(d);
    if (result < 0) {
      snprintf(note, sizeof note, "Paste failed: %s. Nothing overwritten.",
               strerror(err));
      return;
    }
    read_dir();
    strcpy(note,
           result ? "Destination created. Source retained. Check both drives."
                  : "Transfer complete.");
    return;
  }
  struct entry *e = &items[selected];
  struct stat st;
  if (fstatat(d, e->name, &st, AT_SYMLINK_NOFOLLOW)) {
    close(d);
    strcpy(note, "Entry changed. Refresh the folder.");
    return;
  }
  if (id == COPY_ITEM || id == CUT_ITEM) {
    if (!S_ISREG(st.st_mode)) {
      strcpy(note, "Copy and cut support regular files only.");
      close(d);
      return;
    }
    reset_clip();
    clipdir = d;
    clipdrive = here.drive;
    original = st;
    cutting = id == CUT_ITEM;
    strcpy(clipname, e->name);
    note[0] = 0;
    return;
  }
  close(d);
  if (id == PROPS) {
    snprintf(note, sizeof note, "%s   /   %lld bytes   /   %s", e->name,
             (long long)st.st_size, e->secret ? "Hidden" : v->node);
    return;
  }
  if (id == RENAME_ITEM || id == DELETE_ITEM) {
    pending = st;
    ask(id, e->name);
  }
}
static void context_menu(void) {
  if (hidden || modal || prompt || drives != FILES ||
      !inside(wx + sidebar(), wy + 85, ww - sidebar(), wh - 85))
    return;
  int id = file_hit();
  menu_count = 0;
  if (id >= ROW) {
    move_selection(top + id - ROW);
    commands[menu_count++] = OPEN_ITEM;
    if (here.drive >= 0) {
      if (!items[selected].folder && !items[selected].link) {
        commands[menu_count++] = COPY_ITEM;
        commands[menu_count++] = CUT_ITEM;
      }
      commands[menu_count++] = RENAME_ITEM;
      commands[menu_count++] = DELETE_ITEM;
      commands[menu_count++] = PROPS;
    }
  }
  if (here.drive >= 0) {
    commands[menu_count++] = PASTE_ITEM;
    commands[menu_count++] = NEW_FOLDER;
    commands[menu_count++] = NEW_TEXT;
    if (!volumes[here.drive].boot)
      commands[menu_count++] = ACCESS;
  }
  if (!menu_count)
    return;
  menux = clamp(mx, 3, width - 229);
  menuy = clamp(my, 3, height - menu_count * 29 - 65);
  menu = 1;
}
static int overlay_hit(void) {
  if (menu) {
    if (inside(menux, menuy + 6, 224, menu_count * 29))
      return commands[(my - menuy - 6) / 29];
    return DISMISS;
  }
  int x = width / 2, y = height / 2;
  if (inside(x + 49, y + 44, 152, 36))
    return CONFIRM;
  if (inside(x - 100, y + 44, 139, 36))
    return DISMISS;
  return -1;
}
static void overlay_key(char *buf, int n) {
  if (menu) {
    menu = 0;
    return;
  }
  if (n == 1 && *buf == 27) {
    prompt = 0;
    return;
  }
  if (n == 1 && *buf == 13) {
    confirm_file();
    return;
  }
  if (!naming() || buf[0] == 27)
    return;
  reason[0] = 0;
  for (int i = 0; i < n; i++) {
    unsigned char c = buf[i];
    if (c == 13) {
      confirm_file();
      return;
    }
    if (replace_input || c == 21) {
      replace_input = 0;
      input[0] = 0;
    }
    int len = strlen(input);
    if (c == 127 || c == 8) {
      if (len) {
        do {
          len--;
        } while (len && ((input[len] & 192) == 128));
        input[len] = 0;
      }
    } else if (c >= 32 && len < NAME_MAX) {
      input[len] = c;
      input[len + 1] = 0;
    }
  }
}
static void file_overlay(void) {
  if (menu) {
    int h = 29 * menu_count + 12;
    roundbox(menux - 1, menuy - 1, 226, h + 2, 10, 0x4c6279);
    roundbox(menux, menuy, 224, h, 10, 0x172535);
    for (int j = 0; j < menu_count; j++) {
      int id = commands[j], y = menuy + 6 + j * 29;
      if (overlay_hit() == id)
        roundbox(menux + 5, y, 214, 28, 5, 0x315268);
      const char *key = id == COPY_ITEM     ? "Ctrl+C"
                        : id == CUT_ITEM    ? "Ctrl+X"
                        : id == PASTE_ITEM  ? "Ctrl+V"
                        : id == RENAME_ITEM ? "F2"
                        : id == DELETE_ITEM ? "Del"
                        : id == NEW_FOLDER  ? "Ctrl+N"
                                            : "";
      text(menux + 16, y + 2, command_name(id), 14,
           id == DELETE_ITEM ? 0xffad9c : ink, 0);
      text(menux + 164, y + 2, key, 12, dim, 0);
    }
  } else if (prompt) {
    int x = width / 2 - 226, y = height / 2 - 102;
    roundbox(x - 1, y - 1, 454, 206, 14, 0x66839f);
    roundbox(x, y, 452, 204, 14, panel);
    text(x + 23, y + 15, command_name(prompt), 18, ink, 0);
    const char *msg =
        prompt == SAVE_NAME && picking == PICK_TERM
            ? "History may contain private text. Check before sharing."
        : prompt == SAVE_NAME && picking == PICK_REPORT
            ? "Includes board details and tuning values. Use a new name."
        : prompt == DELETE_ITEM
            ? "Permanently remove this item? There is no undo."
        : prompt == PASTE_ITEM
            ? "Move contents only? Extra metadata may be lost."
        : prompt == ACCESS
            ? (writable()
                   ? "Flush pending changes and protect this drive."
                   : "This allows permanent changes on the selected drive.")
        : (prompt == DISCARD_EDIT || prompt == RESET_DOC)
            ? "Your changes will be lost."
            : "Enter a name. Existing files will not be overwritten.";
    text(x + 23, y + 47, msg, 14, dim, 0);
    roundbox(x + 21, y + 79, 410, 35, 5, replace_input ? 0x345370 : bg);
    if (naming())
      input_text(x + 30, y + 84, 389, input);
    else
      fit(x + 30, y + 84, 389, input, mint, 15);
    fit(x + 23, y + 116, 404, reason, 0xffad9c, 13);
    roundbox(x + 126, y + 146, 139, 36, 6, 0x30465e);
    text(x + 195, y + 152, "Cancel", 14, ink, 1);
    roundbox(x + 275, y + 146, 152, 36, 6,
             prompt == DELETE_ITEM ? 0xffaa97 : mint);
    text(x + 351, y + 152,
         prompt == DELETE_ITEM ? "Delete"
         : prompt == ACCESS    ? (writable() ? "Read only" : "Allow writes")
         : (prompt == DISCARD_EDIT || prompt == RESET_DOC) ? "Discard"
                                                           : "Confirm",
         14, bg, 1);
  }
}
