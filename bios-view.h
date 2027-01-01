// SPDX-License-Identifier: GPL-2.0-or-later
static void fw_button(int x, int y, int w, const char *label, int enabled,
                      int primary) {
  unsigned base = enabled ? (primary ? mint : 0x263b53) : panel;
  if (enabled && inside(x, y, w, 31))
    base = primary ? 0x96ffe1 : 0x395775;
  roundbox(x, y, w, 31, 6, base);
  text(x + w / 2, y + 3, label, 15,
       !enabled  ? 0x8698ae
       : primary ? bg
                 : ink,
       1);
}
static void fw_row(int y, int index, const char *name, const char *value,
                   int active) {
  int x = wx + 16, split = ww * 57 / 100;
  roundbox(x, y, ww - 32, row_height() - 3, 5,
           active      ? 0x21475a
           : index % 2 ? 0x142133
                       : 0x192a3d);
  if (active)
    box(x, y + 4, 3, row_height() - 11, mint);
  fit(x + 14, y + 5, split - 32, name, ink, fw_font());
  fit(x + split, y + 5, ww - 50 - split, value, active ? mint : 0xafd4f8,
      fw_font());
}
static void board_mark(int x, int y) {
  roundbox(x, y, 60, 60, 10, 0x285469);
  roundbox(x + 6, y + 6, 48, 48, 5, 0x142f40);
  for (int i = 0; i < 3; i++) {
    box(x + 14 + i * 7, y + 9, 3, 30, mint);
    box(x + 14 + i * 7, y + 44, 3, 7, mint);
  }
  box(x + 11, y + 14, 24, 24, mint);
  box(x + 14, y + 17, 18, 18, 0x154155);
  for (int i = 0; i < 2; i++)
    box(x + 40 + i * 6, y + 12, 3, 24, 0xb6defa);
  box(x + 10, y + 40, 40, 3, mint);
  box(x + 33, y + 46, 17, 3, dim);
}
static void fw_boot(void) {
  char buf[256], a[10] = "-", b[10] = "-";
  if (firmware.has_current)
    snprintf(a, 10, "%04X", firmware.current);
  if (firmware.has_next)
    snprintf(b, 10, "%04X", firmware.next);
  snprintf(buf, sizeof buf, "Current   %s      /      Next   %s", a, b);
  int right = wx + ww, y = wy + 108;
  fit(wx + 20, y + 4, ww - 390, buf, ink, 15);
  text(right - 350, y + 4, "Wait (s)", 14, dim, 0);
  fw_button(right - 274, y, 36, "-", timeout_now >= 0 && timeout_edit > 0, 0);
  snprintf(buf, sizeof buf, "%d", timeout_edit);
  text(right - 202, y + 4, timeout_now >= 0 ? buf : "-", 16, ink, 1);
  fw_button(right - 166, y, 36, "+", timeout_now >= 0 && timeout_edit < 60, 0);
  fw_button(right - 120, y, 102, "Set wait", bios_allowed(B_TIMEOUT), 0);
  for (int i = 0; i < bios_rows() && btop + i < working.count; i++) {
    int k = i + btop, top = wy + 152 + i * row_height();
    roundbox(wx + 16, top, ww - 32, row_height() - 3, 6,
             k == bsel ? 0x244b5e : panel);
    if (k == bsel)
      box(wx + 16, top + 3, 4, row_height() - 9, mint);
    snprintf(buf, sizeof buf, "%02d", k + 1);
    text(wx + 36, top + 5, buf, 16, mint, 0);
    fit(wx + 84, top + 5, ww - 305,
        *working.title[k] ? working.title[k] : "Unnamed entry", ink, fw_font());
    unsigned id = working.order[k];
    snprintf(buf, sizeof buf, "%s%s   %04X",
             firmware.has_current && id == firmware.current ? "Current " : "",
             firmware.has_next && id == firmware.next ? "Next" : "", id);
    fit(right - 204, top + 5, 175, buf, dim, 15);
  }
  if (!working.count)
    fit(wx + 26, wy + 170, ww - 60, bstatus, ink, fw_font());
  const char *labels[] = {"Move up", "Move down", "Apply order", "Boot next",
                          "Clear next"};
  int w = (ww - 32) / 5;
  for (int i = 0; i < 5; i++)
    fw_button(wx + 16 + i * w, wy + wh - 85, w - 5, labels[i],
              bios_allowed(B_UP + i), i == 2);
}
static void fw_list(void) {
  int monitor = btab == MONITOR, count = monitor ? sensor_count : option_count;
  int top = monitor ? mon_top : fw_top, right = wx + ww, y = wy + wh - 85;
  char buf[300];
  snprintf(buf, sizeof buf, "%s    /    %d %s%s",
           monitor ? "Hardware monitor" : "Firmware settings", count,
           monitor ? "sensors" : "options",
           fw_overflow && !monitor ? " (partial list)" : "");
  if (monitor && count)
    snprintf(buf, sizeof buf, "%d sensors    /    Page %d of %d", count,
             1 + top / fw_rows(), 1 + (count - 1) / fw_rows());
  fit(wx + 22, wy + 101, ww - 44, buf, mint, 16);
  int x = wx + 16, w = ww - 32, split = w * 45 / 100;
  if (monitor) {
    int tile = (w - 10) / 2;
    for (int i = 0; i < fw_rows() && top + i < count; i++) {
      FwSensor *sensor = sensors_fw + top + i;
      int left = x + i % 2 * (tile + 10), yy = wy + 134 + i / 2 * 78;
      roundbox(left, yy, tile, 70, 9, panel);
      fit(left + 16, yy + 6, tile - 32, sensor->label, dim, 14);
      fit(left + 16, yy + 30, tile - 32, sensor->value, mint, 21);
    }
  } else if (count) {
    for (int i = 0; i < fw_rows() && top + i < count; i++) {
      FwOption *o = options_fw + top + i;
      int yy = wy + 134 + i * row_height(), selected = top + i == fw_index;
      roundbox(x, yy, split - 9, row_height() - 3, 6,
               selected                                 ? 0x204558
               : inside(x, yy, split - 9, row_height()) ? 0x223448
                                                        : panel);
      roundbox(x + 10, yy + row_height() / 2 - 5, 7, 7, 3,
               o->editable ? mint : dim);
      fit(x + 26, yy + 5, split - 43, o->name, selected ? mint : ink, 15);
    }
    FwOption *o = options_fw + fw_index;
    int left = x + split, yy = wy + 134, pw = w - split;
    roundbox(left, yy, pw, wh - 228, 9, panel);
    fit(left + 16, yy + 10, pw - 32, o->name, ink, 18);
    fit(left + 16, yy + 39, pw - 32, o->provider, dim, 14);
    box(left + 15, yy + 74, pw - 30, 1, 0x30425b);
    fit(left + 16, yy + 87, pw - 32, "Current value", dim, 14);
    fit(left + 16, yy + 110, pw - 32, o->value, mint, 18);
    fit(left + 16, yy + 156, pw - 32,
        o->editable ? "Available choices" : "Read only", dim, 14);
    if (wh > 450 && o->editable)
      fit(left + 16, yy + 181, pw - 32, o->choices, ink, 15);
    if (wh > 514 && fw_pick >= 0) {
      fit(left + 16, yy + 224, pw - 32, "Selected value", dim, 14);
      fit(left + 16, yy + 249, pw - 32, fw_new, 0xffcd97, 18);
    }
  }
  if (!count && !monitor) {
    fit(wx + 22, wy + 140, ww - 44, board, ink, 19);
    fit(wx + 22, wy + 170, ww - 44,
        "No Linux settings driver. Explore readings or open firmware setup.",
        dim, 15);
    int stored = 0, live = 0;
    for (int i = 0; i < cat_count; i++) {
      if (!strcmp(catalog[i].value, "Unknown"))
        continue;
      stored += catalog[i].kind == 'I' || catalog[i].kind == 'L';
      live += catalog[i].kind == 'P';
    }
    for (int j = 0; j < 3; j++) {
      int yy = wy + 205 + j * 58;
      roundbox(wx + 22, yy, ww - 44, 49, 8,
               inside(wx + 22, yy, ww - 44, 49) ? 0x245266 : 0x19374c);
      fit(wx + 37, yy + 13, ww - 250,
          j == 0   ? "Stored values"
          : j == 1 ? "Preboot"
                   : "Setup options",
          ink, 16);
      snprintf(buf, sizeof buf, "%d known", j ? live : stored);
      fit(wx + ww - 190, yy + 14, 135, j == 2 ? "Motherboard" : buf, mint, 15);
      text(wx + ww - 47, yy + 14, ">", 16, mint, 0);
    }
    return;
  }
  if (!count) {
    fit(wx + 22, wy + 157, ww - 44,
        monitor ? "No supported temperature or fan sensors reported."
                : "No board settings were exposed to Linux.",
        ink, fw_font());
    fit(wx + 22, wy + 197, ww - 44,
        "Use the Setup tab to enter the motherboard's own menus.", dim, 16);
    return;
  }
  if (monitor) {
    fit(wx + 22, y + 4, ww - 265, "Read only    /    Updates every 3 seconds",
        dim, 15);
    fw_button(right - 228, y, 104, "Previous", top > 0, 0);
    fw_button(right - 118, y, 102, "Next", top + fw_rows() < count, 0);
  } else {
    FwOption *o = options_fw + fw_index;
    snprintf(buf, sizeof buf, "%s   %s",
             !o->editable  ? "Read only"
             : fw_pick < 0 ? "Current"
                           : "Proposed",
             fw_pick < 0 ? o->value : fw_new);
    fit(wx + 22, y + 4, ww - 370, buf, ink, 16);
    fw_button(right - 338, y, 104, "Previous", o->editable, 0);
    fw_button(right - 228, y, 104, "Next", o->editable, 0);
    fw_button(right - 118, y, 102, "Stage", bios_allowed(B_OPTION), 1);
  }
}
static void fw_native(void) {
  int x = wx + 18, y = wy + 108, w = ww - 36;
  roundbox(x, y, w, wh - 218, 10, panel);
  fit(x + 18, y + 16, w - 38, "Motherboard setup", ink, 22);
  fit(x + 18, y + 58, w - 36,
      "Use the manufacturer's menus for settings the OS cannot change.", ink,
      16);
  fit(x + 18, y + 89, w - 36,
      "Opening setup never transfers manual drafts. Enter and save each change "
      "there.",
      dim, 16);
  int msi = strcasestr(maker, "micro-star") || strcasestr(board, "MS-7C51");
  int gigabyte = strcasestr(maker, "gigabyte") != NULL;
  fit(x + 18, y + 129, w - 36,
      msi ? "MSI    /    F11 > UEFI USB > MSI A-XMP or Fan page. Delete for "
            "full setup."
      : gigabyte
          ? "Manual entry    /    Press Delete during startup."
          : "Manual entry    /    Use your board's setup key during startup.",
      mint, 16);
  if (wh >= 492)
    fit(x + 18, y + 175, w - 36,
        "Save your work before restarting. ReBit will not restart "
        "automatically.",
        ink, 16);
  if (wh >= 545 && gigabyte)
    fit(x + 18, y + 217, w - 36,
        "Gigabyte    /    F2 switches between Easy and Advanced mode in setup.",
        dim, 16);
  fw_button(wx + 20, wy + wh - 92, 289,
            setup_state == 1 ? "Cancel setup request"
                             : "Enter setup on next restart",
            bios_allowed(B_SETUP), 1);
  fit(wx + 330, wy + wh - 88, ww - 354,
      setup_state < 0 ? "Manual entry only"
      : setup_state   ? "Scheduled"
                      : "Available",
      ink, 16);
}
static void bios_draw(void) {
  int side = nav_width();
  nav_view(1);
  wx += side;
  ww -= side;
  fit(wx + 19, wy + 54, ww - 162, titles[btab], ink, 23);
  if (btab != REVIEW) {
    char pill[48];
    snprintf(pill, sizeof pill, "%d staged", review_count());
    fw_button(wx + ww - 129, wy + 55, 110, pill, 1, review_count() > 0);
  }
  box(wx + 16, wy + 94, ww - 32, 1, 0x24374a);
  if (btab == REPORTS) {
    report_view(NULL);
    fit(wx + 20, wy + wh - 39, ww - 40, report_status, dim, 14);
    wx -= side;
    ww += side;
    return;
  }
  if (btab == OVERVIEW)
    home_view(1);
  else if (btab == BOOT_LIST)
    fw_boot();
  else if (btab == MEMORY || btab == COOLING || btab == REVIEW)
    tune_view(NULL);
  else if (browsing())
    cat_draw();
  else if (btab == SETUP)
    fw_native();
  else
    fw_list();
  const char *status = bstatus;
  if (!strncmp(bstatus, "Could not", 9))
    status = bstatus;
  else if (bios_changed() && btab != BOOT_LIST)
    status = "Boot order staged. Apply or reset in Boot before other changes.";
  else if ((btab == MEMORY || btab == COOLING || btab == REVIEW ||
            btab == ADVANCED) &&
           *tune_msg)
    status = tune_msg;
  else if (btab == MEMORY)
    status =
        xpick == 1 ? "Profile 1 uses the kit's first preset for speed, timings "
                     "and voltage."
        : xpick == 2
            ? "Profile 2 is an alternate preset, if present. It may be slower."
            : "Profiles 1 and 2 are RAM presets. Disabled uses firmware "
              "defaults.";
  else if (btab == COOLING)
    status =
        curve_read && !baseline_temp[0] ? "P1 reports 0 C. Its threshold is "
                                          "fixed. Verify the curve in firmware."
        : driver_curve
            ? "Use driver choices to start cooling earlier or raise duty."
            : "Use the firmware monitor to verify fan speed after changes.";
  else if (btab == REVIEW)
    status = guide_waiting
                 ? "Request queued. Restart to this USB and choose Desktop."
             : direct_review()
                 ? "Confirm in ReBit on restart. Check setup after a cold boot."
             : xmanual || fmanual ? "Save targets to USB. Enter values in "
                                    "setup, then compare in Reports."
                                  : "Check each change before applying.";
  else if (browsing())
    status = cat_footer;
  else if (btab == OVERVIEW || btab == MONITOR)
    status = "Left / Right   Switch sections      Up / Down   Select or scroll";
  else if (btab == ADVANCED && option_count && !fw_pending)
    status = "Choose an option, then use Previous or Next to preview a value.";
  else if (btab == ADVANCED && fw_pending)
    status = "A motherboard change is pending restart.";
  else if (btab == ADVANCED && !option_count)
    status = "Run rebit-bios probe for live profile and fan diagnostics.";
  else if (btab == SETUP && strncmp(bstatus, "Could not", 9))
    status = "This changes the next startup only. Restart separately.";
  int show_chip = (browsing() && btab != PREBOOT_TAB) || btab == OVERVIEW;
  if (show_chip) {
    fw_button(wx + ww - 250, wy + wh - 42, 116,
              probe_pid ? "Reading..." : "Read chip", bios_allowed(B_CHIP), 0);
    if (*probe_status)
      status = probe_status;
  }
  fit(wx + 20, wy + wh - 39, ww - (show_chip ? 278 : 162), status, dim, 14);
  fw_button(wx + ww - 126, wy + wh - 42, 108,
            bios_changed() ? "Reset order" : "Refresh", 1, 0);
  wx -= side;
  ww += side;
}
