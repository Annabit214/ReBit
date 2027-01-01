// SPDX-License-Identifier: GPL-2.0-or-later
// Boot entries and timeout writes use efibootmgr. See firmware.h for setup
// requests.
#include "firmware.h"
#include <limits.h>
enum {
  B_REFRESH = 11000,
  B_UP,
  B_DOWN,
  B_ORDER,
  B_NEXT,
  B_CLEAR,
  B_OK,
  B_CANCEL,
  B_SETUP,
  B_TIMEOUT,
  B_MINUS,
  B_PLUS,
  B_OPTION,
  B_PREV,
  B_FORWARD,
  B_DETAIL,
  B_CHIP,
  B_KNOWN,
  B_APPLY,
  B_REMOVE,
  B_EMPTY,
  B_XPREV,
  B_XNEXT,
  B_XADD,
  B_FADD,
  B_TDOWN,
  B_TUP,
  B_DDOWN,
  B_DUP,
  B_XLOOKUP,
  B_RUN,
  B_COMPARE,
  B_SAVE_REPORT,
  B_RPREV,
  B_RNEXT,
  B_INVENTORY = 11044,
  B_MEMORY_ROWS,
  B_MEMORY_STORED,
  B_PLAN_FILE,
  B_POINT = 11040,
  B_TAB = 11050,
  B_CURVE = 11070,
  B_ROW = 11100
};
typedef struct {
  unsigned short order[128], next, current;
  int count, has_next, has_current;
  char title[128][100];
} BootInfo;
static BootInfo firmware, working;
static int bsel, btop, bconfirm, large_fw = 1;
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
enum {
  OVERVIEW,
  MONITOR,
  BOOT_LIST,
  ADVANCED,
  MEMORY,
  COOLING,
  IMAGE_TAB,
  PREBOOT_TAB,
  TRUNCATED,
  REPORTS,
  REVIEW,
  SETUP,
  TAB_COUNT
};
static int btab, setup_state, timeout_now, timeout_edit, fw_pick, fw_index,
    fw_top, mon_top;
static char maker[96], cpu_fw[160], memory_fw[80], tpm_fw[40], secure_fw[40],
    fw_new[128];
static int uefi_fw;
static void system_info(void) {
  bios_field("board_vendor", maker, sizeof maker);
  if (!*board || !strcmp(board, "Unknown") || !strcmp(board, "Default string"))
    bios_field("product_name", board, sizeof board);
  if (!*maker || !strcmp(maker, "Unknown"))
    bios_field("sys_vendor", maker, sizeof maker);
  strcpy(cpu_fw, "Unknown");
  strcpy(memory_fw, "Unknown");
  FILE *f = fopen("/proc/cpuinfo", "r");
  char line[512];
  unsigned threads = 0;
  while (f && fgets(line, sizeof line, f)) {
    if (!strncmp(line, "processor", 9))
      threads++;
    if (!strncmp(line, "model name", 10) && strstr(line, ": ")) {
      line[strcspn(line, "\n")] = 0;
      snprintf(cpu_fw, sizeof cpu_fw, "%.150s", strstr(line, ": ") + 2);
    }
  }
  if (f)
    fclose(f);
  f = fopen("/proc/meminfo", "r");
  unsigned long kb;
  if (f && fscanf(f, "MemTotal: %lu", &kb) == 1)
    snprintf(memory_fw, sizeof memory_fw,
             "%.1f %s usable    /    %u logical CPU%s",
             kb / (kb < 1048576 ? 1024. : 1048576.),
             kb < 1048576 ? "MiB" : "GiB", threads, threads == 1 ? "" : "s");
  if (f)
    fclose(f);
  unsigned char secure;
  strcpy(secure_fw, efi_value("SecureBoot", &secure, 1) == 1 && secure <= 1
                        ? (secure ? "Enabled" : "Disabled")
                        : "Unavailable");
  char v[12];
  if (fw_line("/sys/class/tpm/tpm0/tpm_version_major", v, sizeof v))
    snprintf(tpm_fw, sizeof tpm_fw, "TPM %s.x", v);
  else
    strcpy(tpm_fw, "TPM unavailable");
  uefi_fw = !access(FW_SYS "/firmware/efi", F_OK);
  setup_state = fw_setup_state();
  uint16_t timeout;
  timeout_now = efi_value("Timeout", &timeout, 2) == 2 ? timeout : -1;
  timeout_edit = timeout_now;
  fw_options();
  fw_sensors();
  fw_pick = -1;
  fw_index = fw_top = mon_top = 0;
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
    size_t used = 0;
    for (; j + 1 < n && (data[j] || data[j + 1]); j += 2) {
      unsigned c = data[j] | (data[j + 1] << 8);
      if (c >= 0xd800 && c <= 0xdbff && j + 3 < n) {
        unsigned low = data[j + 2] | (data[j + 3] << 8);
        if (low >= 0xdc00 && low <= 0xdfff) {
          c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
          j += 2;
        }
      }
      char encoded[MB_LEN_MAX];
      mbstate_t state = {0};
      size_t bytes = wcrtomb(encoded, c < 32 ? '?' : c, &state);
      if (bytes == (size_t)-1) {
        encoded[0] = '?';
        bytes = 1;
      }
      if (used + bytes < sizeof info->title[i])
        memcpy(info->title[i] + used, encoded, bytes);
      used += bytes;
    }
    if (j + 1 >= n)
      return 0;
  }
  return 1;
}
static int fw_font(void);
static int row_height(void);
static void fw_row(int, int, const char *, const char *, int);
static void fw_button(int, int, int, const char *, int, int);
#include "bios-catalog.h"
static int bios_allowed(int);
static int fw_rows(void);
#include "bios-tune.h"
#include "reports.h"
static void bios_load(void) {
  bsel = btop = bconfirm = 0;
  bios_field("bios_vendor", vendor, sizeof vendor);
  bios_field("bios_version", version, sizeof version);
  bios_field("board_name", board, sizeof board);
  bios_field("bios_date", date_bios, sizeof date_bios);
  system_info();
  cat_load();
  tune_load();
  if (!bios_read(&firmware)) {
    memset(&firmware, 0, sizeof firmware);
    strcpy(bstatus,
           access("/sys/firmware/efi", F_OK)
               ? "Legacy boot. Start ReBit in UEFI mode to edit entries."
               : "Cannot safely read the full boot order. See efibootmgr.");
  } else
    strcpy(bstatus,
           "Select an entry. Move up or down, then choose Apply order.");
  working = firmware;
}
static int fw_font(void) { return large_fw ? 17 : 15; }
static int row_height(void) { return large_fw ? 38 : 33; }
static int bios_rows(void) { return (wh - 240) / row_height(); }
static int fw_rows(void) {
  return btab == MONITOR ? 2 * ((wh - 222) / 78) : (wh - 228) / row_height();
}
static void fw_scroll(int delta) {
  if (btab == REPORTS)
    report_top = clamp(report_top + delta, 0, REPORT_LIMIT);
  if (btab == REVIEW)
    review_scroll(delta);
  if (browsing())
    cat_move(delta);
  if (btab == ADVANCED) {
    fw_index = clamp(fw_index + delta, 0, option_count ? option_count - 1 : 0);
    fw_top = clamp(fw_top, fw_index - fw_rows() + 1, fw_index);
    fw_pick = -1;
  }
  if (btab == MONITOR) {
    int step = fw_rows();
    mon_top = clamp(mon_top / step + (delta > 0) - (delta < 0), 0,
                    sensor_count ? (sensor_count - 1) / step : 0) *
              step;
  }
}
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
  if (probe_pid)
    return 0;
  if (id == B_APPLY)
    return !bios_changed() &&
           ((planned && !xmanual && !fmanual) || can_guide());
  if (id == B_CHIP)
    return !bios_changed();
  if (id == B_SETUP)
    return setup_state >= 0 && !bios_changed();
  if (id == B_TIMEOUT)
    return timeout_now >= 0 && timeout_edit != timeout_now && !bios_changed();
  if (id == B_OPTION)
    return fw_pick >= 0 && fw_index < option_count &&
           options_fw[fw_index].editable &&
           strcmp(fw_new, options_fw[fw_index].value) && !bios_changed();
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
  if (bconfirm == B_APPLY) {
    if (bios_allowed(B_APPLY)) {
      if (xmanual || fmanual)
        handoff();
      else
        fw_apply_plan(tune_msg, sizeof tune_msg);
    }
    bios_load();
    review_scroll(0);
    return;
  }
  if (bconfirm == B_SETUP || bconfirm == B_TIMEOUT) {
    int ok = 0, mode = bconfirm, requested = !setup_state;
    if (mode == B_SETUP)
      ok = fw_setup(requested);

    if (mode == B_TIMEOUT) {
      uint16_t old;
      char seconds[12];
      snprintf(seconds, sizeof seconds, "%d", timeout_edit);
      ok =
          efi_value("Timeout", &old, 2) == 2 && old == timeout_now &&
          dm_tool((char *[]){"/usr/sbin/efibootmgr", "-t", seconds, NULL}, 0) &&
          efi_value("Timeout", &old, 2) == 2 && old == timeout_edit;
    }
    bios_load();
    strcpy(bstatus,
           !ok ? "Could not verify. Check the firmware before retrying."
           : mode == B_SETUP
               ? (requested ? "Setup requested. Restart when ready."
                            : "Setup request cancelled.")
               : "Change verified. Restart may be required.");
    return;
  }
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
    else if (id == B_OK && bconfirm == B_CHIP) {
      if (!strcmp(btoken, "READ")) {
        bconfirm = 0;
        probe_start();
      }
    } else if (id == B_OK && !strcmp(btoken, "UEFI"))
      bios_commit();
    return;
  }
  if (btab == REVIEW && id == B_PLAN_FILE && (xmanual || fmanual) && !planned) {
    clear_export();
    if (!report_text)
      run_report();
    export_data = probe_command(-3);
    if (!export_data) {
      strcpy(tune_msg, "Could not export targets. Check preboot readings.");
      return;
    }
    export_length = strlen(export_data);
    pick_file(PICK_REPORT, "ReBit-targets.txt");
    return;
  }
  if (btab == REPORTS && id == B_INVENTORY) {
    clear_export();
    export_data = probe_command(-2);
    if (!export_data) {
      strcpy(report_status, "Could not collect inventory within 4 MiB. Use "
                            "rebit-bios inventory by tab.");
      return;
    }
    export_length = strlen(export_data);
    pick_file(PICK_REPORT, "ReBit-inventory.txt");
    return;
  }
  if (btab == REPORTS && id >= B_RUN && id <= B_RNEXT) {
    if (id == B_RUN)
      run_report();
    if (id == B_COMPARE && report_text) {
      clear_export();
      pick_file(PICK_COMPARE, NULL);
    }
    if (id == B_SAVE_REPORT && report_text)
      save_report();
    if (id == B_RPREV || id == B_RNEXT)
      fw_scroll((id == B_RPREV ? -1 : 1) * report_rows());
    return;
  }
  if (id == B_MEMORY_ROWS || id == B_MEMORY_STORED) {
    btab = id == B_MEMORY_ROWS ? PREBOOT_TAB : IMAGE_TAB;
    cat_known_only = 0;
    strcpy(cat_query, "#memory");
    cat_filter();
    return;
  }
  if (id == B_XLOOKUP) {
    btab = PREBOOT_TAB;
    cat_known_only = 0;
    strcpy(cat_query, strcasestr(profile_source, "EXPO")      ? "EXPO"
                      : strcasestr(profile_source, "D.O.C.P") ? "D.O.C.P"
                      : strcasestr(profile_source, "memory profile")
                          ? "memory profile"
                          : "XMP");
    cat_filter();
    if (!cat_hits) {
      btab = IMAGE_TAB;
      cat_filter();
    }
    return;
  }
  if (id >= B_TAB && id < B_TAB + TAB_COUNT) {
    btab = id - B_TAB;
    if (btab == REPORTS && !report_text)
      run_report();
    cat_known_only = 0;
    if (browsing()) {
      cat_query[0] = 0;
      cat_filter();
    }
    return;
  }
  if ((btab == MEMORY || btab == COOLING || btab == REVIEW) && tune_action(id))
    return;
  if (id == B_KNOWN && values_tab()) {
    cat_known_only = !cat_known_only;
    cat_filter();
    return;
  }
  if (id == B_DETAIL && browsing()) {
    cat_enter();
    return;
  }
  if (id >= B_ROW) {
    if (browsing()) {
      cat_move(id - B_ROW - cat_pos);
      if (results[cat_pos] < 0)
        cat_enter();
    }
    if (btab == REVIEW)
      review_scroll(id - B_ROW - review_pos);
    if (btab == BOOT_LIST)
      bios_select(id - B_ROW);
    if (btab == ADVANCED)
      fw_scroll(id - B_ROW - fw_index);
    return;
  }
  if (id == B_MINUS || id == B_PLUS) {
    if (timeout_now >= 0)
      timeout_edit = clamp(timeout_edit + (id == B_PLUS ? 1 : -1), 0, 60);
    return;
  }
  if (id == B_PREV || id == B_FORWARD) {
    if (browsing())
      cat_move((id == B_PREV ? -1 : 1) * (cat_detail ? 1 : cat_rows()));
    if (btab == MONITOR)
      fw_scroll((id == B_PREV ? -1 : 1) * fw_rows());
    if (btab == ADVANCED && fw_index < option_count &&
        options_fw[fw_index].editable) {
      FwOption *o = options_fw + fw_index;
      int n = 0;
      char v[128];
      while (fw_choice(o, n, v)) {
        if (fw_pick < 0 && !strcmp(o->value, v))
          fw_pick = n;
        n++;
      }
      if (n) {
        fw_pick = (fw_pick + n + (id == B_PREV ? -1 : 1)) % n;
        fw_choice(o, fw_pick, fw_new);
      }
    }
    return;
  }
  if (!bios_allowed(id))
    return;
  if (id == B_OPTION) {
    strcpy(tune_msg, fw_stage(options_fw + fw_index, fw_pick)
                         ? "Change staged. Open Review."
                         : "Could not stage. Check queue capacity.");
    fw_pick = -1;
    return;
  }
  if (id == B_REFRESH) {
    bios_load();
    if (!probe_pid)
      *probe_status = 0;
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
static void board_mark(int, int);
#include "bios-nav.h"
static int content_hit(void) {
  int x = mx - wx, y = my - wy;
  if (bconfirm) {
    if (inside(width / 2 - 10, height / 2 + 40, 100, 29))
      return B_CANCEL;
    if (inside(width / 2 + 100, height / 2 + 40, 116, 29))
      return B_OK;
    return -1;
  }
  if (btab != REVIEW && inside(wx + ww - 129, wy + 55, 110, 31))
    return B_TAB + REVIEW;
  if (btab == REPORTS) {
    int id = -1;
    report_view(&id);
    return id;
  }
  if (y >= wh - 42 && y < wh - 10 && x >= ww - 126)
    return B_REFRESH;
  if (btab != PREBOOT_TAB && (btab == OVERVIEW || browsing()) && y >= wh - 42 &&
      y < wh - 11 && x >= ww - 250 && x < ww - 134)
    return B_CHIP;
  if (btab == MEMORY || btab == COOLING || btab == REVIEW) {
    int hit = -1;
    tune_view(&hit);
    return hit;
  }
  if (browsing()) {
    if (values_tab() && x >= ww - 396 && x < ww - 270 && y >= 100 && y < 131)
      return B_KNOWN;
    if (!cat_detail && y >= 139 && y < 139 + cat_rows() * row_height() &&
        cat_top + (y - 139) / row_height() < cat_hits)
      return B_ROW + cat_top + (y - 139) / row_height();
    if (y >= wh - 87 && y < wh - 56 && x >= ww - 174)
      return x >= ww - 95 ? B_FORWARD : B_PREV;
    if (y >= wh - 87 && y < wh - 56 && x >= ww - 269 && cat_hits)
      return B_DETAIL;
    return -1;
  }
  if (btab == OVERVIEW)
    return home_view(0);
  if (btab == SETUP && y >= wh - 95 && y < wh - 55 && x >= 20 && x < 310)
    return B_SETUP;
  if (btab == BOOT_LIST) {
    if (y >= 152 && y < 152 + row_height() * bios_rows() &&
        btop + (y - 152) / row_height() < working.count)
      return B_ROW + btop + (y - 152) / row_height();
    if (y >= wh - 85 && y < wh - 54 && x >= 16 && x < ww - 16)
      return B_UP + (x - 16) * 5 / (ww - 32);
    if (y >= 108 && y < 140) {
      if (x >= ww - 120)
        return B_TIMEOUT;
      if (x >= ww - 166)
        return B_PLUS;
      if (x >= ww - 274 && x < ww - 234)
        return B_MINUS;
    }
  }
  if (btab == ADVANCED && !option_count) {
    if (x >= 22 && x < ww - 22 && y >= 205 && y < 205 + 3 * 58 &&
        (y - 205) % 58 < 49) {
      int dest[] = {IMAGE_TAB, PREBOOT_TAB, SETUP};
      return B_TAB + dest[(y - 205) / 58];
    }
    return -1;
  }
  if (btab == ADVANCED && x >= 16 && x < 16 + (ww - 32) * 45 / 100 - 9 &&
      y >= 134 && y < 134 + fw_rows() * row_height() &&
      fw_top + (y - 134) / row_height() < option_count)
    return B_ROW + fw_top + (y - 134) / row_height();
  if ((btab == ADVANCED || btab == MONITOR) && y >= wh - 85 && y < wh - 54) {
    if (x >= ww - 118)
      return btab == MONITOR ? B_FORWARD : B_OPTION;
    if (x >= ww - 228)
      return btab == MONITOR ? B_PREV : B_FORWARD;
    if (x >= ww - 338 && btab == ADVANCED)
      return B_PREV;
  }
  return -1;
}
static int bios_hit(void) {
  int side = nav_width();
  if (!bconfirm && mx < wx + side)
    return nav_view(0);
  wx += side;
  ww -= side;
  int hit = content_hit();
  wx -= side;
  ww += side;
  return hit;
}
static void bios_key(char *buf, int n) {
  if (!bconfirm) {
    if (n > 3 && buf[0] == 27 && buf[1] == '[' && strchr("ABCD", buf[2])) {
      bios_key(buf, 3);
      bios_key(buf + 3, n - 3);
      return;
    }
    if (btab == REPORTS &&
        (matches(buf, n, "\033[5~") || matches(buf, n, "\033[6~"))) {
      bios_action(buf[2] == '5' ? B_RPREV : B_RNEXT);
      return;
    }
    if (browsing() && n == 1 &&
        (*buf == 13 || *buf == '!' || (*buf == 27 && cat_detail))) {
      bios_action(B_DETAIL);
      return;
    }
    if (browsing() && *buf != 9) {
      if (matches(buf, n, "\033[5~") || matches(buf, n, "\033[6~")) {
        cat_move((buf[2] == '5' ? -1 : 1) * cat_rows());
        return;
      }
      if (*buf != 27 || n == 1) {
        for (int i = 0; i < n; i++) {
          size_t size = strlen(cat_query);
          if (buf[i] == 27)
            cat_query[0] = 0;
          else if (buf[i] == 127 || buf[i] == 8) {
            if (size)
              cat_query[size - 1] = 0;
          } else if (buf[i] >= 32 && buf[i] < 127 &&
                     size + 1 < sizeof cat_query) {
            cat_query[size] = buf[i];
            cat_query[size + 1] = 0;
          }
        }
        cat_filter();
        return;
      }
    }
    if (matches(buf, n, "\033[D"))
      bios_action(B_TAB + (btab + TAB_COUNT - 1) % TAB_COUNT);
    if (matches(buf, n, "\033[C") || *buf == 9)
      bios_action(B_TAB + (btab + 1) % TAB_COUNT);
    int delta = matches(buf, n, "\033[A")   ? -1
                : matches(buf, n, "\033[B") ? 1
                                            : 0;
    if (delta) {
      if (btab == BOOT_LIST)
        bios_select(bsel + delta);
      else
        fw_scroll(delta);
    }
    if (*buf == '+' || *buf == '-')
      bios_action(btab == BOOT_LIST ? (*buf == '+' ? B_UP : B_DOWN)
                                    : (*buf == '+' ? B_FORWARD : B_PREV));
    if (*buf == 13 && btab == SETUP)
      bios_action(B_SETUP);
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
#include "bios-view.h"
static void bios_prompt(void) {
  int x = width / 2 - 238, y = height / 2 - 90;
  roundbox(x - 1, y - 1, 478, 182, 11, dim);
  roundbox(x, y, 476, 180, 11, panel);
  char buf[128];
  if (bconfirm == B_CHIP)
    strcpy(buf, "Chip access can freeze the PC. Desktops only.");
  else if (bconfirm == B_SETUP)
    strcpy(buf, setup_state ? "Cancel setup on next restart?"
                            : "Open setup on the next restart?");
  else if (bconfirm == B_TIMEOUT)
    snprintf(buf, sizeof buf, "Set boot wait to %d seconds?", timeout_edit);
  else if (bconfirm == B_APPLY && (xmanual || fmanual))
    strcpy(buf, direct_review() ? "Queue firmware write for next UEFI boot?"
                                : "Save a one-time EFI guide for next boot?");
  else if (bconfirm == B_APPLY)
    snprintf(buf, sizeof buf, "Apply %d changes? No rollback.", planned);
  else if (bconfirm == B_ORDER)
    snprintf(buf, sizeof buf, "Save order with %04X first?", working.order[0]);
  else if (bconfirm == B_CLEAR)
    strcpy(buf, "Clear the one-time boot selection?");
  else
    snprintf(buf, sizeof buf, "Boot %04X once on next startup?",
             working.order[bsel]);
  fit(x + 20, y + 10, 436, buf, ink, 18);
  text(x + 20, y + 44,
       bconfirm == B_APPLY && (xmanual || fmanual)
           ? direct_review() ? "Type UEFI. Confirm again before the write."
                             : "Manual entry and save required. Type UEFI."
       : bconfirm == B_CHIP
           ? "Save work. Avoid laptops. Type READ for two reads."
           : "Writes firmware settings. Type UEFI to confirm.",
       14, 0xffbd84, 0);
  roundbox(x + 20, y + 79, 430, 30, 5, bg);
  input_text(x + 29, y + 82, 405, btoken);
  d_button(x + 228, y + 130, 100, "Cancel", ink, 1);
  d_button(x + 338, y + 130, 116,
           bconfirm == B_APPLY && (xmanual || fmanual)
               ? direct_review() ? "Queue UEFI" : "Save guide"
           : bconfirm == B_CHIP ? "Read chip"
                                : "Apply",
           mint, !strcmp(btoken, bconfirm == B_CHIP ? "READ" : "UEFI"));
}
