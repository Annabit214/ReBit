// SPDX-License-Identifier: GPL-2.0-or-later
// Immutable view. Index rows never share identifiers with write actions.
#include <json-c/json.h>
static pid_t probe_pid;
static char probe_status[150];
typedef struct {
  char kind;
  char *name, *menu, *info, *value;
} CatalogRow;
static CatalogRow *catalog;
static int cat_detail, cat_known_only, cat_known;
static int *results, cat_count, cat_hits, cat_pos, cat_top, cat_partial;
static char cat_query[64], cat_source[64];
static char preboot_status[96], preboot_summary[160];
static int values_tab(void) { return btab == IMAGE_TAB || btab == PREBOOT_TAB; }
static int browsing(void) { return values_tab() || btab == TRUNCATED; }
static int cat_rows(void) { return (wh - 230) / row_height(); }
static void cat_move(int delta) {
  cat_pos = clamp(cat_pos + delta, 0, cat_hits ? cat_hits - 1 : 0);
  cat_top = clamp(cat_top, cat_pos - cat_rows() + 1, cat_pos);
}
static void cat_filter(void) {
  cat_detail = 0;
  cat_known = 0;
  cat_hits = cat_top = cat_pos = 0;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if ((r->kind == 'T'   ? TRUNCATED
         : r->kind == 'P' ? PREBOOT_TAB
                          : IMAGE_TAB) != btab)
      continue;
    int known = strcmp(r->value, "Unknown") != 0;
    if (!known && cat_known_only && values_tab())
      continue;
    if (!*cat_query || strcasestr(r->value, cat_query) ||
        strcasestr(r->name, cat_query) || strcasestr(r->menu, cat_query) ||
        strcasestr(r->info, cat_query)) {
      results[cat_hits++] = i;
      cat_known += known;
    }
  }
}
static void cat_add(char kind, const char *name, const char *menu,
                    const char *info, const char *value) {
  if (cat_count >= 36864 || !catalog || !results) {
    cat_partial = 1;
    return;
  }
  CatalogRow r = {kind, strdup(name), strdup(menu), strdup(info),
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
    results = calloc(36864, sizeof *results);
  strcpy(preboot_status, "Reader unavailable");
  *preboot_summary = 0;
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
      int lists =
          json_object_get_int(json_object_object_get(system, "package_lists"));
      int forms =
          json_object_get_int(json_object_object_get(system, "form_packages"));
      int buffers = json_object_get_int(
          json_object_object_get(system, "preboot_buffers"));
      snprintf(preboot_summary, sizeof preboot_summary,
               "At boot   /   %d package lists   /   %d form packages   /   %d "
               "buffers   /   Read only",
               lists, forms, buffers);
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
                : !strcmp(group, "preboot-other") ? 'T'
                : !strcmp(group, "other")         ? 'T'
                : !strcmp(group, "live")          ? 'L'
                                                  : 'I',
                name, menu, detail, value ? value : "Unknown");
      }
    }
  }
  if (root)
    json_object_put(root);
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
  snprintf(buf, sizeof buf, "%s   /   %d%s", cat_source, cat_hits,
           cat_partial ? " (limit)" : "");
  if (values_tab()) {
    snprintf(buf, sizeof buf, "%s   /   %d of %d known%s",
             btab == PREBOOT_TAB ? preboot_status : cat_source, cat_known,
             cat_hits, cat_partial ? " (limit)" : "");
    if (w < 730)
      snprintf(buf, sizeof buf, "%d of %d known", cat_known, cat_hits);
    fw_button(x + w - 380, y - 2, 126,
              cat_known_only ? "Show all" : "Known only", 1, cat_known_only);
  }
  fit(x + 4, y + 2, w - (values_tab() ? 390 : 256), buf, mint, 15);
  roundbox(x + w - 245, y - 2, 245, 30, 5, bg);
  text(x + w - 235, y + 1, "Find", 14, dim, 0);
  input_text(x + w - 189, y + 1, 174, cat_query);
  cat_move(0);
  if (cat_detail && cat_hits) {
    CatalogRow *r = catalog + results[cat_pos];
    y = wy + 139;
    roundbox(x, y, w, wh - 237, 6, panel);
    fit(x + 14, y + 8, w - 28, r->name, mint, fw_font());
    snprintf(buf, sizeof buf, "%s   /   %s", r->value, r->menu);
    fit(x + 14, y + 38, w - 28, buf, mint, 15);
    const char *p = r->info;
    int limit = (w - 40) / 10;
    for (int top = y + 72; *p && top < wy + wh - 126; top += 23) {
      size_t take = strlen(p);
      if (take > (size_t)limit) {
        take = limit;
        while (take > 0 && (p[take] & 192) == 128)
          take--;
        for (size_t k = take; k > take / 2; k--)
          if (p[k] == ' ') {
            take = k + 1;
            break;
          }
      }
      snprintf(buf, sizeof buf, "%.*s", (int)take, p);
      fit(x + 14, top, w - 28, buf, ink, 15);
      p += take;
    }
    if (*p)
      fit(x + 14, wy + wh - 118, w - 28,
          "More in Terminal: rebit-bios json | less", dim, 14);
  }
  for (int i = 0; !cat_detail && i < cat_rows() && i + cat_top < cat_hits;
       i++) {
    CatalogRow *r = catalog + results[i + cat_top];
    if (r->kind != 'T')
      snprintf(buf, sizeof buf, "%s    /    %s", r->value, r->menu);
    else
      snprintf(buf, sizeof buf, "%s", r->menu);
    fw_row(wy + 139 + i * row_height(), i, r->name, buf,
           i + cat_top == cat_pos);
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
  if (cat_hits) {
    CatalogRow *r = catalog + results[cat_pos];
    const char *choices = strstr(r->info, "  |  ");
    fit(x + 4, y + 2, w - 264, choices ? choices + 5 : r->info, ink, 14);
    fw_button(x + w - 253, y, 90, cat_detail ? "Back" : "Details", 1, 0);
  }
  fw_button(x + w - 158, y, 74, "Prev", cat_pos > 0, 0);
  fw_button(x + w - 79, y, 79, "Next", cat_pos + 1 < cat_hits, 0);
}
