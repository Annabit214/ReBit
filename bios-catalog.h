// SPDX-License-Identifier: GPL-2.0-or-later
// Immutable view. Index rows never share identifiers with write actions.
#include "topics.h"
#include <json-c/json.h>
static int topic_open[TAB_COUNT][TOPICS], topic_count[TOPICS];
static pid_t probe_pid;
static char probe_status[150];
typedef struct {
  char kind;
  int open, items, topic;
  char *name, *menu, *info, *value;
} CatalogRow;
static CatalogRow *catalog;
static int help_page, cat_detail, cat_known_only, cat_known;
static int *results, cat_count, cat_hits, cat_pos, cat_top, cat_partial;
static char cat_query[64], cat_source[64];
static char preboot_status[96], cat_footer[420];
static int values_tab(void) { return btab == IMAGE_TAB || btab == PREBOOT_TAB; }
static int browsing(void) { return values_tab() || btab == TRUNCATED; }
static int cat_rows(void) { return (wh - 230) / row_height(); }
static int cat_total, cat_other, cat_uefi, cat_meta;
static char comparison[135];
static const char *cat_origin(CatalogRow *r) {
  if (r->kind == 'U' || r->kind == 'P')
    return "Preboot";
  if (r->kind == 'L' || !strcmp(r->menu, "UEFI metadata"))
    return "System";
  return cat_source;
}
static int cat_cmp(const void *aa, const void *bb) {
  CatalogRow *a = (CatalogRow *)aa, *b = (CatalogRow *)bb;
  if (a->topic != b->topic)
    return a->topic - b->topic;
  if (a->kind != b->kind)
    return b->kind - a->kind;
  int m = strcmp(a->menu, b->menu);
  return m ? m : strcmp(a->name, b->name);
}
static const char *question(const char *p) {
  for (; *p; p++)
    if (*p == 'Q' && strspn(p + 1, "0123456789ABCDEF") == 4 &&
        !strncmp(p + 5, "  /  ", 5))
      return p;
  return NULL;
}
// Count matching rows once each, excluding reference-derived preboot records.
static void cat_compare(void) {
  int total = 0, matched = 0, pre = 0;
  *comparison = 0;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if (r->kind != 'I')
      continue;
    total++;
    const char *q = question(r->info);
    if (!q)
      continue;
    CatalogRow key = *r;
    key.kind = 'P';
    CatalogRow *found =
        bsearch(&key, catalog, cat_count, sizeof *catalog, cat_cmp);
    if (!found)
      continue;
    while (found > catalog && !cat_cmp(&key, found - 1))
      found--;
    for (; found < catalog + cat_count && !cat_cmp(&key, found); found++) {
      const char *p = question(found->info);
      if (!found->items && p && !strncmp(q, p, 5) &&
          !strstr(found->info, "MSI reference map")) {
        matched++;
        found->items = 1;
        break;
      }
    }
  }
  for (int i = 0; i < cat_count; i++) {
    pre +=
        catalog[i].kind == 'P' && !strstr(catalog[i].info, "MSI reference map");
    catalog[i].items = 0;
  }
  if (total && pre)
    snprintf(comparison, sizeof comparison,
             "%d / %d image rows match preboot by menu, name and ID. Unmatched "
             "can be inactive.",
             matched, total);
}
static void cat_move(int delta) {
  cat_pos = clamp(cat_pos + delta, 0, cat_hits ? cat_hits - 1 : 0);
  if (cat_hits && results[cat_pos] < 0)
    cat_detail = 0;
  cat_top = clamp(cat_top, cat_pos - cat_rows() + 1, cat_pos);
}
static void cat_filter(void) {
  cat_detail = cat_known = cat_total = cat_hits = cat_top = cat_pos = 0;
  cat_uefi = cat_meta = cat_other = 0;
  int group = -1;
  memset(topic_count, 0, sizeof topic_count);
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if ((r->kind == 'T' || r->kind == 'U' ? TRUNCATED
         : r->kind == 'P'                 ? PREBOOT_TAB
                                          : IMAGE_TAB) != btab)
      continue;
    if (group < 0 || catalog[group].topic != r->topic ||
        catalog[group].kind != r->kind ||
        strcmp(catalog[group].menu, r->menu)) {
      group = i;
      r->items = 0;
    }
    int known = strcmp(r->value, "Unknown") != 0;
    if (!known && cat_known_only && values_tab())
      continue;
    if (*cat_query && !strcasestr(topics[r->topic].name, cat_query) &&
        !strcasestr(r->value, cat_query) && !strcasestr(r->menu, cat_query) &&
        !strcasestr(r->name, cat_query) && !strcasestr(r->info, cat_query))
      continue;
    int t = r->topic;
    if (!topic_count[t]++ && !*cat_query)
      results[cat_hits++] = -CATEGORY - 1 - t;
    if (*cat_query || topic_open[btab][t]) {
      if (!catalog[group].items++)
        results[cat_hits++] = -group - 1;
      if (catalog[group].open || *cat_query)
        results[cat_hits++] = i;
    }
    cat_total++;
    cat_known += known;
    if (r->kind == 'U')
      cat_uefi++;
    else if (!strcmp(r->menu, "UEFI metadata"))
      cat_meta++;
    else
      cat_other++;
  }
}
static void cat_enter(void) {
  help_page = 0;
  if (!cat_hits)
    return;
  int i = results[cat_pos];
  if (i >= 0) {
    cat_detail = !cat_detail;
    return;
  }
  if (*cat_query) {
    cat_move(1);
    cat_detail = 1;
    return;
  }
  int pos = cat_pos, top = cat_top;
  if (i < -CATEGORY)
    topic_open[btab][-CATEGORY - 1 - i] ^= 1;
  else
    catalog[-1 - i].open ^= 1;
  cat_filter();
  cat_top = top;
  cat_move(pos);
}
static const char *cat_hint(CatalogRow *r) {
  if (strcasestr(r->name, "XMP"))
    return "Stored selector. Try the MSI A-XMP page in the USB boot menu.";
  if (strcasestr(r->name, "fan"))
    return "Fan control depends on sensor and mode. Voltage and PWM duty are "
           "different.";
  if (!strcmp(r->menu, "UEFI metadata"))
    return "Variable inventory only. This record describes storage, not an "
           "editable setting.";
  if (r->kind == 'T' || r->kind == 'U')
    return "Extra firmware record. May describe a menu, action or "
           "vendor-specific data.";
  if (!strcmp(r->value, "Unknown"))
    return "No verified reading. A listed choice does not establish the "
           "current value.";
  return "Captured reading. Firmware may ignore it when a parent option is "
         "disabled.";
}
static void cat_add(char kind, const char *name, const char *menu,
                    const char *info, const char *value) {
  if (cat_count >= 36864 || !catalog || !results) {
    cat_partial = 1;
    return;
  }
  CatalogRow r = {kind,
                  0,
                  0,
                  topic_for(name, menu),
                  strdup(name),
                  strdup(menu),
                  strdup(info),
                  strdup(value)};
  if (!r.name || !r.menu || !r.info || !r.value) {
    free(r.name);
    free(r.menu);
    free(r.info);
    free(r.value);
    cat_partial = 1;
    return;
  }
  catalog[cat_count++] = r;
}
static void cat_load(void) {
  for (int i = 0; i < cat_count; i++) {
    free(catalog[i].name);
    free(catalog[i].menu);
    free(catalog[i].info);
    free(catalog[i].value);
  }
  cat_partial = cat_count = 0;
  if (!catalog)
    catalog = calloc(36864, sizeof *catalog);
  if (!results)
    results = calloc(3 * CATEGORY, sizeof *results);
  strcpy(preboot_status, "Reader unavailable");

  strcpy(cat_source, "Reader unavailable");
  FILE *pipe = popen("/bin/rebit-bios json", "r");
  struct json_object *root = pipe ? json_object_from_fd(fileno(pipe)) : NULL;
  int ok = pipe && pclose(pipe) == 0;
  if (root && ok) {
    struct json_object *settings = json_object_object_get(root, "settings"),
                       *system = json_object_object_get(root, "system");
    const char *source =
        json_object_get_string(json_object_object_get(system, "source"));
    if (source && json_object_is_type(settings, json_type_array)) {
      snprintf(cat_source, sizeof cat_source, "%s", source);
      const char *state =
          json_object_get_string(json_object_object_get(system, "preboot"));
      snprintf(preboot_status, sizeof preboot_status, "%s",
               state ? state : "No snapshot");
      cat_partial =
          json_object_get_boolean(json_object_object_get(root, "limited"));
      for (size_t i = 0; i < json_object_array_length(settings); i++) {
        struct json_object *r = json_object_array_get_idx(settings, i);
        const char
            *name = json_object_get_string(json_object_object_get(r, "name")),
            *group = json_object_get_string(json_object_object_get(r, "group")),
            *menu = json_object_get_string(json_object_object_get(r, "source")),
            *detail =
                json_object_get_string(json_object_object_get(r, "detail")),
            *value =
                json_object_get_string(json_object_object_get(r, "current"));
        if (!name || !group || !menu || !detail) {
          cat_partial = 1;
          continue;
        }
        cat_add(!strcmp(group, "preboot")         ? 'P'
                : !strcmp(group, "preboot-other") ? 'U'
                : !strcmp(group, "other")         ? 'T'
                : !strcmp(group, "live")          ? 'L'
                                                  : 'I',
                name, menu, detail, value ? value : "Unknown");
      }
    }
  }
  if (root)
    json_object_put(root);
  if (cat_count)
    qsort(catalog, cat_count, sizeof *catalog, cat_cmp);
  cat_compare();
  cat_query[0] = 0;
  cat_filter();
}
static void probe_start(void) {
  if (probe_pid)
    return;
  probe_pid = fork();
  if (!probe_pid) {
    setsid();
    int fd = open("/dev/null", O_RDWR);
    if (fd < 0)
      _exit(127);
    for (int i = 0; i < 3; i++)
      dup2(fd, i);
    for (int i = 3; i < 1024; i++)
      close(i);
    execl("/bin/rebit-bios", "rebit-bios", "inspect", "chip", "--gui-confirmed",
          (char *)0);
    _exit(127);
  }
  if (probe_pid < 0) {
    probe_pid = 0;
    strcpy(probe_status, "Could not start the reader.");
  } else
    strcpy(probe_status, "Reading twice. Keep power on.");
}
static void probe_end(int status) {
  probe_pid = 0;
  int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  strcpy(probe_status,
         code == 0   ? "Chip read twice. Values from EFI where available."
         : code == 3 ? "Dump saved. No readable forms. Prior list retained."
         : code == 4 ? "Desktop only. Portable hardware detected."
         : code == 6 ? "Chip contents changed. Prior dump kept."
         : code == 7 ? "SPI access unavailable. Programmer failed to start."
         : code == 8 ? "No unique supported flash chip detected."
         : code == 9 ? "Could not save two matching nonblank reads."
         : code == 5 ? "Another chip read is in progress."
                     : "Chip unavailable. Live readings kept.");
  if (!code) {
    cat_known_only = 0;
    cat_load();
  }
}
static void cat_draw(void) {
  int x = wx + 16, w = ww - 32, y = wy + 102;
  char buf[210];
  snprintf(buf, sizeof buf,
           "%d records   /   %d preboot   /   %d metadata   /   %d other%s",
           cat_total, cat_uefi, cat_meta, cat_other,
           cat_partial ? " (limit)" : "");
  if (values_tab()) {
    snprintf(buf, sizeof buf, "%s   /   %d of %d known%s",
             btab == PREBOOT_TAB ? preboot_status : cat_source, cat_known,
             cat_total, cat_partial ? " (limit)" : "");
    if (w < 730)
      snprintf(buf, sizeof buf, "%d of %d known", cat_known, cat_total);
    fw_button(x + w - 380, y - 2, 126,
              cat_known_only ? "Show all" : "Known only", 1, cat_known_only);
  }
  fit(x + 4, y + 2, w - (values_tab() ? 390 : 256), buf, mint, 15);
  roundbox(x + w - 245, y - 2, 245, 30, 5, bg);
  text(x + w - 235, y + 1, "Find", 14, dim, 0);
  input_text(x + w - 189, y + 1, 174, cat_query);
  cat_move(0);
  snprintf(cat_footer, sizeof cat_footer, "%s",
           btab == IMAGE_TAB ? comparison : "");
  for (int i = 0; !cat_detail && i < cat_rows() && i + cat_top < cat_hits;
       i++) {
    int n = results[i + cat_top], top = wy + 139 + i * row_height(),
        active = i + cat_top == cat_pos;
    if (n < -CATEGORY) {
      int t = -CATEGORY - 1 - n;
      int over = inside(x, top, w, row_height() - 3);
      roundbox(x, top, w, row_height() - 3, 6,
               active || over ? 0x245266 : 0x183149);
      text(x + 13, top + 5, topic_open[btab][t] ? "-" : "+", 17, mint, 0);
      fit(x + 40, top + 5, w - 175, topics[t].name, ink, fw_font());
      snprintf(buf, sizeof buf, "%d record%s", topic_count[t],
               topic_count[t] == 1 ? "" : "s");
      fit(x + w - 115, top + 6, 111, buf, mint, 14);
      continue;
    }
    CatalogRow *r = catalog + (n < 0 ? -1 - n : n);
    int hover = inside(x, top, w, row_height() - 3);
    if (n < 0) {
      roundbox(x + 16, top, w - 16, row_height() - 3, 6,
               active || hover ? 0x245266 : 0x142639);
      text(x + 27, top + 5, r->open || *cat_query ? "-" : "+", 17, mint, 0);
      fit(x + 52, top + 5, w * 57 / 100 - 60, r->menu, ink, fw_font());
      fit(x + w * 57 / 100, top + 6, w * 43 / 100 - 80, cat_origin(r), dim, 14);
      snprintf(buf, sizeof buf, "%d", r->items);
      text(x + w - 40, top + 6, buf, 15, mint, 1);
    } else {
      if (active || hover)
        roundbox(x + 24, top, w - 24, row_height() - 3, 5, 0x21475a);
      box(x + 18, top, 2, row_height(), 0x305068);
      const char *q = question(r->info);
      if (q &&
          (strcasestr(r->name, "XMP") || !strncmp(r->name, "String #", 8))) {
        snprintf(buf, sizeof buf, "%s    /    %.5s", r->name, q);
        fit(x + 62, top + 5, w * 64 / 100 - 70, buf, ink, fw_font());
      } else
        fit(x + 62, top + 5, w * 64 / 100 - 70, r->name, ink, fw_font());
      fit(x + w * 64 / 100, top + 5, w * 36 / 100 - 42,
          values_tab() ? r->value : "View record",
          strcmp(r->value, "Unknown") ? mint : dim, fw_font());
      text(x + w - 22, top + 5, ">", 16, mint, 0);
    }
  }
  if (!cat_hits && btab == PREBOOT_TAB) {
    fit(x + 8, y + 54, w - 16,
        *cat_query       ? "No matches. Press Esc to clear."
        : cat_known_only ? "No known values. Choose Show all."
                         : preboot_status,
        ink, 16);
    if (!*cat_query && !cat_known_only) {
      fit(x + 8, y + 92, w - 16,
          "Select the UEFI USB entry and the normal Desktop option.", mint, 15);
      fit(x + 8, y + 124, w - 16,
          "Some boards publish no forms. Values shows Linux readings.", dim,
          15);
    }
  } else if (!cat_hits) {
    fit(x + 8, y + 54, w - 16,
        *cat_query ? "No matches. Press Esc to clear the filter."
                   : "No records available for this view.",
        ink, 16);
    if (!*cat_query) {
      fit(x + 8, y + 90, w - 16, "Refresh to check your firmware again.", mint,
          15);
      fit(x + 8, y + 118, w - 16,
          "Read chip is optional on supported desktops.", dim, 15);
    }
  }
  y = wy + wh - 87;
  roundbox(x, y - 4, w, 39, 7, 0x172b40);
  if (cat_hits && results[cat_pos] < -CATEGORY) {
    int t = -CATEGORY - 1 - results[cat_pos];
    fit(x + 8, y + 2, w - 265, topics[t].name, mint, 15);
    fw_button(x + w - 253, y, 90, topic_open[btab][t] ? "Close" : "Open", 1, 0);
    strcpy(cat_footer, "Read only    /    Topic, firmware menu, setting");
  } else if (cat_hits && results[cat_pos] < 0) {
    CatalogRow *group = catalog + (-1 - results[cat_pos]);
    snprintf(buf, sizeof buf, "%s    /    %d record%s", group->menu,
             group->items, group->items == 1 ? "" : "s");
    fit(x + 4, y + 2, w - 264, buf, mint, 15);
    fw_button(x + w - 253, y, 90,
              *cat_query                            ? "First"
              : catalog[-1 - results[cat_pos]].open ? "Close"
                                                    : "Open",
              1, 0);
  } else if (cat_hits) {
    CatalogRow *r = catalog + results[cat_pos];
    const char *choices = strstr(r->info, "  |  ");
    const char *help = strstr(r->info, "  Help: ");
    if (help)
      help += 8;
    if (help)
      snprintf(buf, sizeof buf, "%.*s",
               choices && choices > help ? (int)(choices - help) : 200, help);
    else
      snprintf(buf, sizeof buf, "%s", cat_hint(r));
    fit(x + 4, y + 2, w - 264, buf, ink, 15);
    const char *q = question(r->info);
    snprintf(cat_footer, sizeof cat_footer, "Shift+1   /   %s    %.5s    %s",
             cat_detail ? "Back" : "Details", q ? q : "",
             choices ? choices + 5
             : help  ? cat_hint(r)
                     : r->info);
    fw_button(x + w - 253, y, 90, cat_detail ? "Back" : "Details", 1, 0);
  }
  fw_button(x + w - 158, y, 74, "Prev", cat_pos > 0, 0);
  fw_button(x + w - 79, y, 79, "Next", cat_pos + 1 < cat_hits, 0);
}

static int help_active(void) {
  return !hidden && drives == BIOS && browsing() && cat_detail && cat_hits &&
         results[cat_pos] >= 0;
}
static void full_help(void) {
  CatalogRow *r = catalog + results[cat_pos];
  int w = width - 80;
  box(0, 0, width, height, bg);
  roundbox(24, 24, width - 48, height - 48, 12, panel);
  fit(44, 40, w - 175, r->name, mint, 22);
  fw_button(width - 181, 39, 137, "Back  /  Esc", 1, 0);
  char linebuf[600];
  snprintf(linebuf, sizeof linebuf, "%s    /    %s    /    %s", r->menu,
           r->value, cat_origin(r));
  fit(44, 87, w, linebuf, ink, 17);
  fit(44, 124, w, cat_hint(r), 0xffcd97, 15);
  const char *p = r->info;
  int rows = (height - 240) / 26, limit = (w - 18) / 11, idx = 0;
  while (*p) {
    int len = strlen(p);
    if (len > limit) {
      len = limit;
      while (len > 0 && (p[len] & 192) == 128)
        len--;
      for (int i = len; i > len / 2; i--)
        if (p[i] == ' ') {
          len = i + 1;
          break;
        }
    }
    if (idx >= help_page && idx < help_page + rows) {
      snprintf(linebuf, sizeof linebuf, "%.*s", len, p);
      fit(44, 172 + (idx - help_page) * 26, w, linebuf, ink, 16);
    }
    p += len;
    idx++;
  }
  int last = idx > rows ? idx - rows : 0;
  if (help_page > last) {
    help_page = last;
    full_help();
    return;
  }
  fit(44, height - 67, w,
      "Shift+1 or Esc to return     /     Up and Down to scroll", dim, 15);
}
