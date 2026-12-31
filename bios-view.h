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
static void fw_overview(void) {
  int x = wx + 16, y = wy + 105, w = ww - 32;
  int compact = wh < 510;
  int hero = compact ? 68 : 94;
  roundbox(x, y, w, hero, 10, 0x18384c);
  if (!compact)
    board_mark(x + 18, y + 17);
  int start = compact ? 16 : 96;
  fit(x + start, y + (compact ? 7 : 17), w - start - 135, board, ink,
      compact ? 20 : 24);
  fit(x + start, y + (compact ? 35 : 52), w - start - 135, maker, 0xa7d8e5, 15);
  roundbox(x + w - 117, y + hero / 2 - 16, 98, 32, 6, 0x102b3e);
  text(x + w - 68, y + hero / 2 - 12, uefi_fw ? "UEFI" : "Legacy", 16, mint, 1);
  y += hero + 10;
  int last = wy + wh - 99;
  int rh = (last - y) / 4;
  char buf[270];
  snprintf(buf, sizeof buf, "%s    /    %s", version, date_bios);
  const char *labels[] = {"Firmware", "BIOS version", "Processor", "Memory"};
  const char *values[] = {vendor, buf, cpu_fw, memory_fw};
  for (int i = 0; i < 4; i++) {
    int top = y + i * rh;
    roundbox(x, top, w, rh - 3, 5, i % 2 ? 0x142133 : panel);
    fit(x + 15, top + (rh - 26) / 2, 124, labels[i], dim, 15);
    fit(x + 148, top + (rh - 26) / 2, w - 162, values[i], ink, fw_font());
  }
  y = wy + wh - 89;
  snprintf(buf, sizeof buf, "Secure Boot  %s    /    %s", secure_fw, tpm_fw);
  fit(x + 4, y + 4, w - 236, buf, ink, 15);
  fw_button(wx + ww - 238, y, 220, "Motherboard setup", 1, 0);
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
  fit(wx + 22, wy + 101, ww - 44, buf, mint, 16);
  for (int i = 0; i < fw_rows() && top + i < count; i++) {
    int j = top + i;
    const char *name = monitor ? sensors_fw[j].label : options_fw[j].name;
    const char *value = monitor ? sensors_fw[j].value : options_fw[j].value;
    fw_row(wy + 134 + i * row_height(), j, name, value,
           !monitor && j == fw_index);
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
      "These can include memory profiles, CPU tuning and fan curves.", dim, 16);
  int msi = strcasestr(maker, "micro-star") || strcasestr(board, "MS-7C51");
  int gigabyte = strcasestr(maker, "gigabyte") != NULL;
  fit(x + 18, y + 129, w - 36,
      msi ? "MSI    /    Delete for setup. F11 for the UEFI USB entry."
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
  char review[32];
  snprintf(review, sizeof review, "Review %d", review_count());
  const char *tabs[] = {"Overview", "Monitor", "Boot",    "Advanced",  "Tune",
                        review,     "Values",  "Preboot", "Truncated", "Setup"};
  int w = (ww - 32) / TAB_COUNT;
  if (w < 78) {
    tabs[ADVANCED] = "Board";
    tabs[TRUNCATED] = "Other";
    tabs[OVERVIEW] = "Info";
    tabs[MONITOR] = "Stats";
    tabs[REVIEW] = "Review";
  }
  for (int i = 0; i < TAB_COUNT; i++) {
    int x = wx + 16 + w * i, y = wy + 52;
    roundbox(x, y, w - 4, 39, 6,
             i == btab                 ? 0x21485c
             : inside(x, y, w - 4, 39) ? 0x24384f
                                       : panel);
    text(x + w / 2 - 2, y + 7, tabs[i],
         w < 83    ? 12
         : w < 104 ? 13
                   : fw_font(),
         i == btab ? mint : ink, 1);
    if (i == btab)
      box(x + 12, y + 36, w - 28, 3, mint);
  }
  if (btab == OVERVIEW)
    fw_overview();
  else if (btab == BOOT_LIST)
    fw_boot();
  else if (btab == TUNE || btab == REVIEW)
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
  else if ((btab == TUNE || btab == REVIEW || btab == ADVANCED) && *tune_msg)
    status = tune_msg;
  else if (btab == TUNE)
    status =
        driver_curve
            ? "Choose a point and raise its speed. Stage before reviewing."
            : "Manual curves are drafts only. Apply requires driver support.";
  else if (btab == REVIEW)
    status = xmanual || fmanual
                 ? "Remove manual plans to enable driver writes. Use Setup for "
                   "manual changes."
                 : "Check each change. Memory profiles can prevent startup.";
  else if (btab == IMAGE_TAB && *comparison)
    status = comparison;
  else if (btab == PREBOOT_TAB)
    status = preboot_summary;
  else if (browsing())
    status =
        btab == IMAGE_TAB
            ? "Stored values may be inactive. Type to find. Esc clears."
            : "Read only. Other records and variable metadata. Esc clears.";
  else if (btab == OVERVIEW || btab == MONITOR)
    status = "Left / Right   Switch tabs      Up / Down   Select or scroll";
  else if (btab == ADVANCED && option_count && !fw_pending)
    status = "Choose an option, then use Previous or Next to preview a value.";
  else if (btab == ADVANCED && fw_pending)
    status = "A motherboard change is pending restart.";
  else if (btab == ADVANCED && !option_count)
    status = "Only settings reported by the motherboard appear here.";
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
}
