// SPDX-License-Identifier: GPL-2.0-or-later
// Inspect EFI global variables, but delegate writes to efibootmgr.
enum {
  B_REFRESH = 11000,
  B_UP,
  B_DOWN,
  B_ORDER,
  B_NEXT,
  B_CLEAR,
  B_OK,
  B_CANCEL,
  B_ROW = 11100
};
typedef struct {
  unsigned short order[128], next, current;
  int count, has_next, has_current;
  char title[128][100];
} BootInfo;
static BootInfo firmware, working;
static int bsel, btop, bconfirm, show_board;
static char bstatus[200], btoken[12], vendor[90], version[90], board[90],
    date_bios[60];
static void bios_field(char *name, char *out, size_t len) {
  char path[150];
  snprintf(path, sizeof path, "/sys/class/dmi/id/%s", name);
  FILE *f = fopen(path, "r");
  if (!f || !fgets(out, len, f))
    snprintf(out, len, "Unknown");
  if (f)
    fclose(f);
  out[strcspn(out, "\r\n")] = 0;
}
static int efi_value(const char *key, void *out, size_t limit) {
  char path[200];
  snprintf(path, sizeof path,
           "/sys/firmware/efi/efivars/%s-8be4df61-93ca-11d2-aa0d-00e098032b8c",
           key);
  FILE *f = fopen(path, "rb");
  if (!f)
    return -1;
  unsigned attr;
  int n = -1;
  if (fread(&attr, 4, 1, f) == 1) {
    n = fread(out, 1, limit, f);
    if (fgetc(f) != EOF || ferror(f))
      n = -1;
  }
  fclose(f);
  return n;
}
static int bios_read(BootInfo *info) {
  memset(info, 0, sizeof *info);
  int n = efi_value("BootOrder", info->order, sizeof info->order);
  if (n <= 0 || n % 2)
    return 0;
  info->count = n / 2;
  info->has_next = efi_value("BootNext", &info->next, 2) == 2;
  info->has_current = efi_value("BootCurrent", &info->current, 2) == 2;
  for (int i = 0; i < info->count; i++) {
    for (int j = 0; j < i; j++)
      if (info->order[i] == info->order[j])
        return 0;
    char key[16];
    snprintf(key, sizeof key, "Boot%04X", info->order[i]);
    unsigned char data[16384];
    n = efi_value(key, data, sizeof data);
    if (n < 8)
      return 0;
    int j = 6;
    for (; j + 1 < n && (data[j] || data[j + 1]); j += 2) {
      int k = (j - 6) / 2;
      if (k < 98)
        info->title[i][k] =
            !data[j + 1] && data[j] >= 32 && data[j] < 127 ? data[j] : '?';
    }
    if (j + 1 >= n)
      return 0;
  }
  return 1;
}
static void bios_load(void) {
  bsel = btop = bconfirm = 0;
  bios_field("bios_vendor", vendor, sizeof vendor);
  bios_field("bios_version", version, sizeof version);
  bios_field("board_name", board, sizeof board);
  bios_field("bios_date", date_bios, sizeof date_bios);
  if (!bios_read(&firmware)) {
    memset(&firmware, 0, sizeof firmware);
    strcpy(bstatus,
           access("/sys/firmware/efi", F_OK)
               ? "Legacy boot. Start ReBit in UEFI mode to edit entries."
               : "Cannot safely read the full boot order. See efibootmgr.");
  } else
    strcpy(bstatus,
           "Select a boot entry. Arrows stage changes until Apply order.");
  working = firmware;
}
static int bios_rows(void) { return (wh - 198) / 31; }
static void bios_select(int index) {
  if (!working.count)
    return;
  bsel = clamp(index, 0, working.count - 1);
  btop = clamp(btop, bsel - bios_rows() + 1, bsel);
}
static int bios_changed(void) {
  return memcmp(firmware.order, working.order, sizeof working.order) != 0;
}
static int bios_allowed(int id) {
  if (id == B_REFRESH)
    return 1;
  if (!working.count)
    return 0;
  if (id == B_UP)
    return bsel > 0;
  if (id == B_DOWN)
    return bsel + 1 < working.count;
  if (id == B_ORDER)
    return bios_changed();
  if (id == B_CLEAR)
    return firmware.has_next && !bios_changed();
  return id == B_NEXT && !bios_changed();
}
static void bios_commit(void) {
  BootInfo check;
  if (!bios_read(&check) || memcmp(&check, &firmware, sizeof check)) {
    bios_load();
    strcpy(bstatus, "Firmware changed. Review again.");
    return;
  }
  char arg[650] = {0};
  int mode = bconfirm;
  if (mode == B_ORDER) {
    for (int i = 0; i < working.count; i++)
      snprintf(arg + strlen(arg), sizeof arg - strlen(arg), "%s%04X",
               i ? "," : "", working.order[i]);
  } else
    snprintf(arg, sizeof arg, "%04X", working.order[bsel]);
  int ok = dm_tool((char *[]){"/usr/sbin/efibootmgr",
                              mode == B_ORDER  ? "-o"
                              : mode == B_NEXT ? "-n"
                                               : "-N",
                              mode == B_CLEAR ? NULL : arg, NULL},
                   0);
  unsigned target = working.order[bsel];
  BootInfo staged = working;
  bios_load();
  ok = ok && firmware.count &&
       (mode == B_ORDER
            ? !memcmp(staged.order, firmware.order, sizeof staged.order)
        : mode == B_CLEAR ? !firmware.has_next
                          : firmware.has_next && firmware.next == target);
  strcpy(bstatus,
         ok ? "UEFI change verified."
            : "Could not verify change. Inspect efibootmgr before retrying.");
}
static void bios_action(int id) {
  if (bconfirm) {
    if (id == B_CANCEL)
      bconfirm = 0;
    else if (id == B_OK && !strcmp(btoken, "UEFI"))
      bios_commit();
    return;
  }
  if (id >= B_ROW) {
    bios_select(id - B_ROW);
    return;
  }
  if (!bios_allowed(id))
    return;
  if (id == B_REFRESH) {
    bios_load();
    return;
  }
  if (id == B_UP || id == B_DOWN) {
    int j = bsel + (id == B_UP ? -1 : 1);
    unsigned short tmp = working.order[bsel];
    working.order[bsel] = working.order[j];
    working.order[j] = tmp;
    char t[100];
    memcpy(t, working.title[bsel], 100);
    memcpy(working.title[bsel], working.title[j], 100);
    memcpy(working.title[j], t, 100);
    bios_select(j);
    strcpy(bstatus,
           bios_changed()
               ? "Order staged. Apply or reset before setting next boot."
               : "Original order restored.");
  } else {
    bconfirm = id;
    *btoken = 0;
  }
}
static int bios_hit(void) {
  int x = mx - wx, y = my - wy;
  if (bconfirm) {
    if (inside(width / 2 - 10, height / 2 + 40, 100, 29))
      return B_CANCEL;
    if (inside(width / 2 + 100, height / 2 + 40, 116, 29))
      return B_OK;
    return -1;
  }
  if (y >= 50 && y < 79 && x >= ww - 116)
    return B_REFRESH;
  if (y >= 121 && y < 121 + 31 * bios_rows() &&
      btop + (y - 121) / 31 < working.count)
    return B_ROW + btop + (y - 121) / 31;
  if (y >= wh - 70 && y < wh - 41 && x >= 14 && x < ww - 14)
    return B_UP + (x - 14) * 5 / (ww - 28);
  return -1;
}
static void bios_key(char *buf, int n) {
  if (!bconfirm) {
    if (matches(buf, n, "\033[A"))
      bios_select(bsel - 1);
    if (matches(buf, n, "\033[B"))
      bios_select(bsel + 1);
    return;
  }
  for (int i = 0; i < n; i++) {
    size_t len = strlen(btoken);
    if (buf[i] == 27) {
      bconfirm = 0;
      return;
    }
    if (buf[i] == 13) {
      bios_action(B_OK);
      return;
    }
    if (buf[i] == 127 || buf[i] == 8) {
      if (len)
        btoken[len - 1] = 0;
    } else if (isalpha((unsigned char)buf[i]) && len < 10) {
      btoken[len] = toupper((unsigned char)buf[i]);
      btoken[len + 1] = 0;
    }
  }
}
static void bios_draw(void) {
  char buf[360];
  snprintf(buf, sizeof buf, "%s   /   %s   /   %s", vendor, version,
           show_board ? board : date_bios);
  fit(wx + 18, wy + 53, ww - 150, buf, ink, 15);
  d_button(wx + ww - 116, wy + 50, 99, bios_changed() ? "Reset" : "Refresh",
           dim, 1);
  char current_id[9] = "-", next_id[9] = "-";
  if (firmware.has_current)
    snprintf(current_id, 9, "%04X", firmware.current);
  if (firmware.has_next)
    snprintf(next_id, 9, "%04X", firmware.next);
  snprintf(buf, sizeof buf,
           "UEFI boot order     /     Current %s     /     Next %s", current_id,
           next_id);
  fit(wx + 18, wy + 88, ww - 40, buf, mint, 14);
  for (int j = 0; j < bios_rows() && j + btop < working.count; j++) {
    int i = btop + j, y = wy + 121 + j * 31;
    if (i == bsel || inside(wx + 14, y, ww - 28, 29))
      roundbox(wx + 14, y, ww - 28, 29, 5, i == bsel ? 0x244457 : panel);
    snprintf(buf, sizeof buf, "%02d     %04X     %s", i + 1, working.order[i],
             working.title[i]);
    fit(wx + 22, y + 3, ww - 45, buf, ink, 14);
  }
  const char *labels[] = {"Up", "Down", "Apply order", "Boot next",
                          "Clear next"};
  int w = (ww - 28) / 5;
  for (int i = 0; i < 5; i++)
    d_button(wx + 14 + w * i, wy + wh - 70, w - 4, labels[i],
             i == 2 ? mint : ink, bios_allowed(B_UP + i));
  fit(wx + 16, wy + wh - 35, ww - 32, bstatus, dim, 13);
}
static void bios_prompt(void) {
  int x = width / 2 - 238, y = height / 2 - 90;
  roundbox(x - 1, y - 1, 478, 182, 11, dim);
  roundbox(x, y, 476, 180, 11, panel);
  char buf[128];
  if (bconfirm == B_ORDER)
    snprintf(buf, sizeof buf, "Save order with %04X first?", working.order[0]);
  else if (bconfirm == B_CLEAR)
    strcpy(buf, "Clear the one-time boot selection?");
  else
    snprintf(buf, sizeof buf, "Boot %04X once on next startup?",
             working.order[bsel]);
  text(x + 20, y + 10, buf, 18, ink, 0);
  text(x + 20, y + 44, "Writes firmware settings. Type UEFI to confirm.", 14,
       0xffbd84, 0);
  roundbox(x + 20, y + 79, 430, 30, 5, bg);
  input_text(x + 29, y + 82, 405, btoken);
  d_button(x + 228, y + 130, 100, "Cancel", ink, 1);
  d_button(x + 338, y + 130, 116, "Apply", mint, !strcmp(btoken, "UEFI"));
}
