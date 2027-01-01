// SPDX-License-Identifier: GPL-2.0-or-later
#include "fw-plan.h"
#include "guide-linux.h"
static int review_pos, review_top, point, xpick, xcount, xmanual, fmanual;
static int baseline_temp[4], temps[4], duty[4], baseline_pwm[4], driver_curve,
    curve_read;
static FwOption *thresholds[4], *xmp, *levels[4];
static char profiles[16][128], tune_msg[200], xread[128], manual_profile[128];
static int manual_temp[4], manual_duty[4];
static int page_mask, guide_waiting, profile_targets;
static int direct_mask;
static struct binding routes_fw[2];
static int direct_review(void) {
  return !planned && ((xmanual && !fmanual && (direct_mask & 1)) ||
                      (fmanual && !xmanual && (direct_mask & 2)));
}
static int can_guide(void) {
  int wanted = xmanual + 2 * fmanual;
  return wanted && !planned && !guide_waiting &&
         (direct_review() || (page_mask & wanted) == wanted);
}
static void handoff(void) {
  struct guide g = {{'R', 'B', 'G', 1}, 0, fmanual, {0}, {0}};
  if (xmanual)
    g.profile = !strcmp(manual_profile, "Disabled")    ? 1
                : !strcmp(manual_profile, "Profile 1") ? 2
                                                       : 3;
  if (fmanual)
    for (int i = 0; i < 4; i++) {
      g.temp[i] = manual_temp[i];
      g.speed[i] = manual_duty[i];
    }
  if (direct_review()) {
    struct binding now;
    if (!direct_map(fmanual ? 2 : 1, &now) ||
        memcmp(&now, routes_fw + (fmanual ? 1 : 0), sizeof now)) {
      strcpy(tune_msg, "Route changed. Refresh and review again.");
      return;
    }
    if (submit_next(&g)) {
      xmanual = fmanual = 0;
      strcpy(tune_msg,
             "Queued. Boot ReBit in UEFI and confirm at the console.");
    } else
      strcpy(tune_msg,
             "Not queued. Check ranges, cooling limits and pending requests.");
    return;
  }
  if (guide_save(&g)) {
    xmanual = fmanual = 0;
    strcpy(tune_msg,
           "Guide saved. Reboot this USB and enter the values in firmware.");
  } else
    strcpy(tune_msg, "Guide could not be verified. Check rebit-bios guide.");
}
static int review_count(void) { return planned + xmanual + fmanual; }
static FwOption *unique_option(int slot) {
  FwOption *found = NULL;
  for (int i = 0; i < option_count; i++)
    if (slot ? fan_slot(options_fw[i].name) == slot
             : profile_label(options_fw[i].name)) {
      if (found)
        return NULL;
      found = options_fw + i;
    }
  return fw_overflow ? NULL : found;
}
static int choice_index(FwOption *o, const char *want) {
  char v[128];
  for (int i = 0; fw_choice(o, i, v); i++)
    if (!strcmp(v, want))
      return i;
  return -1;
}
static char memory_details[136], profile_source[120], fan_support[156];
static void memory_info(void) {
  unsigned installed = 0, rate = 0, rated = 0;
  int mixed = 0;
  for (int i = 0; i < 128; i++) {
    char path[120];
    snprintf(path, sizeof path, "/sys/firmware/dmi/entries/17-%d/raw", i);
    FILE *f = fopen(path, "rb");
    if (!f)
      break;
    unsigned char b[36];
    int n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 23 || b[0] != 17 || b[1] < 23 || (!b[12] && !b[13]) ||
        (b[12] == 255 && b[13] == 255))
      continue;
    unsigned max = b[21] + 256 * b[22],
             current = n >= 34 && b[1] >= 34 ? b[32] + 256 * b[33] : 0;
    if (installed && (max != rated || current != rate))
      mixed = 1;
    installed++;
    rate = current;
    rated = max;
  }
  if (!installed) {
    strcpy(memory_details, "No module speed reported by SMBIOS");
    return;
  }
  snprintf(memory_details, sizeof memory_details, "%u module%s%s", installed,
           installed == 1 ? "" : "s", mixed ? "    /    Mixed speeds" : "");
  if (!mixed && rate && rate != 65535)
    snprintf(memory_details + strlen(memory_details), 55,
             "    /    %u MT/s configured", rate);
  if (!mixed && rated && rated != 65535)
    snprintf(memory_details + strlen(memory_details), 48,
             "    /    %u MT/s rated", rated);
}
static const char *snapshot_value(const char *name) {
  const char *v = NULL;
  int best = 0, ambiguous = 0;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if ((r->kind != 'P' && r->kind != 'I') || strcasecmp(r->name, name) ||
        !strcmp(r->value, "Unknown") || strstr(r->info, "  /  hidden "))
      continue;
    int rank = r->kind == 'I'                         ? 1
               : strstr(r->info, "MSI reference map") ? 2
               : strstr(r->info, "  /  candidate ")   ? 4
                                                      : 3;
    if (rank > best) {
      best = rank;
      v = r->value;
      ambiguous = 0;
    } else if (rank == best && strcmp(v, r->value))
      ambiguous = 1;
  }
  return ambiguous ? NULL : v;
}
static const char *profile_reading(void) {
  CatalogRow *match = NULL;
  int choices = 0, unknown = 0, hidden_count = 0;
  strcpy(profile_source, "Stored reading");
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if (r->kind != 'P' ||
        !(profile_label(r->name) || strcasestr(r->name, "xmp") ||
          strcasestr(r->name, "expo") ||
          strcasestr(r->name, "memory profile") ||
          strcasestr(r->name, "d.o.c.p")) ||
        (!strstr(r->info, "  /  Choice  /  ") &&
         !strstr(r->info, "  /  Checkbox  /  ")) ||
        strstr(r->info, "MSI reference map"))
      continue;
    if (strstr(r->info, "  /  candidate ")) {
      match = r;
      choices++;
    } else if (!strstr(r->info, "  /  hidden "))
      unknown++;
    else
      hidden_count++;
  }
  if (choices == 1 && !unknown) {
    const char *id = record_id(match->info);
    snprintf(profile_source, sizeof profile_source, "Likely %.5s   /   %.48s",
             id ? id : "", match->name);
    return match->value;
  }
  if (choices || unknown) {
    strcpy(profile_source, "Selector unresolved");
    return NULL;
  }
  if (hidden_count) {
    snprintf(profile_source, sizeof profile_source, "All %d selectors hidden",
             hidden_count);
    return "Check Reports";
  }
  return snapshot_value("A-XMP");
}
static int temp_choice(int i, int n) {
  char v[16];
  snprintf(v, sizeof v, "%d C", n);
  return thresholds[i] && thresholds[i]->editable
             ? choice_index(thresholds[i], v)
             : -1;
}
static int percent_choice(int i, int n) {
  char v[12];
  snprintf(v, sizeof v, "%d%%", n);
  return choice_index(levels[i], v);
}
static int valid_curve(int *t, int *d) {
  for (int i = 0; i < 4; i++)
    if ((t[i] < 10 && (i || t[i] != 0)) || t[i] > 95 || d[i] < 1 ||
        d[i] > 100 || (i && (t[i] <= t[i - 1] || d[i] < d[i - 1])))
      return 0;
  return 1;
}
static void tune_load(void) {
  point = xpick = xcount = 0;
  page_mask = guide_pages();
  direct_mask = direct_map(1, routes_fw) + 2 * direct_map(2, routes_fw + 1);
  profile_targets = 0;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if (r->kind == 'P' && profile_label(r->name) &&
        !strstr(r->info, "MSI reference map") &&
        strstr(r->info, "  |  Disabled  |  Profile 1  |  Profile 2"))
      profile_targets = 1;
  }
  guide_waiting = guide_pending();
  xmp = unique_option(0);
  memory_info();
  const char *v = xmp ? xmp->value : profile_reading();
  if (xmp)
    snprintf(profile_source, sizeof profile_source, "Board driver   /   %.65s",
             xmp->name);
  snprintf(xread, sizeof xread, "%s", v ? v : "Unknown / multiple");
  if (xmp && xmp->editable)
    while (xcount < 16 && fw_choice(xmp, xcount, profiles[xcount]))
      xcount++;
  if (!xcount || choice_index(xmp, xread) < 0 ||
      choice_index(xmp, xread) >= xcount) {
    xmp = NULL;
    strcpy(profiles[0], "Disabled");
    strcpy(profiles[1], "Profile 1");
    strcpy(profiles[2], "Profile 2");
    xcount = 3;
  }
  // A direct route must not be inferred from a stale GUI draft.
  if (!xmp && (direct_mask & 1)) {
    profile_targets = 1;
    strcpy(profile_source, "Preboot driver / confirm on restart");
    strcpy(xread, "Unrecognized");
    for (int j = 0; j < 3; j++)
      if (routes_fw[0].before[0] == routes_fw[0].codes[j])
        strcpy(xread, profiles[j]);
  }
  for (int i = 0; i < xcount; i++)
    if (!strcmp(profiles[i], xread))
      xpick = i;
  driver_curve = curve_read = 1;
  for (int i = 0; i < 4; i++) {
    char name[80], check[32];
    snprintf(name, sizeof name, "CPU Fan1 level %d Temperature", i + 1);
    FwOption *t = thresholds[i] = unique_option(i * 2 + 1);
    const char *tv = snapshot_value(name);
    snprintf(name, sizeof name, "CPU Fan1 level %d Fan Speed", i + 1);
    FwOption *d = levels[i] = unique_option(i * 2 + 2);
    const char *dv = snapshot_value(name);
    if (!t || !d || !d->editable || strcmp(t->provider, d->provider) ||
        (i && (!levels[0] || strcmp(d->provider, levels[0]->provider))))
      driver_curve = 0;
    temps[i] = duty[i] = 0;
    if (t && d) {
      sscanf(t->value, "%3d", &temps[i]);
      sscanf(d->value, "%3d", &duty[i]);
      snprintf(check, sizeof check, "%d C", temps[i]);
      if (strcmp(check, t->value))
        driver_curve = curve_read = 0;
      snprintf(check, sizeof check, "%d%%", duty[i]);
      if (strcmp(check, d->value))
        curve_read = 0;
      if (strcmp(check, d->value) || percent_choice(i, duty[i]) < 0)
        driver_curve = 0;
    } else if (tv && dv && strlen(tv) <= 3 && strlen(dv) <= 3 &&
               strspn(tv, "0123456789") == strlen(tv) &&
               strspn(dv, "0123456789") == strlen(dv)) {
      temps[i] = atoi(tv);
      duty[i] = atoi(dv);
    } else
      curve_read = 0;
  }
  // Never combine a partial driver curve with a separate snapshot.
  if (!driver_curve) {
    for (int i = 0; i < 4; i++)
      if (thresholds[i] || levels[i])
        curve_read = 0;
  }
  if (!curve_read || !valid_curve(temps, duty))
    driver_curve = curve_read = 0;
  if (!driver_curve) {
    const char *mode = snapshot_value("CPU Fan1 fan type select");
    const char *smart = snapshot_value("CPU Fan1 Smart Fan Control");
    if (!mode || strcasecmp(mode, "PWM Mode") ||
        (smart && !strcasecmp(smart, "Disabled")))
      curve_read = 0;
    strcpy(
        fan_support,
        !mode ? "Fan mode unavailable. Run rebit-bios probe for live controls."
        : strcasecmp(mode, "PWM Mode")
            ? "No PWM curve for this mode. Check the fan type in setup."
        : smart && !strcasecmp(smart, "Disabled")
            ? "Smart Fan is disabled in setup."
        : !curve_read
            ? "Incomplete or invalid PWM points. Run rebit-bios probe."
        : !(page_mask & 2)
            ? "Save targets in Review. Enter the points manually in firmware."
            : "Guide only. Enter the points in the firmware monitor to save.");
  }

  if (!driver_curve && (direct_mask & 2)) {
    struct binding *m = routes_fw + 1;
    for (int i = 0; i < 4; i++) {
      temps[i] = m->before[m->offset[2 * i]];
      duty[i] = m->before[m->offset[2 * i + 1]];
    }
    curve_read = valid_curve(temps, duty);
    strcpy(
        fan_support,
        "Preboot driver. Lower thresholds or raise PWM. Confirm on restart.");
  }
  if (xmp)
    direct_mask &= ~1;
  if (driver_curve)
    direct_mask &= ~2;
  memcpy(baseline_temp, temps, sizeof temps);
  memcpy(baseline_pwm, duty, sizeof duty);
}
static int review_rows(void) { return (wh - 255) / row_height(); }
static void review_scroll(int delta) {
  review_pos =
      clamp(review_pos + delta, 0, review_count() ? review_count() - 1 : 0);
  review_top = clamp(review_top, review_pos - review_rows() + 1, review_pos);
}
static int tune_action(int id) {
  if (id >= 11086 && id < 11089 && id - 11086 < xcount) {
    xpick = id - 11086;
    return 1;
  }
  if (id >= B_CURVE && id < B_CURVE + 16) {
    point = (id - B_CURVE) / 4;
    id = B_TDOWN + (id - B_CURVE) % 4;
  }
  if (id == B_REMOVE && review_count()) {
    if (review_pos < planned) {
      planned--;
      memmove(fw_queue + review_pos, fw_queue + review_pos + 1,
              (planned - review_pos) * sizeof *fw_queue);
    } else if (xmanual && review_pos == planned)
      xmanual = 0;
    else
      fmanual = 0;
    review_scroll(0);
    *tune_msg = 0;
  } else if (id == B_EMPTY) {
    planned = xmanual = fmanual = review_top = review_pos = 0;
    *tune_msg = 0;
    tune_load();
  } else if (id == B_XPREV || id == B_XNEXT)
    xpick = (xpick + xcount + (id == B_XNEXT ? 1 : -1)) % xcount;
  else if (id == B_XADD) {
    if (!strcmp(profiles[xpick], xread))
      return 1;
    if (!xmp) {
      if ((!(page_mask & 1) && !profile_targets) || guide_waiting)
        return 1;
      xmanual = 1;
      strcpy(manual_profile, profiles[xpick]);
    } else if (!fw_stage(xmp, xpick)) {
      strcpy(tune_msg, "Queue full.");
      return 1;
    }
    strcpy(tune_msg, "Memory profile staged. Open Review.");
  } else if (id >= B_POINT && id < B_POINT + 4)
    point = id - B_POINT;
  else if (id == B_TDOWN || id == B_TUP) {
    if (!point && !baseline_temp[0])
      return 1;
    int step = id == B_TUP ? 1 : -1;
    for (int n = temps[point] + step; n >= 10 && n <= 95; n += step) {
      if ((point && n <= temps[point - 1]) ||
          (point < 3 && n >= temps[point + 1]))
        break;
      if ((direct_mask & 2) &&
          (n > baseline_temp[point] || n < routes_fw[1].low[point * 2] ||
           (n - routes_fw[1].low[point * 2]) % routes_fw[1].step[point * 2]))
        continue;
      if (driver_curve &&
          (n > baseline_temp[point] || temp_choice(point, n) < 0))
        continue;
      temps[point] = n;
      break;
    }
  } else if (id == B_DDOWN || id == B_DUP) {
    int step = id == B_DUP ? 1 : -1;
    for (int n = duty[point] + step; n >= 1 && n <= 100; n += step) {
      if ((point && n < duty[point - 1]) || (point < 3 && n > duty[point + 1]))
        break;
      if ((direct_mask & 2) &&
          (n < baseline_pwm[point] || n > routes_fw[1].high[point * 2 + 1] ||
           (n - routes_fw[1].low[point * 2 + 1]) %
               routes_fw[1].step[point * 2 + 1]))
        continue;
      if (driver_curve &&
          (n < baseline_pwm[point] || percent_choice(point, n) < 0))
        continue;
      duty[point] = n;
      break;
    }
  } else if (id == B_FADD) {
    if (!curve_read)
      return 1;
    if (!driver_curve) {
      if ((direct_mask & 2) && !memcmp(temps, baseline_temp, sizeof temps) &&
          !memcmp(duty, baseline_pwm, sizeof duty)) {
        strcpy(tune_msg, "Change a threshold or PWM duty before staging.");
        return 1;
      }
      if (guide_waiting)
        return 1;
      fmanual = 1;
      memcpy(manual_temp, temps, sizeof temps);
      memcpy(manual_duty, duty, sizeof duty);
    } else {
      for (int i = 0; i < planned; i++)
        if (fan_slot(fw_queue[i].before.name)) {
          strcpy(tune_msg, "Remove the staged fan rows in Review before "
                           "replacing the curve.");
          return 1;
        }
      int needed = 0;
      for (int i = 0; i < 4; i++)
        needed += (temps[i] != baseline_temp[i]) + (duty[i] != baseline_pwm[i]);
      if (!needed || needed + planned > 16) {
        strcpy(tune_msg,
               needed ? "Not enough room in Review."
                      : "Lower a threshold or raise a speed before staging.");
        return 1;
      }
      for (int i = 0; i < 4; i++)
        if (temps[i] != baseline_temp[i])
          fw_stage(thresholds[i], temp_choice(i, temps[i]));
      for (int i = 3; i >= 0; i--)
        if (baseline_pwm[i] != duty[i])
          fw_stage(levels[i], percent_choice(i, duty[i]));
    }
    strcpy(tune_msg, "Fan curve staged. Open Review.");
  } else
    return 0;
  return 1;
}
static void tune_button(int x, int y, int w, const char *name, int id, int on,
                        int primary, int *hit) {
  if (hit) {
    if (on && inside(x, y, w, 31))
      *hit = id;
  } else
    fw_button(x, y, w, name, on, primary);
}
static void tune_view(int *hit) {
  int x = wx + 16, w = ww - 32, y = wy + 104, bottom = wy + wh - 53;
  char buf[340];
#define BTN(X, Y, W, L, I, E, P) tune_button(X, Y, W, L, I, E, P, hit)
  if (btab == REVIEW) {
    int count = review_count();
    review_scroll(0);
    if (!count) {
      if (!hit) {
        roundbox(x, y, w, bottom - y, 10, panel);
        fit(x + 22, y + 25, w - 44,
            guide_waiting ? "Pending UEFI request" : "No changes staged", mint,
            21);
        fit(x + 22, y + 70, w - 44,
            guide_waiting
                ? "Restart into this USB. Choose Desktop and follow the "
                  "prompts."
                : "Stage changes from a hardware section to compare them here.",
            ink, 16);
        if (guide_waiting)
          fit(x + 22, y + 104, w - 44,
              "Confirm at boot. Browser guides require manual entry.", 0xffcd97,
              15);
      }
      BTN(x + 18, bottom - 56, 139, "Memory", B_TAB + MEMORY, 1, 0);
      BTN(x + 167, bottom - 56, 139, "Cooling", B_TAB + COOLING, 1, 0);
      BTN(x + 316, bottom - 56, 168, "Board controls", B_TAB + ADVANCED, 1, 0);
      return;
    }
    if (!hit) {
      snprintf(
          buf, sizeof buf,
          "%d driver changes    /    %d reboot targets    /    Select a row "
          "to remove",
          planned, xmanual + fmanual);
      fit(x + 6, y, w - 12, buf, mint, 16);
    }
    for (int i = review_top; i < count && i < review_top + review_rows(); i++) {
      int top = y + 30 + (i - review_top) * row_height();
      if (hit) {
        if (inside(x, top, w, row_height()))
          *hit = B_ROW + i;
        continue;
      }
      const char *label;
      if (i < planned) {
        ChangeFW *p = fw_queue + i;
        label = p->before.name;
        snprintf(buf, sizeof buf, "%s  ->  %s", p->before.value, p->after);
      } else if (xmanual && i == planned) {
        label = direct_review() ? "Preboot   /   Memory profile"
                                : "Manual target   /   Memory profile";
        snprintf(buf, sizeof buf, "%s  ->  %s", xread, manual_profile);
      } else {
        label = direct_review() ? "Preboot   /   CPU PWM"
                                : "Manual target   /   CPU fan (C / %)";
        *buf = 0;
        for (int j = 0; j < 4; j++)
          snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%d/%d  ",
                   manual_temp[j], manual_duty[j]);
      }
      fw_row(top, i, label, buf, i == review_pos);
    }
    BTN(x, bottom - 32, 97, "Remove", B_REMOVE, count, 0);
    BTN(x + 104, bottom - 32, 94, "Clear all", B_EMPTY, count, 0);
    BTN(x + w - 126, bottom - 32, 126,
        direct_review()      ? "Queue UEFI"
        : xmanual || fmanual ? "Save guide"
                             : "Apply",
        B_APPLY, bios_allowed(B_APPLY), 1);
    if (!hit && review_pos < planned) {
      FwOption *o = &fw_queue[review_pos].before;
      snprintf(buf, sizeof buf, "%s/%s  |  %s -> %s", o->provider, o->key,
               o->value, fw_queue[review_pos].after);
      fit(x + 4, bottom - 64, w - 8, buf, dim, 14);
    }
    if (!hit && xmanual && fmanual && direct_mask && !planned)
      fit(x + 4, bottom - 64, w - 8,
          "Manual guide for both. Queue one change at a time for direct UEFI.",
          dim, 14);
    if ((xmanual || fmanual) && !planned)
      BTN(x + 206, bottom - 32, 136, "Save targets", B_PLAN_FILE, 1, 0);
    else if (!hit)
      fit(x + 212, bottom - 29, w - 346,
          xmanual || fmanual
              ? (planned ? "Separate driver changes from guides."
                         : "Enter values in firmware after restart.")
              : "Sequential writes. No rollback.",
          0xffcd97, 14);
    return;
  }
  if (btab == MEMORY) {
    int compact = wh < 520;
    int h = compact ? 68 : 104;
    if (!hit) {
      roundbox(x, y, w, h, 10, 0x19374c);
      fit(x + 18, y + 9, w - 36, "Installed memory", mint, 15);
      fit(x + 18, y + 34, w - 216, memory_fw, ink, 18);
      if (!compact)
        fit(x + 18, y + 67, w - 36, memory_details, dim, 14);
    }
    int pre = 0, stored = 0;
    for (int i = 0; i < cat_count; i++) {
      CatalogRow *r = catalog + i;
      if (!memory_topic(r->topic))
        continue;
      pre += r->kind == 'P';
      stored += r->kind == 'I' || r->kind == 'L';
    }
    snprintf(buf, sizeof buf, "Preboot (%d)", pre);
    BTN(x + w - 166, y + 2, 154, buf, B_MEMORY_ROWS, pre > 0, 0);
    snprintf(buf, sizeof buf, "Stored (%d)", stored);
    BTN(x + w - 166, y + 35, 154, buf, B_MEMORY_STORED, stored > 0, 0);
    y += h + 12;
    int available =
        xmp || (((page_mask & 1) || profile_targets) && !guide_waiting);
    if (!hit) {
      roundbox(x, y, w, bottom - y, 10, panel);
      fit(x + 16, y + 10, w - 34, "Memory profile   /   XMP & EXPO", ink, 18);
      snprintf(buf, sizeof buf, "%s    /    %s", profile_source, xread);
      fit(x + 16, y + 40, w - 32, buf, dim, 15);
    }
    if (!available) {
      if (!hit) {
        fit(x + 16, y + 75, w - 32,
            guide_waiting ? "Guide saved. Boot this USB to continue."
                          : "Read only. No compatible driver or firmware page.",
            0xffcd97, 15);
        if (!compact)
          fit(x + 16, y + 113, w - 32,
              "Run rebit-bios probe to inspect live selectors.", dim, 15);
      }
      BTN(x + 12, bottom - 42, 144, "Find profile", B_XLOOKUP, 1, 0);
      BTN(x + 164, bottom - 42, 155, "Open setup", B_TAB + SETUP, 1, 0);
      return;
    }
    if (xcount <= 3) {
      int cw = (w - 28) / xcount;
      for (int j = 0; j < xcount; j++)
        BTN(x + 14 + cw * j, y + 71, cw - 6, profiles[j], 11086 + j, 1,
            j == xpick);
    } else {
      BTN(x + 14, y + 71, 88, "Previous", B_XPREV, 1, 0);
      BTN(x + w - 104, y + 71, 88, "Next", B_XNEXT, 1, 0);
      if (!hit)
        fit(x + 120, y + 74, w - 240, profiles[xpick], mint, 16);
    }
    if (!hit && !compact)
      fit(x + 16, y + 120, w - 34,
          xmp || (direct_mask & 1)
              ? "Unstable memory settings can prevent startup."
              : "Manual target. Enter the selected profile in firmware after "
                "reboot.",
          0xffcd97, 15);
    BTN(x + 12, bottom - 42, 144, "Find profile", B_XLOOKUP, 1, 0);
    BTN(x + w - 176, bottom - 42, 160, "Stage profile", B_XADD,
        strcmp(profiles[xpick], xread), 1);
    return;
  }
  int mid = x + w / 2, top = y + (wh < 505 ? 54 : 84), h = bottom - top,
      rh = (h - 43) / 4;
  if (!hit) {
    roundbox(x, y, w, top - y - 9, 10, 0x19374c);
    fit(x + 16, y + 9, w - 32, "CPU Fan1    /    PWM curve", ink, 18);
    if (wh >= 505)
      fit(x + 16, y + 39, w - 32,
          driver_curve ? "Driver control. Lower thresholds or raise speed "
                         "where supported."
                       : fan_support,
          dim, 15);
  }
  if (!curve_read) {
    if (!hit) {
      roundbox(x, top, w, h, 10, panel);
      fit(x + 18, top + 14, w - 40, "Fan controller", mint, 17);
      const char *fields[] = {
          "CPU Fan1 Smart Fan Control", "CPU Fan1 fan type select",
          "CPU Fan1 temperature source select", "SYS Fan1 fan type select",
          "SYS Fan1 temperature source select"};
      for (int i = 0; i < 5 && top + 50 + i * 39 < bottom - 72; i++) {
        const char *v = snapshot_value(fields[i]);
        fit(x + 18, top + 50 + i * 39, w * 2 / 3 - 24, fields[i], ink, 15);
        fit(x + w * 2 / 3, top + 50 + i * 39, w / 3 - 20, v ? v : "Unavailable",
            v ? mint : dim, 15);
      }
    }
    BTN(x + 15, bottom - 45, 130, "Sensors", B_TAB + MONITOR, 1, 0);
    BTN(x + 156, bottom - 45, 146, "Setup options", B_TAB + SETUP, 1, 0);
    return;
  }
  int writable_curve = driver_curve || !guide_waiting;
  if (!hit) {
    roundbox(x, top, w / 2 - 6, h, 8, panel);
    fit(x + 14, top + 7, w / 2 - 32,
        driver_curve ? "CPU Fan1   /   Driver PWM"
        : curve_read ? "CPU Fan1   /   Stored PWM draft"
                     : "CPU Fan1   /   Example only (no reading)",
        mint, 16);
    int gx = x + 50, gw = w / 2 - 80, gy = top + 42, gh = h - 86;
    for (int i = 0; i < 3; i++) {
      int py = gy + i * gh / 2;
      box(gx, py, gw, 1, 0x345069);
      text(gx - 7, py - 10,
           i == 0   ? "100%"
           : i == 1 ? "50%"
                    : "0%",
           12, dim, 1);
    }
    for (int i = 1; i < 4; i++)
      line(gx + baseline_temp[i - 1] * gw / 95,
           gy + gh - baseline_pwm[i - 1] * gh / 100,
           gx + baseline_temp[i] * gw / 95,
           gy + gh - baseline_pwm[i] * gh / 100, 0x7389a3);
    int px = 0, py = 0;
    for (int i = 0; i < 4; i++) {
      int xx = gx + temps[i] * gw / 95, yy = gy + gh - duty[i] * gh / 100;
      if (i)
        line(px, py, xx, yy, mint);
      roundbox(xx - 5, yy - 5, 11, 11, 5, i == point ? 0xffc483 : mint);
      px = xx;
      py = yy;
    }
    text(gx, bottom - 28, "0 C", 13, dim, 1);
    text(gx + gw / 2, bottom - 28, "Temperature", 13, dim, 1);
    text(gx + gw, bottom - 28, "95 C", 13, dim, 1);
    fit(mid + 10, top + 7, w / 2 - 146,
        driver_curve     ? "Temp / PWM"
        : writable_curve ? "Target"
                         : "Read only",
        ink, 15);
  }
  for (int i = 0; i < 4; i++) {
    int yy = top + 37 + i * rh + (rh - 31) / 2, cw = (w / 2 - 70) / 2;
    snprintf(buf, sizeof buf, "P%d", i + 1);
    BTN(mid + 8, yy, 45, buf, B_POINT + i, 1, i == point);
    for (int j = 0; j < 2; j++) {
      int xx = mid + 60 + cw * j;
      if (!hit) {
        snprintf(buf, sizeof buf, "%d%s", j ? duty[i] : temps[i],
                 j ? "%" : " C");
        text(xx + cw / 2, yy + 4, buf, 15, i == point ? mint : ink, 1);
      }
      int enabled =
          writable_curve && (j || i || baseline_temp[0]) &&
          (j || !driver_curve || temp_choice(i, baseline_temp[i]) >= 0);
      BTN(xx, yy, 28, "-", B_CURVE + i * 4 + j * 2, enabled, 0);
      BTN(xx + cw - 28, yy, 28, "+", B_CURVE + i * 4 + j * 2 + 1, enabled, 0);
    }
  }
  BTN(x + w - 122, top + 1, 120, "Stage curve", B_FADD, writable_curve, 1);
#undef BTN
}
