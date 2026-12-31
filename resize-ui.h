// SPDX-License-Identifier: GPL-2.0-or-later
// Coordinates are in bytes. Only the numeric editor and slider round values.
enum {
  R_ADD = 10500,
  R_ALIGN,
  R_RESET,
  R_SPAN,
  R_EDIT = 10510,
  R_DEC = 10520,
  R_INC = 10530
};
static struct {
  Bytes lo, hi, start, len, unit;
  int field, drag, dx, gap, align, typing;
  char entry[32];
} rz;
static int range_x(void) { return width / 2 - 284; }
static int range_y(void) { return height / 2 - 199; }
static Bytes rz_end(void) { return rz.start + rz.len; }
static Bytes rz_field(int i) {
  return !i ? rz.start - rz.lo : i == 1 ? rz.len : rz.hi - rz_end();
}
static int rz_pixel(Bytes v) {
  return range_x() + 30 + (int)round((v - rz.lo) * 508. / (rz.hi - rz.lo));
}
static void rz_region(int gap) {
  Slice *s = layout.parts + sel;
  rz.gap = gap;
  rz.start = s->start;
  rz.len = s->size;
  rz.field = 1;
  rz.typing = rz.drag = 0;
  *dm_error = 0;
  rz.lo = s->start;
  rz.hi = s->start + s->size;
  if (gap >= 0) {
    Slice *p = layout.parts + gap;
    rz.lo = p->start;
    rz.hi = p->start + p->size;
    rz.start = (rz.lo + 1048575) / 1048576 * 1048576;
    if (rz.start < 1048576)
      rz.start = 1048576;
  } else {
    if (sel && !s[-1].number)
      rz.lo = s[-1].start;
    if (sel + 1 < layout.count && !s[1].number)
      rz.hi += s[1].size;
  }
}
static void rz_open(void) {
  rz.unit = disk_binary ? 1048576 : 1000000;
  rz.align = disk_binary;
  rz_region(-1);
  dialog = 4;
}
static Bytes rz_snap(Bytes n) {
  Bytes step = rz.align ? 1048576 : layout.sector;
  return (n + step / 2) / step * step;
}
static int rz_set(int field, Bytes v, int snap) {
  Bytes start = rz.start, len = rz.len;
  if (v > rz.hi - rz.lo)
    return dm_fail("Outside the available space.");
  if (field == 0)
    start = snap ? rz_snap(rz.lo + v) : rz.lo + v;
  else if (field == 1)
    len = snap ? rz_snap(v) : v;
  else {
    Bytes end = rz.hi - v;
    if (snap && v)
      end = rz_snap(end);
    if (end <= start)
      return dm_fail("Leave room for the partition.");
    len = end - start;
  }
  if (start < rz.lo || start > rz.hi || len > rz.hi - start || len < 16777216)
    return dm_fail("Outside the span or smaller than 16 MiB.");
  rz.start = start;
  rz.len = len;
  *dm_error = 0;
  return 1;
}
static int rz_finish(void) {
  if (!rz.typing)
    return 1;
  char *end;
  double n = strtod(rz.entry, &end);
  if (!*rz.entry || *end || !isfinite(n) || n < 0 ||
      n > (double)layout.size / rz.unit)
    return dm_fail("Enter a valid positive amount or zero.");
  Bytes val = (Bytes)round(n * rz.unit / layout.sector) * layout.sector;
  if (!rz_set(rz.field, val, 1))
    return 0;
  rz.typing = 0;
  return 1;
}
static int rz_valid(void) {
  Slice *s = layout.parts + sel;
  if (rz.start == s->start)
    return rz.len != s->size;
  return rz.start >= 1048576 &&
         (rz_end() <= s->start || rz.start >= s->start + s->size);
}
static void rz_action(int id) {
  if (id == D_CANCEL) {
    dialog = 0;
    rz.drag = 0;
    return;
  }
  if (id == R_RESET) {
    rz_open();
    return;
  }
  if (id == R_ALIGN) {
    rz.align = !rz.align;
    if (rz.typing) {
      rz_finish();
      rz.typing = 1;
    }
    return;
  }
  if (id == R_SPAN) {
    if (!rz_finish())
      return;
    Bytes requested = rz.len;
    for (int i = rz.gap + 1; i < layout.count; i++) {
      Slice *p = layout.parts + i;
      Bytes start = (p->start + 1048575) / 1048576 * 1048576;
      if (!p->number && start >= 1048576 &&
          start + requested <= p->start + p->size) {
        rz_region(i);
        rz.len = requested;
        return;
      }
    }
    if (rz.gap < 0)
      dm_fail("No separate free span fits this partition.");
    else
      rz_region(-1);
    return;
  }
  if (!rz_finish())
    return;
  if (id == R_ADD) {
    Slice *s = layout.parts + sel;
    if (!armed) {
      dm_fail("Enable writes first.");
      return;
    }
    if (!rz_valid()) {
      dm_fail("Select a new size or a non-overlapping free span.");
      return;
    }
    int move = rz.start != s->start;
    char size[40], start[40];
    snprintf(size, sizeof size, "%lluB", rz.len);
    snprintf(start, sizeof start, "%lluB", rz.start);
    int before = queued;
    if ((rz.len < s->size &&
         !enqueue(&layout, sel, DM_RESIZE, size, disk_binary)) ||
        (move && !enqueue(&layout, sel, DM_MOVE, start, disk_binary)) ||
        (rz.len > s->size &&
         !enqueue(&layout, sel, DM_RESIZE, size, disk_binary))) {
      queued = before;
    } else {
      dialog = 0;
      strcpy(disk_status, "Added. Open Queue to review and apply.");
    }
  } else if (id >= R_EDIT && id <= R_INC + 2) {
    rz.field = id % 10;
    if (id >= R_DEC) {
      Bytes v = rz_field(rz.field),
            step = rz.align ? 1048576 : rz.unit / layout.sector * layout.sector;
      rz_set(rz.field, id >= R_INC ? v + step : v < step ? 0 : v - step, 0);
    }
  }
}
static int rz_hit(void) {
  int x = mx - range_x(), y = my - range_y();
  if (x < 20 || x >= 548)
    return -1;
  if (y >= 127 && y < 235) {
    int i = (y - 127) / 36;
    return (x >= 502 ? R_INC : x >= 458 ? R_DEC : R_EDIT) + i;
  }
  if (y >= 242 && y < 272)
    return x < 284 ? R_ALIGN : R_SPAN;
  if (y >= 347 && y < 380)
    return x < 150 ? R_RESET : x >= 404 ? R_ADD : x >= 278 ? D_CANCEL : -1;
  return -1;
}
static void rz_pointer(int left, int pressed) {
  if (!left) {
    rz.drag = 0;
    return;
  }
  int a = rz_pixel(rz.start), b = rz_pixel(rz_end());
  if (!pressed && inside(range_x() + 18, range_y() + 43, 532, 52) &&
      rz_finish()) {
    rz.drag = abs(mx - a) <= 10   ? 1
              : abs(mx - b) <= 10 ? 2
              : mx > a && mx < b  ? 3
                                  : 0;
    rz.dx = mx - a;
    return;
  }
  if (!rz.drag)
    return;
  int px = clamp(mx - range_x() - 30 - (rz.drag == 3 ? rz.dx : 0), 0, 508);
  Bytes v = rz.lo + round((rz.hi - rz.lo) * (px / 508.));
  if (rz.drag == 3 || rz.drag == 1) {
    Bytes end = rz.hi - rz.len;
    v = rz_snap(v);
    if (v > end)
      v = end;
    if (v < rz.lo)
      v = rz.lo;
    rz_set(0, v - rz.lo, 0);
  } else if (rz.drag == 2) {
    if (v > rz.start) {
      Bytes len = px == 508 ? rz.hi - rz.start : rz_snap(v - rz.start);
      if (len <= rz.hi - rz.start)
        rz_set(1, len, 0);
    }
  }
}
static void rz_key(char *buf, int n) {
  if (*buf == 27) {
    rz_action(D_CANCEL);
    return;
  }
  for (int i = 0; i < n; i++) {
    unsigned char c = buf[i];
    if (c == 13) {
      rz_action(R_ADD);
      return;
    }
    if (c == 9) {
      rz_action(R_EDIT + (rz.field + 1) % 3);
      continue;
    }
    if (c == '+' || c == '-') {
      rz_action((c == '+' ? R_INC : R_DEC) + rz.field);
      continue;
    }
    if (!isdigit(c) && c != '.' && c != 127 && c != 8)
      continue;
    if (!rz.typing) {
      rz.entry[0] = 0;
      rz.typing = 1;
    }
    size_t len = strlen(rz.entry);
    *dm_error = 0;
    if (c == 8 || c == 127) {
      if (len)
        rz.entry[len - 1] = 0;
    } else if (len < 17) {
      rz.entry[len] = c;
      rz.entry[len + 1] = 0;
    }
    rz_finish();
    rz.typing = 1;
  }
}
static void rz_draw(void) {
  int x = range_x(), y = range_y(), a = rz_pixel(rz.start),
      b = rz_pixel(rz_end());
  Slice *s = layout.parts + sel;
  const char *u = disk_binary ? "MiB" : "MB";
  char buf[256];
  roundbox(x - 1, y - 1, 570, 400, 13, dim);
  roundbox(x, y, 568, 398, 12, panel);
  snprintf(buf, sizeof buf, "Resize / Move    %s", s->path);
  text(x + 22, y + 10, buf, 18, ink, 0);
  roundbox(x + 20, y + 43, 528, 52, 6, bg);
  if (rz.gap < 0)
    box(rz_pixel(s->start), y + 47,
        rz_pixel(s->start + s->size) - rz_pixel(s->start), 44, 0x3e566c);
  box(a, y + 49, b > a ? b - a : 1, 40, mint);
  if (b - a > 12)
    box(a + 5, y + 54, b - a - 10, 30, 0x214455);
  for (int i = 0; i < 2; i++) {
    int edge = i ? b : a, dir = i ? 1 : -1;
    line(edge, y + 61, edge + dir * 7, y + 68, ink);
    line(edge + dir * 7, y + 68, edge, y + 75, ink);
  }
  if (b - a > 130) {
    snprintf(buf, sizeof buf, "%.2f %s", rz.len / (double)rz.unit, u);
    text((a + b) / 2, y + 57, buf, 14, ink, 1);
  }
  snprintf(buf, sizeof buf, "Current %.2f %s    /    Max in place %.2f %s",
           s->size / (double)rz.unit, u,
           (rz.gap < 0 ? rz.hi - s->start : rz.hi - rz.start) / (double)rz.unit,
           u);
  fit(x + 22, y + 98, 520, buf, dim, 13);
  const char *labels[] = {"Free space preceding", "New size",
                          "Free space following"};
  for (int i = 0; i < 3; i++) {
    int top = y + 127 + i * 36;
    snprintf(buf, sizeof buf, "%s (%s)", labels[i], u);
    text(x + 23, top + 3, buf, 14, ink, 0);
    roundbox(x + 267, top, 185, 29, 5, rz.field == i ? 0x28546a : bg);
    snprintf(buf, sizeof buf, "%.3f", rz_field(i) / (double)rz.unit);
    if (i == rz.field)
      input_text(x + 276, top + 3, 168, rz.typing ? rz.entry : buf);
    else
      fit(x + 276, top + 3, 168, buf, ink, 15);
    d_button(x + 458, top, 42, "-", ink, 1);
    d_button(x + 504, top, 42, "+", ink, 1);
  }
  d_button(x + 21, y + 242, 253, rz.align ? "Align to MiB" : "Align to sector",
           mint, 1);
  d_button(x + 285, y + 242, 261,
           rz.gap < 0 ? "Find move destination" : "Next span / return", ink, 1);
  snprintf(buf, sizeof buf, "Start %.3f %s    /    End %.3f %s    /    %s",
           rz.start / (double)rz.unit, u, rz_end() / (double)rz.unit, u,
           rz.gap < 0 ? "Local span" : "Free span");
  fit(x + 22, y + 277, 522, buf, dim, 13);
  const char *msg =
      rz.start != s->start
          ? (!rz_valid() ? "Overlap blocked. Choose a separate free span."
             : rz.len != s->size
                 ? "Two queued edits. Moving system volumes may break boot."
                 : "Moving a system partition may break boot.")
          : "Drag left to move, right to resize. 16 MiB floor. Files must fit.";
  fit(x + 22, y + 306, 522, *dm_error ? dm_error : msg,
      *dm_error || rz.start != s->start ? 0xffc18c : ink, 13);
  d_button(x + 21, y + 347, 120, "Reset", dim, 1);
  d_button(x + 278, y + 347, 115, "Cancel", ink, 1);
  d_button(x + 404, y + 347, 143, "Add to queue", mint,
           armed && (rz_valid() || rz.typing));
}
