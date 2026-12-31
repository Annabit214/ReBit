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
  D_QUEUE,
  D_UNDO,
  D_CLEAR,
  D_FS,
  D_OP = 10020,
  D_ROW = 10100
};
static int disk_binary;
static Layout layout;
static char devices[128][80], disk_status[256], choice[80], verify[80];
static int ndev, current, sel, first, armed, dialog, operation, format_index;
static const char *formats[] = {"ext4", "fat32", "exfat", "ntfs"};
static int disk_rows(void) { return (wh - 215) / 29; }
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
  if (y >= wh - 38 && y < wh - 7 && x >= ww - 127)
    return D_QUEUE;
  return -1;
}
static void disks(void) {
  int x = wx + 14, y = wy + 49, right = wx + ww;
  char buf[512], size[32];
  d_button(x, y, 30, "<", ink, current > 0);
  d_button(x + 34, y, 30, ">", ink, current + 1 < ndev);
  dm_size(size, layout.size, disk_binary);
  snprintf(buf, sizeof buf, "%d/%d   %s   %s   %s   %s", ndev ? current + 1 : 0,
           ndev, layout.node, size, layout.table, layout.model);
  fit(wx + 88, y + 3, ww - 340, buf, ink, 14);
  d_button(right - 245, y, 68, "Refresh", ink, 1);
  d_button(right - 171, y, 67, disk_binary ? "MiB/GiB" : "MB/GB", mint, 1);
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
      dm_size(size, s->size, disk_binary);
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
    text(right - 126, wy + 145, show_start ? "Start" : "Flags", 12, dim, 0);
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
    dm_size(size, s->size, disk_binary);
    text(xsize, y + 2, size, 13, ink, 0);
    if (wide) {
      dm_size(size, s->start, disk_binary);
      fit(right - 126, y + 2, 107, show_start ? size : s->flags, dim, 12);
    }
  }
  snprintf(buf, sizeof buf, "Queue (%d)", queued);
  d_button(right - 127, wy + wh - 38, 112, buf, mint, queued);
  Slice *s = &layout.parts[sel];
  snprintf(buf, sizeof buf,
           "Right-click for actions    %d/%d   %s   /   Start %llu B   /   "
           "Label: %s",
           sel + 1, layout.count, s->path, s->start,
           *s->label ? s->label : "-");
  fit(x, wy + wh - 35, ww - 150,
      *disk_status   ? disk_status
      : *layout.lock ? layout.lock
                     : buf,
      *disk_status || *layout.lock ? 0xffce86 : dim, 13);
}
#include "resize-ui.h"
static int dmx, dmy;
static int context_ops[] = {DM_CREATE, DM_RESIZE, DM_RENAME, DM_FORMAT,
                            DM_CHECK,  DM_REPAIR, DM_DELETE};
static void disk_context(void) {
  int id = disk_hit();
  if (id < D_ROW || id >= D_ROW + layout.count)
    return;
  disk_select(id - D_ROW);
  context_ops[0] = !strcmp(layout.table, "none") ? DM_INIT : DM_CREATE;
  dmx = clamp(mx, 5, width - 223);
  dmy = clamp(my, 5, height - 332);
  dialog = 3;
}
static int disk_context_hit(void) {
  if (!inside(dmx + 6, dmy + 35, 205, 9 * 30))
    return D_CANCEL;
  int i = (my - dmy - 35) / 30;
  if (i == 7)
    return D_WRITE;
  if (i == 8)
    return D_QUEUE;
  int op = context_ops[i];
  return dm_allowed(&layout, sel, op) ? D_OP + op : D_CANCEL;
}
static void disk_context_draw(void) {
  roundbox(dmx - 1, dmy - 1, 219, 315, 10, dim);
  roundbox(dmx, dmy, 217, 313, 10, panel);
  fit(dmx + 14, dmy + 6, 190, layout.parts[sel].path, dim, 13);
  for (int i = 0; i < 9; i++) {
    int op = i < 7 ? context_ops[i] : -1;
    int top = dmy + 35 + i * 30;
    int enabled = i == 7   ? !*layout.lock
                  : i == 8 ? queued
                           : dm_allowed(&layout, sel, op);
    const char *title = i == 7   ? (armed ? "Disable writes" : "Enable writes")
                        : i == 8 ? "Review queue"
                        : op == DM_RESIZE ? "Resize / Move"
                        : op == DM_CHECK  ? "Check filesystem"
                        : op == DM_REPAIR ? "Repair filesystem"
                                          : dm_verbs[op];
    if (enabled && inside(dmx + 6, top, 205, 30))
      roundbox(dmx + 6, top, 205, 29, 5, 0x32526e);
    text(dmx + 17, top + 3, title, 14,
         !enabled                             ? 0x77879c
         : op == DM_DELETE || op == DM_REPAIR ? 0xffad9c
         : i >= 7                             ? mint
                                              : ink,
         0);
  }
}
static int disk_dialog_hit(void) {
  if (dialog == 3)
    return disk_context_hit();
  if (dialog == 4)
    return rz_hit();
  int x = width / 2 - 222, y = height / 2 - 128;
  if (dialog == 2 && inside(x + 16, y + 205, 68, 29))
    return D_UNDO;
  if (dialog == 2 && inside(x + 89, y + 205, 68, 29))
    return D_CLEAR;
  if (inside(x + 167, y + 205, 106, 29))
    return D_CANCEL;
  if (inside(x + 281, y + 205, 140, 29))
    return dialog == 1 ? D_REVIEW : D_APPLY;
  if (dialog == 1 && operation == DM_FORMAT)
    for (int i = 0; i < 4; i++)
      if (inside(x + 23 + 100 * i, y + 105, 95, 29))
        return D_FS + i;
  return -1;
}
static void disk_dialog(void) {
  if (dialog == 3) {
    disk_context_draw();
    return;
  }
  if (dialog == 4) {
    rz_draw();
    return;
  }
  int x = width / 2 - 222, y = height / 2 - 128;
  char buf[384], size[32];
  Slice *s = &layout.parts[sel];
  dm_size(size, s->size, disk_binary);
  roundbox(x - 1, y - 1, 446, 258, 13, 0x607992);
  roundbox(x, y, 444, 256, 12, panel);
  if (dialog == 1) {
    snprintf(buf, sizeof buf, "%s   /   %s   /   %s", dm_verbs[operation],
             layout.node, size);
    text(x + 22, y + 12, buf, 18, ink, 0);
    snprintf(buf, sizeof buf, "%s   %s   Start %.3f %s", s->path, s->fs,
             s->start / (disk_binary ? 1048576. : 1000000.),
             disk_binary ? "MiB" : "MB");
    fit(x + 22, y + 43, 400, buf, dim, 14);
    const char *hint =
        operation == DM_REPAIR
            ? "Modify filesystem metadata? NTFS repair is limited."
        : operation == DM_RENAME ? "GPT name (up to 36 characters)"
        : operation == DM_MOVE
            ? (disk_binary ? "New absolute start in MiB (separate free area)"
                           : "New absolute start in MB (separate free area)")
        : operation == DM_FORMAT
            ? "Formatting erases all files on this partition."
        : operation == DM_INIT ? "Write a new GPT to this blank disk?"
        : operation == DM_DELETE
            ? "Delete this partition and lose access to its files?"
        : disk_binary ? "New size in MiB or max"
                      : "New size in MB or max";
    text(x + 22, y + 73, hint, 14, ink, 0);
    if (operation == DM_FORMAT) {
      for (int i = 0; i < 4; i++)
        d_button(x + 23 + 100 * i, y + 105, 95, formats[i],
                 i == format_index ? mint : dim, 1);
    } else if (operation != DM_DELETE && operation != DM_INIT &&
               operation != DM_REPAIR) {
      roundbox(x + 22, y + 104, 398, 31, 5, bg);
      input_text(x + 30, y + 108, 380, choice);
    }
    if (operation == DM_MOVE)
      text(x + 22, y + 142, "Moving a system partition can break boot.", 13,
           0xffae91, 0);
  } else {
    snprintf(buf, sizeof buf, "Review   /   %s    |    No rollback",
             layout.node);
    text(x + 20, y + 5, buf, 16, ink, 0);
    for (int i = 0; i < queued; i++)
      fit(x + 20, y + 31 + i * 21, 405, plan[i].summary, ink, 13);
    snprintf(buf, sizeof buf, "Type %.74s to apply", layout.node + 5);
    fit(x + 20, y + 141, 204, buf, dim, 14);
    roundbox(x + 226, y + 138, 195, 31, 5, bg);
    input_text(x + 234, y + 141, 180, verify);
    d_button(x + 16, y + 205, 68, "Undo", ink, 1);
    d_button(x + 89, y + 205, 68, "Clear", ink, 1);
    if (!*dm_error)
      text(x + 20, y + 171,
           armed ? "Data may be lost. Do not interrupt."
                 : "Enable writes to apply.",
           13, 0xffae91, 0);
  }
  fit(x + 22, y + 171, 399, dm_error, 0xffb69b, 13);
  d_button(x + 167, y + 205, 106, "Cancel", ink, 1);
  d_button(x + 281, y + 205, 140, dialog == 1 ? "Add to queue" : "Apply",
           dialog == 1 ? mint : 0xffae91,
           dialog == 1 || (armed && !strcmp(verify, layout.node + 5)));
}
static void disk_action(int id) {
  if (dialog == 4) {
    rz_action(id);
    return;
  }
  if (dialog == 3)
    dialog = 0;

  if (id == D_CANCEL) {
    dialog = 0;
    return;
  }
  if (id >= D_FS && id < D_FS + 4) {
    format_index = id - D_FS;
    strcpy(choice, formats[format_index]);
    *dm_error = 0;
    return;
  }
  if (id == D_QUEUE || id == D_UNDO || id == D_CLEAR) {
    if (id == D_UNDO && queued)
      queued--;
    if (id == D_CLEAR)
      queued = 0;
    dialog = queued ? 2 : 0;
    *verify = *dm_error = *disk_status = 0;
    return;
  }
  if (id == D_REVIEW) {
    if (armed && enqueue(&layout, sel, operation, choice, disk_binary)) {
      dialog = 0;
      strcpy(disk_status, "Added. Open Queue to review and apply.");
    }
    return;
  }
  if (id == D_APPLY) {
    if (!armed || !queued || strcmp(verify, layout.node + 5))
      return;
    Bytes target = plan[queued - 1].start;
    int done;
    dialog = 0;
    strcpy(disk_status,
           "Applying queue. Do not interrupt or unplug the drive.");
    draw();
    present(1);
    int ok = apply_plan(&layout, &done);
    queued = 0;
    char msg[256];
    if (ok)
      snprintf(msg, sizeof msg, "%d applied. Writes off. Refresh This PC.",
               done);
    else
      snprintf(msg, sizeof msg, "%d verified. Stopped. %.210s", done, dm_error);
    disk_refresh();
    {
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
  if (queued && (id == D_REFRESH || id == D_PREV || id == D_NEXT)) {
    strcpy(disk_status, "Apply or clear the queue before changing drives.");
    return;
  }
  if (id == D_UNITS)
    disk_binary = !disk_binary;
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
          "Writes on for one batch. Select a partition or unallocated space.");
  } else if (id >= D_OP && layout.count) {
    operation = id - D_OP;
    if (*layout.lock)
      return;
    if (operation == DM_CHECK) {
      strcpy(disk_status, "Checking filesystem. Please wait.");
      draw();
      present(1);
      int ok = dm_apply(&layout, sel, DM_CHECK, "", 0);
      strcpy(disk_status,
             ok ? "Check passed. NTFS check limited. See /run/rebit-resize.log"
                : dm_error);
      return;
    }
    if (!armed) {
      strcpy(disk_status, "Click Writes off to enable one batch.");
      return;
    }
    if (!dm_allowed(&layout, sel, operation)) {
      strcpy(disk_status,
             "Select free space for New, or a partition for other actions.");
      return;
    }
    *verify = *choice = *dm_error = 0;
    if (operation == DM_RESIZE) {
      rz_open();
      return;
    }
    format_index = 0;
    if (operation == DM_FORMAT)
      strcpy(choice, formats[0]);
    dialog = 1;
  }
}
static void disk_key(char *buf, int n) {
  if (dialog == 4) {
    rz_key(buf, n);
    return;
  }
  if (dialog == 3) {
    dialog = 0;
    return;
  }
  if (!dialog && n == 1 && *buf == 13 && layout.count) {
    context_ops[0] = !strcmp(layout.table, "none") ? DM_INIT : DM_CREATE;
    dmx = wx + 100;
    dmy = clamp(wy + 75, 5, height - 332);
    dialog = 3;
    return;
  }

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
          disk_action(D_FS + (format_index + 1) % 4);
        continue;
      }
      if (dialog == 1 && (operation == DM_DELETE || operation == DM_INIT ||
                          operation == DM_REPAIR))
        continue;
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
