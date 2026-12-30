/* Copyright (C) 2004 Bart
 * Copyright (C) 2010 Curtis Gedak
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, see <http://www.gnu.org/licenses/>.
 */
// GPL-2.0-or-later. ReBit, 2026-12-30. Flat framebuffer adaptation of
// GParted 1.7.0 DrawingAreaVisualDisk::calc_length and on_size_allocate.
#include "disk.h"
enum {
  D_PREV = 10000,
  D_NEXT,
  D_REFRESH,
  D_UNITS,
  D_WRITE,
  D_CANCEL,
  D_REVIEW,
  D_APPLY,
  D_FS,
  D_OP = 10020,
  D_ROW = 10100
};
static Layout layout;
static char devices[128][80], disk_status[256], choice[80], verify[80];
static int ndev, current, sel, first, armed, dialog, operation, format_index;
static const char *formats[] = {"ext4", "fat32", "exfat"};
static int disk_rows(void) { return (wh - 243) / 29; }
static void disk_select(int i) {
  if (!layout.count)
    return;
  sel = clamp(i, 0, layout.count - 1);
  first = clamp(first, sel - disk_rows() + 1, sel);
}
static void disk_load(void) {
  armed = first = sel = dialog = 0;
  *disk_status = 0;
  memset(&layout, 0, sizeof layout);
  if (!ndev) {
    strcpy(disk_status, "No drives found. Connect a drive and refresh.");
    return;
  }
  if (!dm_scan(&layout, devices[current])) {
    strcpy(disk_status, dm_error);
    return;
  }
  if (dm_in_use(&layout))
    dm_lock(&layout, "In use. Close Files, then refresh.");
  for (int i = 0; i < layout.count; i++)
    if (layout.parts[i].number) {
      disk_select(i);
      break;
    }
}
static void disk_refresh(void) {
  DIR *dir = opendir("/sys/block");
  ndev = current = 0;
  struct dirent *e;
  while (dir && ndev < 128 && (e = readdir(dir))) {
    char node[272];
    snprintf(node, sizeof node, "/dev/%s", e->d_name);
    if (dm_whole(node)) {
      if (!strcmp(layout.node, node))
        current = ndev;
      strcpy(devices[ndev++], node);
    }
  }
  if (dir)
    closedir(dir);
  disk_load();
}
static int map_widths[256];
static int map_gap(void) { return layout.count > ww / 16 ? 0 : 3; }
static void disk_map(void) {
  int count = layout.count, available = ww - 32;
  if (!count || !layout.size)
    return;
  int gap = map_gap(), min = 10, calced, px;
  do {
    px = available - (count - 1) * gap;
    calced = available;
    do {
      px -= calced - available;
      calced = (count - 1) * gap;
      for (int i = 0; i < count; i++) {
        double fraction = layout.parts[i].size / (double)layout.size;
        int len = (int)round(px * fraction);
        map_widths[i] = len < min ? min : len;
        calced += map_widths[i];
      }
    } while (calced > available && px > 0);
    min--;
  } while (px <= 0 && min > 0);
  for (int i = 0; calced < available; i = (i + 1) % count, calced++)
    map_widths[i]++;
}
static unsigned slice_color(Slice *s) {
  if (!s->number)
    return 0x718098;
  if (!strncmp(s->fs, "ext", 3))
    return 0x58cead;
  if (strstr(s->fs, "fat"))
    return 0xffc979;
  if (!strcmp(s->fs, "ntfs"))
    return 0x88bfff;
  if (!strcmp(s->fs, "btrfs"))
    return 0xba9bf1;
  return 0x96aabe;
}
static void d_button(int x, int y, int w, const char *title, unsigned color,
                     int enabled) {
  roundbox(x, y, w, 29, 6,
           enabled ? (inside(x, y, w, 29) ? 0x365570 : 0x24374e) : 0x172334);
  text(x + w / 2, y + 3, title, 13, enabled ? color : 0x76879c, 1);
}
static int disk_hit(void) {
  int x = mx - wx, y = my - wy;
  if (y >= 49 && y < 78) {
    if (x >= 14 && x < 44)
      return D_PREV;
    if (x >= 48 && x < 78)
      return D_NEXT;
    if (x >= ww - 245 && x < ww - 177)
      return D_REFRESH;
    if (x >= ww - 171 && x < ww - 104)
      return D_UNITS;
    if (x >= ww - 98 && x < ww - 12)
      return D_WRITE;
  }
  if (y >= 86 && y < 142) {
    int at = 16;
    for (int i = 0; i < layout.count; i++) {
      if (x >= at && x < at + map_widths[i])
        return D_ROW + i;
      at += map_widths[i] + map_gap();
    }
  }
  if (y >= 171 && (y - 171) / 29 < disk_rows() &&
      first + (y - 171) / 29 < layout.count)
    return D_ROW + first + (y - 171) / 29;
  if (y >= wh - 67 && y < wh - 38 && x >= 14 && x < ww - 14) {
    int i = (x - 14) * 4 / (ww - 28);
    return D_OP + (!i && !strcmp(layout.table, "none") ? DM_INIT : i);
  }
  return -1;
}
static void disks(void) {
  int x = wx + 14, y = wy + 49, right = wx + ww;
  char buf[512], size[32];
  d_button(x, y, 30, "<", ink, current > 0);
  d_button(x + 34, y, 30, ">", ink, current + 1 < ndev);
  dm_size(size, layout.size, binary_units);
  snprintf(buf, sizeof buf, "%d/%d   %s   %s   %s   %s", ndev ? current + 1 : 0,
           ndev, layout.node, size, layout.table, layout.model);
  fit(wx + 88, y + 3, ww - 340, buf, ink, 14);
  d_button(right - 245, y, 68, "Refresh", ink, 1);
  d_button(right - 171, y, 67, binary_units ? "MiB/GiB" : "MB/GB", mint, 1);
  d_button(right - 98, y, 86,
           *layout.lock ? "Locked"
           : armed      ? "Writes on"
                        : "Writes off",
           armed ? 0xffbb77 : mint, layout.count && !*layout.lock);
  disk_map();
  int at = x + 2;
  for (int i = 0; i < layout.count; i++) {
    Slice *s = &layout.parts[i];
    int w = map_widths[i];
    if (i == sel)
      box(at - 1, wy + 85, w + 2, 58, mint);
    box(at, wy + 86, w, 56, i == sel ? 0x233f50 : 0x1b2b41);
    box(at, wy + 86, w, 5, slice_color(s));
    if (w > 54) {
      fit(at + 7, wy + 93, w - 11, *s->name ? s->name : s->path, ink, 14);
      dm_size(size, s->size, binary_units);
      fit(at + 7, wy + 115, w - 11, size, dim, 12);
    }
    at += w + map_gap();
  }
  int wide = ww >= 680;
  int xname = x + (wide ? 155 : 126),
      xfs = x + (wide ? ww * 42 / 100 : ww * 46 / 100),
      xsize = right - (wide ? 235 : 110);
  text(x + 6, wy + 145, "Partition", 12, dim, 0);
  text(xname, wy + 145, "Name", 12, dim, 0);
  text(xfs, wy + 145, "File system", 12, dim, 0);
  text(xsize, wy + 145, "Size", 12, dim, 0);
  if (wide)
    text(right - 126, wy + 145, "Flags", 12, dim, 0);
  for (int j = 0; j < disk_rows() && j + first < layout.count; j++) {
    int i = first + j;
    Slice *s = &layout.parts[i];
    y = wy + 171 + j * 29;
    if (i == sel || inside(x, y, ww - 28, 28))
      roundbox(x, y, ww - 28, 28, 5, i == sel ? 0x244457 : panel);
    box(x + 7, y + 8, 4, 12, slice_color(s));
    fit(x + 17, y + 2, xname - x - 22, s->path, ink, 13);
    fit(xname, y + 2, xfs - xname - 6, *s->name ? s->name : "-", ink, 13);
    fit(xfs, y + 2, xsize - xfs - 5,
        *s->fs      ? s->fs
        : s->number ? "Unknown"
                    : "-",
        slice_color(s), 13);
    dm_size(size, s->size, binary_units);
    text(xsize, y + 2, size, 13, ink, 0);
    if (wide)
      fit(right - 126, y + 2, 107, s->flags, dim, 12);
  }
  for (int i = 0; i < 4; i++) {
    int op = !i && !strcmp(layout.table, "none") ? DM_INIT : i;
    int w = (ww - 28) / 4;
    d_button(x + i * w, wy + wh - 67, w - 5, dm_verbs[op],
             i == 3   ? 0xff9c94
             : i == 0 ? mint
                      : ink,
             armed && dm_allowed(&layout, sel, op));
  }
  Slice *s = &layout.parts[sel];
  snprintf(buf, sizeof buf, "%d/%d   %s   /   Start %llu B   /   Label: %s",
           sel + 1, layout.count, s->path, s->start,
           *s->label ? s->label : "-");
  fit(x, wy + wh - 32, ww - 28,
      *disk_status   ? disk_status
      : *layout.lock ? layout.lock
                     : buf,
      *disk_status || *layout.lock ? 0xffce86 : dim, 13);
}
static int disk_dialog_hit(void) {
  int x = width / 2 - 222, y = height / 2 - 128;
  if (inside(x + 167, y + 205, 106, 29))
    return D_CANCEL;
  if (inside(x + 281, y + 205, 140, 29))
    return dialog == 1 ? D_REVIEW : D_APPLY;
  if (dialog == 1 && operation == DM_FORMAT)
    for (int i = 0; i < 3; i++)
      if (inside(x + 23 + 132 * i, y + 105, 125, 29))
        return D_FS + i;
  return -1;
}
static void disk_dialog(void) {
  int x = width / 2 - 222, y = height / 2 - 128;
  char buf[384], size[32];
  Slice *s = &layout.parts[sel];
  dm_size(size, s->size, binary_units);
  roundbox(x - 1, y - 1, 446, 258, 13, 0x607992);
  roundbox(x, y, 444, 256, 12, panel);
  snprintf(buf, sizeof buf, "%s   /   %s", dm_verbs[operation], layout.node);
  text(x + 22, y + 12, buf, 18, ink, 0);
  snprintf(buf, sizeof buf, "%s    %s    %s    %s", s->path, size, s->fs,
           s->name);
  fit(x + 22, y + 44, 400, buf, dim, 14);
  if (dialog == 1) {
    const char *hint =
        operation == DM_CREATE
            ? (binary_units ? "Size in MiB or max (aligned start)"
                            : "Size in MB or max (aligned start)")
        : operation == DM_RENAME
            ? "GPT partition name (up to 36 characters)"
            : "Select a filesystem. Existing data will be erased.";
    text(x + 22, y + 73, hint, 14, ink, 0);
    if (operation == DM_FORMAT) {
      for (int i = 0; i < 3; i++)
        d_button(x + 23 + 132 * i, y + 105, 125, formats[i],
                 i == format_index ? mint : dim, 1);
    } else {
      roundbox(x + 22, y + 104, 398, 31, 5, bg);
      fit(x + 30, y + 108, 380, *choice ? choice : "_", mint, 15);
    }
  } else {
    snprintf(buf, sizeof buf, "%s %s %s   /   %s", dm_verbs[operation], choice,
             operation == DM_CREATE ? (binary_units ? "MiB" : "MB") : "",
             operation == DM_DELETE || operation == DM_FORMAT ||
                     operation == DM_INIT
                 ? "Permanent data loss possible"
                 : "Writes partition table");
    fit(x + 22, y + 73, 400, buf, 0xffae91, 14);
    snprintf(buf, sizeof buf, "Type %.74s to apply this change",
             layout.node + 5);
    text(x + 22, y + 103, buf, 14, ink, 0);
    roundbox(x + 22, y + 132, 398, 31, 5, bg);
    fit(x + 30, y + 135, 380, *verify ? verify : "_", mint, 15);
  }
  fit(x + 22, y + 171, 399, dm_error, 0xffb69b, 13);
  d_button(x + 167, y + 205, 106, "Cancel", ink, 1);
  d_button(x + 281, y + 205, 140, dialog == 1 ? "Review" : "Apply",
           dialog == 1 ? mint : 0xffae91,
           dialog == 1 || !strcmp(verify, layout.node + 5));
}
static void disk_action(int id) {
  if (id == D_CANCEL) {
    dialog = 0;
    return;
  }
  if (id >= D_FS && id < D_FS + 3) {
    format_index = id - D_FS;
    strcpy(choice, formats[format_index]);
    *dm_error = 0;
    return;
  }
  if (id == D_REVIEW) {
    if (dm_valid(&layout, sel, operation, choice, binary_units)) {
      *dm_error = 0;
      dialog = 2;
    }
    return;
  }
  if (id == D_APPLY) {
    if (strcmp(verify, layout.node + 5))
      return;
    Bytes target = layout.parts[sel].start, len;
    if (operation == DM_CREATE)
      dm_range(&layout.parts[sel], layout.sector, choice, binary_units, &target,
               &len);
    int ok = dm_apply(&layout, sel, operation, choice, binary_units);
    char msg[256];
    strcpy(msg,
           ok ? "Applied. Writes off. Refresh This PC in Files." : dm_error);
    disk_refresh();
    if (ok) {
      for (int i = 0; i < layout.count; i++) {
        Slice *s = &layout.parts[i];
        if (s->start <= target && target < s->start + s->size) {
          disk_select(i);
          break;
        }
      }
      if (nvol) {
        int mounted = 0;
        for (int i = 1; i < nvol; i++)
          mounted |= !!*volumes[i].dir;
        if (!mounted)
          scan();
        else
          strcpy(note, "Disk layout changed. Refresh This PC.");
      }
    }
    strcpy(disk_status, msg);
    return;
  }
  *disk_status = 0;
  if (id == D_UNITS)
    binary_units = !binary_units;
  else if (id == D_REFRESH)
    disk_refresh();
  else if (id == D_PREV && current > 0) {
    current--;
    disk_load();
  } else if (id == D_NEXT && current + 1 < ndev) {
    current++;
    disk_load();
  } else if (id >= D_ROW)
    disk_select(id - D_ROW);
  else if (id == D_WRITE && layout.count && !*layout.lock) {
    armed = !armed;
    if (armed)
      strcpy(
          disk_status,
          "Writes on for one change. Select a partition or unallocated space.");
  } else if (id >= D_OP && layout.count) {
    operation = id - D_OP;
    if (*layout.lock)
      return;
    if (!armed) {
      strcpy(disk_status, "Click Writes off to enable one change.");
      return;
    }
    if (!dm_allowed(&layout, sel, operation)) {
      strcpy(disk_status,
             "Select free space for New, or a partition for other actions.");
      return;
    }
    *verify = *choice = *dm_error = 0;
    format_index = 0;
    if (operation == DM_FORMAT)
      strcpy(choice, formats[0]);
    dialog = operation <= DM_FORMAT ? 1 : 2;
  }
}
static void disk_key(char *buf, int n) {
  if (dialog) {
    if (*buf == 27) {
      dialog = 0;
      return;
    }
    char *value = dialog == 1 ? choice : verify;
    for (int i = 0; i < n; i++) {
      unsigned char c = buf[i];
      if (c == 13) {
        disk_action(dialog == 1 ? D_REVIEW : D_APPLY);
        return;
      }
      if (dialog == 1 && operation == DM_FORMAT) {
        if (c == 9)
          disk_action(D_FS + (format_index + 1) % 3);
        continue;
      }
      size_t len = strlen(value);
      if (c == 127 || c == 8) {
        if (len)
          value[len - 1] = 0;
      } else if (c >= 32 && c < 127 && len < 74) {
        value[len] = c;
        value[len + 1] = 0;
      }
    }
  } else if (matches(buf, n, "\033[A"))
    disk_action(D_ROW + (sel ? sel - 1 : 0));
  else if (matches(buf, n, "\033[B"))
    disk_action(D_ROW + sel + 1);
  else if (matches(buf, n, "\033[D"))
    disk_action(D_PREV);
  else if (matches(buf, n, "\033[C"))
    disk_action(D_NEXT);
  else if (n == 1 && *buf == 18)
    disk_action(D_REFRESH);
}
