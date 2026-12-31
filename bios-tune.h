// SPDX-License-Identifier: GPL-2.0-or-later
#include "fw-plan.h"
static int review_pos, review_top, point, xpick, xcount, xmanual, fmanual;
static int temps[4], duty[4], baseline_pwm[4], driver_curve, curve_read;
static FwOption *xmp, *levels[4];
static char profiles[16][128], tune_msg[200], xread[128], manual_profile[128];
static int manual_temp[4], manual_duty[4];
static int review_count(void) { return planned + xmanual + fmanual; }
static FwOption *unique_option(const char *name) {
  FwOption *found = NULL;
  for (int i = 0; i < option_count; i++)
    if (!strcasecmp(options_fw[i].name, name)) {
      if (found)
        return NULL;
      found = options_fw + i;
    }
  return found;
}
static int choice_index(FwOption *o, const char *want) {
  char v[128];
  for (int i = 0; fw_choice(o, i, v); i++)
    if (!strcmp(v, want))
      return i;
  return -1;
}
static const char *snapshot_value(const char *name) {
  const char *v = NULL;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if ((r->kind != 'P' && r->kind != 'I') || strcasecmp(name, r->name) ||
        !strcmp(r->value, "Unknown"))
      continue;
    if (v && strcmp(v, r->value))
      return NULL;
    v = r->value;
  }
  return v;
}
static int percent_choice(int i, int n) {
  char v[12];
  snprintf(v, sizeof v, "%d%%", n);
  return choice_index(levels[i], v);
}
static int valid_curve(int *t, int *d) {
  for (int i = 0; i < 4; i++)
    if (t[i] < 10 || t[i] > 95 || d[i] < 1 || d[i] > 100 ||
        (i && (t[i] <= t[i - 1] || d[i] < d[i - 1])))
      return 0;
  return 1;
}
static void tune_load(void) {
  point = xpick = xcount = 0;
  FwOption *a = unique_option("A-XMP"), *b = unique_option("XMP");
  xmp = a && b ? NULL : a ? a : b;
  const char *v = xmp ? xmp->value : snapshot_value("A-XMP");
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
  for (int i = 0; i < xcount; i++)
    if (!strcmp(profiles[i], xread))
      xpick = i;
  driver_curve = curve_read = 1;
  for (int i = 0; i < 4; i++) {
    char name[80], check[32];
    snprintf(name, sizeof name, "CPU Fan1 level %d Temperature", i + 1);
    FwOption *t = unique_option(name);
    const char *tv = snapshot_value(name);
    snprintf(name, sizeof name, "CPU Fan1 level %d Fan Speed", i + 1);
    FwOption *d = levels[i] = unique_option(name);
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
        driver_curve = 0;
      snprintf(check, sizeof check, "%d%%", duty[i]);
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
  if (!valid_curve(temps, duty))
    driver_curve = curve_read = 0;
  if (!driver_curve) {
    const char *mode = snapshot_value("CPU Fan1 fan type select");
    if (!mode || strcmp(mode, "PWM Mode"))
      curve_read = 0;
  }
  if (!curve_read)
    for (int i = 0; i < 4; i++) {
      temps[i] = 30 + 15 * i;
      duty[i] = 40 + 20 * i;
    }
  memcpy(baseline_pwm, duty, sizeof duty);
}
static int review_rows(void) { return (wh - 255) / row_height(); }
static void review_scroll(int delta) {
  review_pos =
      clamp(review_pos + delta, 0, review_count() ? review_count() - 1 : 0);
  review_top = clamp(review_top, review_pos - review_rows() + 1, review_pos);
}
static int tune_action(int id) {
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
    if (!driver_curve)
      temps[point] = clamp(temps[point] + (id == B_TUP ? 1 : -1),
                           point ? temps[point - 1] + 1 : 10,
                           point == 3 ? 95 : temps[point + 1] - 1);
  } else if (id == B_DDOWN || id == B_DUP) {
    int step = id == B_DUP ? 1 : -1;
    for (int n = duty[point] + step; n >= 1 && n <= 100; n += step) {
      if ((point && n < duty[point - 1]) || (point < 3 && n > duty[point + 1]))
        break;
      if (driver_curve &&
          (n < baseline_pwm[point] || percent_choice(point, n) < 0))
        continue;
      duty[point] = n;
      break;
    }
  } else if (id == B_FADD) {
    if (!driver_curve) {
      fmanual = 1;
      memcpy(manual_temp, temps, sizeof temps);
      memcpy(manual_duty, duty, sizeof duty);
    } else {
      for (int i = 0; i < planned; i++)
        if (!strncasecmp(fw_queue[i].before.name, "CPU Fan1 level ", 15)) {
          strcpy(tune_msg, "Remove the staged fan rows in Review before "
                           "replacing the curve.");
          return 1;
        }
      if (planned + 4 > 16 || !memcmp(baseline_pwm, duty, sizeof duty)) {
        strcpy(
            tune_msg,
            "Raise a speed using driver choices. Leave four queue slots free.");
        return 1;
      }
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
    if (!hit) {
      snprintf(buf, sizeof buf,
               "%d driver changes    /    %d manual plans    /    Select a row "
               "to remove",
               planned, xmanual + fmanual);
      fit(x + 6, y, w - 12, buf, mint, 16);
      if (!count)
        fit(x + 8, y + 65, w - 16,
            "No pending changes. Stage a profile or fan curve in Tune, or a "
            "setting in Advanced.",
            ink, 16);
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
        label = "Manual setup   /   XMP";
        snprintf(buf, sizeof buf, "%s  ->  %s", xread, manual_profile);
      } else {
        label = "Manual setup   /   CPU fan (C / %)";
        *buf = 0;
        for (int j = 0; j < 4; j++)
          snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%d/%d  ",
                   manual_temp[j], manual_duty[j]);
      }
      fw_row(top, i, label, buf, i == review_pos);
    }
    BTN(x, bottom - 32, 97, "Remove", B_REMOVE, count, 0);
    BTN(x + 104, bottom - 32, 94, "Clear all", B_EMPTY, count, 0);
    BTN(x + w - 126, bottom - 32, 126, "Apply", B_APPLY, bios_allowed(B_APPLY),
        1);
    if (!hit && review_pos < planned) {
      FwOption *o = &fw_queue[review_pos].before;
      snprintf(buf, sizeof buf, "%s/%s  |  %s -> %s", o->provider, o->key,
               o->value, fw_queue[review_pos].after);
      fit(x + 4, bottom - 64, w - 8, buf, dim, 14);
    }
    if (!hit)
      fit(x + 212, bottom - 29, w - 346,
          xmanual || fmanual ? "Manual plans require motherboard setup."
                             : "Sequential writes. No rollback.",
          0xffcd97, 14);
    return;
  }
  int mid = x + w / 2, top = y + 84, h = bottom - top, rh = (h - 43) / 4;
  if (!hit) {
    roundbox(x, y, w, 74, 9, 0x19374c);
    snprintf(buf, sizeof buf, "XMP   /   %s", xread);
    fit(x + 14, y + 8, w - 350, buf, ink, 18);
    fit(x + 14, y + 40, w - 28,
        xmp ? "Driver profile. An unstable memory profile can prevent startup."
            : "Manual draft only. Reboot to the MSI USB page or firmware "
              "setup.",
        0xffcd97, 14);
    fit(x + w - 277, y + 10, 145, profiles[xpick], mint, 16);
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
    int px = 0, py = 0;
    for (int i = 0; i < 4; i++) {
      int xx = gx + (temps[i] - 10) * gw / 85,
          yy = gy + gh - duty[i] * gh / 100;
      if (i)
        line(px, py, xx, yy, mint);
      roundbox(xx - 5, yy - 5, 11, 11, 5, i == point ? 0xffc483 : mint);
      px = xx;
      py = yy;
    }
    text(gx, bottom - 28, "10 C", 13, dim, 1);
    text(gx + gw / 2, bottom - 28, "Temperature", 13, dim, 1);
    text(gx + gw, bottom - 28, "95 C", 13, dim, 1);
    fit(mid + 10, top + 7, w / 2 - 146,
        driver_curve ? "Raise duty" : "Manual plan", ink, 15);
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
      int enabled = j || !driver_curve;
      BTN(xx, yy, 28, "-", B_CURVE + i * 4 + j * 2, enabled, 0);
      BTN(xx + cw - 28, yy, 28, "+", B_CURVE + i * 4 + j * 2 + 1, enabled, 0);
    }
  }
  BTN(x + w - 122, top + 1, 120, "Stage curve", B_FADD, 1, 1);
  BTN(x + w - 321, y + 6, 35, "-", B_XPREV, 1, 0);
  BTN(x + w - 166, y + 6, 35, "+", B_XNEXT, 1, 0);
  BTN(x + w - 121, y + 6, 113, "Stage XMP", B_XADD,
      strcmp(profiles[xpick], xread), 1);
#undef BTN
}
