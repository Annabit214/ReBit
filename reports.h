// SPDX-License-Identifier: GPL-2.0-or-later
// A snapshot is independent of the editor and of later shell output.
enum { REPORT_LIMIT = 4 * 1024 * 1024 };
static char *report_text, *report_delta, report_status[240];
static int report_top;
static void finish_export(int saved) {
  int source = picking == PICK_TERM ? TERM : BIOS;
  clear_export();
  if (saved) {
    snprintf(note, sizeof note,
             "Saved %s  /  Turn writing off before unplugging.", input);
    if (source == BIOS)
      snprintf(report_status, sizeof report_status,
               "Saved %.130s  /  Turn writing off before unplugging.", input);
  } else
    *note = 0;
  if (source == BIOS && windows[BIOS].opened) {
    btab = REPORTS;
    raise_app(BIOS);
  } else if (!saved && windows[source].opened)
    raise_app(source);
}
static void pick_file(int kind, const char *name) {
  if (!nvol)
    scan();
  picking = kind;
  export_name = name;
  *note = 0;
  raise_app(FILES);
}
static void emit_char(FILE *f, uint32_t c) {
  if (c < 32 || c == 127 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
    c = 0xfffd;
  if (c < 128) {
    fputc(c, f);
    return;
  }
  if (c < 2048)
    fputc(192 | (c >> 6), f);
  else {
    if (c < 65536)
      fputc(224 | (c >> 12), f);
    else {
      fputc(240 | (c >> 18), f);
      fputc(128 | ((c >> 12) & 63), f);
    }
    fputc(128 | ((c >> 6) & 63), f);
  }
  fputc(128 | (c & 63), f);
}
static void terminal_export(void) {
  clear_export();
  FILE *f = open_memstream(&export_data, &export_length);
  if (!f)
    return;
  for (int y = -used; y < rows; y++) {
    struct saved_line *l =
        y < 0 ? history + (first + used + y) % HISTORY : NULL;
    int spaces = 0;
    for (int x = 0; x < (l ? l->count : cols); x++) {
      VTermScreenCell cell = {0};
      if (l)
        cell = l->cells[x];
      else
        vterm_screen_get_cell(screen, (VTermPos){y, x}, &cell);
      if (cell.chars[0] == UINT32_MAX)
        continue;
      if (!cell.chars[0] || (cell.chars[0] == ' ' && !cell.chars[1])) {
        spaces++;
        continue;
      }
      for (; spaces; spaces--)
        fputc(' ', f);
      for (size_t i = 0;
           i < sizeof cell.chars / sizeof cell.chars[0] && cell.chars[i]; i++)
        emit_char(f, cell.chars[i]);
    }
    fputc('\n', f);
  }
  int failed = ferror(f);
  if (fclose(f) || failed || !export_data) {
    clear_export();
    return;
  }
  while (export_length > 1 && export_data[export_length - 2] == '\n')
    export_length--;
  pick_file(PICK_TERM, "ReBit-terminal.txt");
}
// Pass the opened regular file as stdin. No user paths enter a shell command.
static char *probe_command(int before) {
  int p[2];
  if (pipe2(p, O_CLOEXEC))
    return NULL;
  pid_t pid = fork();
  if (pid == 0) {
    if (dup2(p[1], 1) < 0 || (before >= 0 && dup2(before, 0) < 0))
      _exit(126);
    if (before == -3) {
      char points[8][12];
      char *args[14] = {"rebit-bios", "probe", "plan",
                        !xmanual                               ? "-"
                        : !strcmp(manual_profile, "Disabled")  ? "0"
                        : !strcmp(manual_profile, "Profile 1") ? "1"
                                                               : "2"};
      if (fmanual)
        for (int i = 0; i < 8; i++) {
          snprintf(points[i], sizeof points[i], "%d",
                   i % 2 ? manual_duty[i / 2] : manual_temp[i / 2]);
          args[i + 4] = points[i];
        }
      execv("/bin/rebit-bios", args);
      _exit(127);
    }
    if (before == -2) {
      execl("/bin/rebit-bios", "rebit-bios", "inventory", "all", (char *)NULL);
      _exit(127);
    }
    execl("/bin/rebit-bios", "rebit-bios", "probe",
          before < 0 ? "report" : "compare",
          before < 0 ? NULL : "/proc/self/fd/0", (char *)NULL);
    _exit(127);
  }
  close(p[1]);
  char *result = NULL;
  size_t size = 0;
  int ok = pid > 0, status = 0;
  while (ok) {
    char buf[8192];
    ssize_t n = read(p[0], buf, sizeof buf);
    if (n < 0 && errno == EINTR)
      continue;
    if (!n)
      break;
    if (n < 0 || size + n > REPORT_LIMIT) {
      ok = 0;
      break;
    }
    char *next = realloc(result, size + n + 1);
    if (!next) {
      ok = 0;
      break;
    }
    result = next;
    memcpy(result + size, buf, n);
    size += n;
  }
  close(p[0]);
  if (pid > 0)
    while (waitpid(pid, &status, 0) < 0)
      if (errno != EINTR) {
        ok = 0;
        break;
      }
  if (!ok || status || !size || memchr(result, 0, size)) {
    free(result);
    return NULL;
  }
  result[size] = 0;
  return result;
}
static void run_report(void) {
  free(report_text);
  free(report_delta);
  report_delta = NULL;
  report_top = 0;
  report_text = probe_command(-1);
  strcpy(
      report_status,
      report_text
          ? "This boot only. Save before changing settings in firmware."
          : "No probe available. Choose UEFI Desktop with the reader enabled.");
}
static void compare_report(const char *name) {
  int dir = folder_fd();
  if (dir < 0)
    return;
  struct stat st;
  int fd = -1;
  if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode))
    fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  close(dir);
  char *delta = NULL;
  if (fd >= 0) {
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
        st.st_size <= REPORT_LIMIT)
      delta = probe_command(fd);
    close(fd);
  }
  if (!delta) {
    strcpy(
        note,
        "Select a complete report with readings from the same board and BIOS.");
    return;
  }
  free(report_delta);
  report_delta = delta;
  report_top = 0;
  snprintf(report_status, sizeof report_status,
           "Compared with %.128s. Save report includes these changes.", name);
  finish_export(0);
}
static void save_report(void) {
  clear_export();
  FILE *f = open_memstream(&export_data, &export_length);
  if (!f)
    return;
  fputs(report_text, f);
  if (report_delta) {
    fputs("# Comparison    /    Before -> current boot\n", f);
    for (const char *s = report_delta; *s;) {
      const char *e = strchr(s, '\n');
      fprintf(f, "# %.*s\n", e ? (int)(e - s) : (int)strlen(s), s);
      if (!e)
        break;
      s = e + 1;
    }
  }
  int failed = ferror(f);
  if (fclose(f) || failed || !export_data || export_length > REPORT_LIMIT) {
    clear_export();
    strcpy(report_status, "Report too large or out of memory.");
    return;
  }
  pick_file(PICK_REPORT, report_delta ? "ReBit-after.txt" : "ReBit-before.txt");
}
static int report_rows(void) { return (wh - 305) / 25; }
static void report_view(int *hit) {
  int x = wx + 16, y = wy + 106, w = ww - 32;
  int bw = (w - 24) / 4;
  const char *names[] = {"Run probe", "Compare file", "Save report",
                         "Save inventory"};
  for (int i = 0; i < 4; i++) {
    int left = x + i * (bw + 8), enabled = i == 0 || i == 3 || report_text;
    if (hit) {
      if (enabled && inside(left, y, bw, 31))
        *hit = i == 3 ? B_INVENTORY : B_RUN + i;
    } else
      fw_button(left, y, bw, names[i], enabled, i == 2);
  }
  y += 45;
  int cap = report_rows(), h = cap * 25 + 44;
  if (!hit) {
    roundbox(x, y, w, h, 9, panel);
    fit(x + 14, y + 9, w - 32,
        report_delta ? "Changes    /    Before  >  This boot"
                     : "Firmware probe    /    Read only",
        mint, 16);
  }
  const char *s = report_delta ? report_delta : report_text;
  if (!s)
    s = "Start ReBit with the UEFI firmware reader.\n";
  else if (!report_delta)
    s = strchr(s, '\n') ? strchr(s, '\n') + 1 : s;
  int lines = 0;
  while (*s) {
    if (!report_delta && !strncmp(s, "# Readings", 10))
      break;
    const char *e = strchr(s, '\n');
    if (!e)
      e = s + strlen(s);
    if (!hit && lines >= report_top && lines < report_top + cap) {
      char linebuf[1100];
      if (!strncmp(s, "# ", 2))
        s += 2;
      snprintf(linebuf, sizeof linebuf, "%.*s", (int)(e - s), s);
      fit(x + 14, y + 38 + (lines - report_top) * 25, w - 28, linebuf,
          strstr(linebuf, "->") || strstr(linebuf, "Likely selector") ? mint
                                                                      : ink,
          15);
    }
    lines++;
    s = e + !!*e;
  }
  int last = lines > cap ? lines - cap : 0;
  if (report_top > last) {
    report_top = last;
    if (!hit)
      report_view(NULL);
    return;
  }
  y = wy + wh - 90;
  if (hit) {
    if (report_top && inside(x + w - 190, y, 90, 31))
      *hit = B_RPREV;
    if (report_top < last && inside(x + w - 94, y, 94, 31))
      *hit = B_RNEXT;
    return;
  }
  char range[90];
  snprintf(range, sizeof range, "%d - %d of %d    /    Scroll for details",
           report_top + 1, lines < report_top + cap ? lines : report_top + cap,
           lines);
  fit(x + 4, y + 4, w - 205, range, dim, 14);
  fw_button(x + w - 190, y, 90, "Previous", report_top > 0, 0);
  fw_button(x + w - 94, y, 94, "Next", report_top < last, 0);
}
