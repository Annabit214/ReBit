// SPDX-License-Identifier: GPL-2.0-or-later
static const char *sections[] = {"Home",           "Sensors", "Boot options",
                                 "Board controls", "Memory",  "Cooling",
                                 "Stored values",  "Preboot", "Other records",
                                 "Reports",        "Review",  "Setup"};
static const char *titles[] = {
    "System overview",      "Sensor readings",  "Startup & boot order",
    "Motherboard settings", "Memory & timings", "Fan control",
    "Stored settings",      "Preboot snapshot", "Other firmware records",
    "Probe reports",        "Review changes",   "Firmware setup"};
static int nav_width(void) { return ww >= 900 ? 198 : ww >= 790 ? 164 : 54; }
static void section_icon(int i, int x, int y, unsigned c, unsigned base) {
  switch (i) {
  case OVERVIEW:
    for (int a = 0; a < 4; a++)
      roundbox(x + a % 2 * 10, y + a / 2 * 10, 7, 7, 2, c);
    break;
  case MONITOR:
    for (int j = 0; j < 4; j++) {
      int h = (int[]){6, 13, 9, 16}[j];
      box(x + 5 * j, y + 16 - h, 3, h, c);
    }
    break;
  case BOOT_LIST:
  case SETUP:
    box(x + 8, y + 2, 2, 12, c);
    line(x + 2, y + 7, x + 9, y, c);
    line(x + 9, y, x + 16, y + 7, c);
    box(x, y + 16, 18, 2, c);
    if (i == SETUP) {
      box(x, y + 10, 2, 6, c);
      box(x + 16, y + 10, 2, 6, c);
    }
    break;
  case ADVANCED:
    for (int a = 0; a < 3; a++) {
      box(x, y + 2 + 6 * a, 18, 2, c);
      roundbox(x + (a == 1 ? 10 : 3), y + 6 * a, 5, 6, 2, c);
    }
    break;
  case MEMORY:
    roundbox(x, y + 2, 19, 12, 2, c);
    for (int a = 0; a < 3; a++) {
      box(x + 2 + a * 6, y + 5, 3, 6, base);
      box(x + 2 + a * 6, y + 15, 3, 2, c);
    }
    break;
  case COOLING:
    roundbox(x + 6, y + 6, 6, 6, 3, c);
    for (int a = 0; a < 4; a++)
      roundbox(x + (int[]){3, 12, 9, 0}[a], y + (int[]){0, 3, 12, 9}[a], 6, 6,
               3, c);
    break;
  case REPORTS:
    roundbox(x + 2, y, 15, 18, 2, c);
    for (int j = 0; j < 3; j++)
      box(x + 5, y + 4 + j * 4, 9, 2, base);
    break;
  case REVIEW:
    line(x, y + 9, x + 6, y + 15, c);
    line(x + 6, y + 15, x + 17, y + 2, c);
    line(x, y + 8, x + 6, y + 14, c);
    line(x + 6, y + 14, x + 17, y + 1, c);
    break;
  case TRUNCATED:
    for (int a = 0; a < 3; a++)
      roundbox(x + 7 * a, y + 7, 4, 4, 2, c);
    break;
  default:
    for (int j = 0; j < 2; j++) {
      roundbox(x, y + 9 * j, 18, 7, 2, c);
      box(x + (i == IMAGE_TAB ? 12 : 3), y + 2 + 9 * j, 3, 3, base);
    }
  }
}
static int nav_view(int draw) {
  int w = nav_width(), gap = wh >= 540 ? 27 : 6,
      rh = (wh - 58 - 3 * gap) / TAB_COUNT, top = wy + 50;
  if (draw) {
    roundbox(wx + 1, wy + 42, w - 1, wh - 43, 9, 0x111f31);
    box(wx + w - 1, wy + 42, 1, wh - 48, 0x27384e);
  }
  for (int i = 0; i < TAB_COUNT; i++) {
    if (i == 0 || i == ADVANCED || i == IMAGE_TAB) {
      if (draw && gap > 10 && w > 60)
        text(wx + 21, top + 3,
             i == 0          ? "SYSTEM"
             : i == ADVANCED ? "HARDWARE"
                             : "FIRMWARE",
             12, 0x88a3c0, 0);
      top += gap;
    }
    int hover = inside(wx + 6, top, w - 12, rh - 2);
    if (!draw && hover)
      return B_TAB + i;
    if (draw) {
      unsigned base = btab == i ? 0x204558 : hover ? 0x1c3249 : 0x111f31;
      roundbox(wx + 7, top, w - 14, rh - 2, 7, base);
      if (i == btab)
        box(wx + 7, top + 6, 3, rh - 14, mint);
      section_icon(i, wx + 18, top + rh / 2 - 10, btab == i ? mint : 0x9cbbd7,
                   base);
      if (w > 60)
        fit(wx + 47, top + rh / 2 - 13, w - 56, sections[i],
            btab == i ? mint : ink, w < 190 ? 14 : 16);
      if (i == REVIEW && review_count()) {
        char num[12];
        snprintf(num, sizeof num, "%d", review_count());
        roundbox(wx + w - 43, top + rh / 2 - 12, 28, 22, 8, mint);
        text(wx + w - 29, top + rh / 2 - 12, num, 14, bg, 1);
      }
    }
    top += rh;
  }
  return -1;
}
static int home_view(int draw) {
  int x = wx + 16, y = wy + 104, w = ww - 32, hero = wh < 510 ? 68 : 102;
  char buf[320];
  if (draw) {
    roundbox(x, y, w, hero, 12, 0x17384b);
    board_mark(x + 14, y + (hero - 60) / 2);
    fit(x + 92, y + 8, w - 195, board, ink, 21);
    snprintf(buf, sizeof buf, "%.96s    /    BIOS %.40s    /    %.40s", maker,
             version, date_bios);
    fit(x + 92, y + 38, w - 110, buf, 0xbad9e6, 15);
    if (hero > 80)
      fit(x + 92, y + 67, w - 110, vendor, dim, 14);
    roundbox(x + w - 90, y + 10, 76, 26, 9, 0x102b3e);
    text(x + w - 52, y + 11, uefi_fw ? "UEFI" : "Legacy", 14, mint, 1);
  }
  y += hero + 11;
  int tile = (w - 12) / 2, h = (wy + wh - 56 - y) / 3;
  const char *names[] = {"Processor",         "Memory",
                         "Cooling",           "Startup",
                         "Firmware controls", "Security & setup"};
  const int dest[] = {MONITOR, MEMORY, COOLING, BOOT_LIST, ADVANCED, SETUP};
  char sensors[80], boot[128], controls[80], security[160];
  snprintf(sensors, sizeof sensors, "%s",
           driver_curve   ? "CPU Fan1   /   Driver control"
           : curve_read   ? "CPU Fan1   /   Stored curve"
           : sensor_count ? "View readings and fan support"
                          : "Fan curve unavailable");
  snprintf(boot, sizeof boot, "%d entries    /    %s", working.count,
           firmware.has_next ? "Next boot set" : "Default order");
  int edits = 0;
  for (int i = 0; i < option_count; i++)
    edits += !!options_fw[i].editable;
  snprintf(controls, sizeof controls, "%d editable    /    %d detected", edits,
           option_count);
  snprintf(security, sizeof security, "Secure Boot %s    /    %s", secure_fw,
           tpm_fw);
  const char *values[] = {cpu_fw, memory_fw, sensors, boot, controls, security};
  for (int i = 0; i < 6; i++) {
    int left = x + (tile + 12) * (i % 2), top = y + h * (i / 2),
        hover = inside(left, top, tile, h - 7);
    if (!draw && hover)
      return B_TAB + dest[i];
    if (!draw)
      continue;
    unsigned base = hover ? 0x233c53 : 0x18293e, c = accents[i];
    roundbox(left, top, tile, h - 7, 10, base);
    section_icon(dest[i], left + 15, top + (h - 7) / 2 - 10, c, base);
    int ty = top + (h - 7) / 2;
    fit(left + 48, ty - 23, tile - 76, names[i], ink, 16);
    fit(left + 48, ty - 1, tile - 78, values[i], 0xaec4dd, 14);
    text(left + tile - 20, ty - 13, ">", 16, c, 1);
  }
  return -1;
}
