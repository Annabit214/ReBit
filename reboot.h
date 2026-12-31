// SPDX-License-Identifier: GPL-2.0-or-later
// Capture and compare the actual EFI load option, not a Linux disk number.
enum { R_LIST = 30000, R_LESS, R_MORE, R_ITEM };
typedef struct {
  int id;
  char name[172];
} RestartTarget;
static RestartTarget targets[133];
static int n_targets, picked, expanded, r_top;
static char stick[128];
static char restart_error[140];
static BootInfo restart_info;
static int restart_setup;
static int boot_data(unsigned id, unsigned char *data) {
  char key[12];
  snprintf(key, sizeof key, "Boot%04X", id & 65535);
  return efi_value(key, data, 16384);
}
static int active_entry(const unsigned char *p, int n, int *usb) {
  *usb = 0;
  if (n < 12 || !(p[0] & 1) || (p[1] & 31))
    return 0;
  int size = p[4] + 256 * p[5], i = 6;
  while (i + 1 < n && (p[i] || p[i + 1]))
    i += 2;
  i += 2;
  if (size < 4 || size > n - i)
    return 0;
  while (size >= 4) {
    int len = p[i + 2] + 256 * p[i + 3];
    if (len < 4 || len > size)
      return 0;
    if (p[i] == 3 && (p[i + 1] == 5 || p[i + 1] == 15 || p[i + 1] == 16))
      *usb = 1;
    if (p[i] == 127 && p[i + 1] == 255)
      return size == 4 && len == 4;
    i += len;
    size -= len;
  }
  return 0;
}
static int same_origin(unsigned id, const unsigned char *data, int n) {
  unsigned char saved[16384];
  uint16_t num;
  FILE *f = fopen("/run/boot-origin", "rb");
  if (!f)
    return 0;
  int ok = fread(&num, 2, 1, f) == 1 && num == id &&
           fread(saved, 1, n, f) == (size_t)n && fgetc(f) == EOF &&
           !ferror(f) && !memcmp(saved, data, n);
  fclose(f);
  return ok;
}
static void restart_open(void) {
  picked = r_top = expanded = 0;
  *restart_error = 0;
  n_targets = 1;
  targets[0] = (RestartTarget){-1, "Normal startup  /  firmware boot order"};
  restart_setup = fw_setup_state();
  int readable = bios_read(&restart_info);
  if (restart_setup == 1) {
    strcpy(targets[0].name, "BIOS setup already scheduled");
    return;
  }
  if (restart_setup == 0)
    targets[n_targets++] = (RestartTarget){-2, "BIOS / UEFI setup"};
  *stick = 0;
  if (access(EFI_ROOT, F_OK) == 0 && restart_setup != 1) {
    FILE *pipe = popen("/bin/rebit-usb check 2>>/run/rebit-efi.log", "r");
    if (pipe) {
      int ok = fgets(stick, sizeof stick, pipe) && strchr(stick, '\n');
      if (pclose(pipe) || !ok)
        *stick = 0;
      stick[strcspn(stick, "\n")] = 0;
    }
  }
  // A boot-menu launch can leave BootCurrent outside BootOrder.
  uint16_t cur;
  if (efi_value("BootCurrent", &cur, 2) == 2) {
    int listed = 0;
    for (int j = 0; readable && j < restart_info.count; j++)
      listed |= restart_info.order[j] == cur;
    unsigned char data[16384];
    int usb;
    int n = boot_data(cur, data);
    if (readable && !listed && active_entry(data, n, &usb) && usb &&
        same_origin(cur, data, n)) {
      if (!restart_info.has_next)
        picked = n_targets;
      targets[n_targets++] =
          (RestartTarget){cur, "ReBit USB   /   Current USB boot entry"};
    }
  }
  if (!readable && !*stick)
    return;
  if (restart_info.has_next)
    snprintf(targets[0].name, sizeof targets[0].name,
             "Keep scheduled boot  /  %04X", restart_info.next);
  for (int i = 0; readable && i < restart_info.count; i++) {
    unsigned char data[16384];
    int id = restart_info.order[i], usb;
    int n = boot_data(id, data);
    if (!active_entry(data, n, &usb))
      continue;
    int origin = restart_info.has_current && restart_info.current == id &&
                 same_origin(id, data, n);
    if (origin && usb && !restart_info.has_next)
      picked = n_targets;
    RestartTarget *r = targets + n_targets++;
    r->id = id;
    snprintf(r->name, sizeof r->name, "%s%04X    %s",
             origin ? (usb ? "ReBit USB   /   " : "Current boot   /   ") : "",
             id, restart_info.title[i]);
  }
  if (*stick && (!picked || restart_info.has_next)) {
    RestartTarget *t = targets + n_targets++;
    t->id = -3;
    snprintf(t->name, sizeof t->name, "ReBit USB   /   %.8s   /   EFI loader",
             stick);
  }
}
static int restart_prepare(void) {
  int id = targets[picked].id;
  if (id == -1)
    return 1;
  BootInfo current;
  if (fw_setup_state() != restart_setup ||
      (id >= 0 && (!bios_read(&current) ||
                   memcmp(&current, &restart_info, sizeof current)))) {
    strcpy(restart_error, "Boot options changed. Cancel and reopen Reboot.");
    return 0;
  }
  if (id == -3) {
    if (*stick && dm_tool((char *[]){"/bin/rebit-usb", "next", stick, NULL}, 0))
      return 1;
    strcpy(restart_error,
           "USB boot failed. See /run/rebit-efi.log or use F11.");
    return 0;
  }
  if (id == -2) {
    if (fw_setup(1))
      return 1;
  } else {
    unsigned char data[16384];
    int usb, n = boot_data(id, data);
    if (!active_entry(data, n, &usb) ||
        (current.has_current && current.current == id &&
         !same_origin(id, data, n))) {
      strcpy(restart_error,
             "Boot entry unavailable or changed. Choose another target.");
      return 0;
    }
    uint16_t next;
    char num[8];
    snprintf(num, sizeof num, "%04X", id & 65535);
    if ((current.has_next && current.next == id) ||
        (dm_tool((char *[]){"/usr/sbin/efibootmgr", "-n", num, NULL}, 0) &&
         efi_value("BootNext", &next, 2) == 2 && next == id))
      return 1;
  }
  strcpy(restart_error, "Request unverified. Check BIOS before restarting.");
  return 0;
}
static void restart_scroll(int delta) {
  r_top = clamp(r_top + delta, 0, n_targets > 6 ? n_targets - 6 : 0);
}
static int restart_box(int draw_it) {
  int x = width / 2 - 263, y = height / 2 - (expanded ? 208 : 116);
  if (draw_it) {
    roundbox(x - 1, y - 1, 528, expanded ? 418 : 234, 13, dim);
    roundbox(x, y, 526, expanded ? 416 : 232, 13, panel);
    text(x + 22, y + 12, "Reboot", 21, ink, 0);
    text(x + 22, y + 49, "Next startup", 15, dim, 0);
    roundbox(x + 21, y + 76, 484, 38, 6, 0x25425b);
    fit(x + 32, y + 83, 440, targets[picked].name, mint, 16);
    text(x + 483, y + 82, expanded ? "^" : "v", 16, ink, 1);
  }
  if (!draw_it && inside(x + 21, y + 76, 484, 38))
    return R_LIST;
  if (expanded) {
    for (int i = 0; i < 6 && r_top + i < n_targets; i++) {
      int top = y + 120 + i * 38, j = r_top + i;
      if (draw_it) {
        roundbox(x + 21, top, 484, 35, 5,
                 inside(x + 21, top, 484, 35) || picked == j ? 0x21475a : bg);
        fit(x + 32, top + 6, 460, targets[j].name, j == picked ? mint : ink,
            15);
      } else if (inside(x + 21, top, 484, 35))
        return R_ITEM + j;
    }
    if (draw_it) {
      fw_button(x + 21, y + 366, 98, "Previous", r_top > 0, 0);
      fw_button(x + 130, y + 366, 94, "Next", r_top + 6 < n_targets, 0);
      button(CANCEL, x + 374, y + 363, 131, "Cancel", ink);
    } else if (inside(x + 21, y + 366, 98, 31))
      return R_LESS;
    else if (inside(x + 130, y + 366, 94, 31))
      return R_MORE;
    else if (inside(x + 374, y + 363, 131, 36))
      return CANCEL;
  } else if (draw_it) {
    const char *hint =
        *restart_error ? restart_error
        : targets[picked].id == -3
            ? "Adds or reuses an EFI entry. Boot order stays unchanged."
        : targets[picked].id == -2
            ? "Opens setup only. No tuning drafts are transferred."
        : targets[picked].id >= 0
            ? "One boot only. Reconnect the drive in the same port."
            : "Use existing firmware settings. No boot changes.";
    fit(x + 22, y + 122, 483, hint, *restart_error ? 0xffad9c : dim, 14);
    fit(x + 22, y + 146, 483,
        review_count() ? "Unsaved BIOS plans will be lost."
                       : "Save work first. All windows will close.",
        0xffcd97, 14);
    button(CANCEL, x + 229, y + 180, 125, "Cancel", ink);
    button(OK, x + 371, y + 180, 132, "Reboot", mint);
  } else if (inside(x + 229, y + 180, 125, 36))
    return CANCEL;
  else if (inside(x + 371, y + 180, 132, 36))
    return OK;
  return -1;
}
static void restart_action(int id) {
  if (id == R_LIST) {
    expanded = !expanded;
    r_top = picked;
    restart_scroll(0);
  }
  if (id == R_LESS || id == R_MORE)
    restart_scroll(id == R_MORE ? 6 : -6);
  if (id >= R_ITEM && id < R_ITEM + n_targets) {
    picked = id - R_ITEM;
    expanded = 0;
    *restart_error = 0;
  }
  focus = CANCEL;
}
