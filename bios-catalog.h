// SPDX-License-Identifier: GPL-2.0-or-later
// Immutable view. Index rows never share identifiers with write actions.
typedef struct {
  char kind;
  char *name, *menu, *info;
} CatalogRow;
static CatalogRow *catalog;
static int cat_detail;
static int *results, cat_count, cat_hits, cat_pos, cat_top, cat_partial;
static char cat_query[64], cat_source[64];
static int browsing(void) { return btab == IMAGE_TAB || btab == TRUNCATED; }
static int cat_rows(void) { return (wh - 230) / row_height(); }
static void cat_move(int delta) {
  cat_pos = clamp(cat_pos + delta, 0, cat_hits ? cat_hits - 1 : 0);
  cat_top = clamp(cat_top, cat_pos - cat_rows() + 1, cat_pos);
}
static void cat_filter(void) {
  cat_detail = 0;
  cat_hits = cat_top = cat_pos = 0;
  for (int i = 0; i < cat_count; i++) {
    CatalogRow *r = catalog + i;
    if ((r->kind == 'I') != (btab == IMAGE_TAB))
      continue;
    if (!*cat_query || strcasestr(r->name, cat_query) ||
        strcasestr(r->menu, cat_query) || strcasestr(r->info, cat_query))
      results[cat_hits++] = i;
  }
}
static void cat_add(char kind, const char *name, const char *menu,
                    const char *info) {
  if (cat_count >= 36864 || !catalog || !results) {
    cat_partial = 1;
    return;
  }
  CatalogRow r = {kind, strdup(name), strdup(menu), strdup(info)};
  if (!r.name || !r.menu || !r.info) {
    free(r.name);
    free(r.menu);
    free(r.info);
    cat_partial = 1;
    return;
  }
  catalog[cat_count++] = r;
}
static void cat_live(void) {
  for (int i = 0; i < option_count; i++) {
    FwOption *o = options_fw + i;
    if (!o->editable)
      cat_add('T', o->name, "Live / read only", o->value);
  }
  // Preserve unsupported attribute names even when reading their values
  // would be unsafe or they did not fit in Advanced.
  DIR *providers = opendir(FW_CLASS);
  struct dirent *provider;
  while (providers && (provider = readdir(providers))) {
    if (provider->d_name[0] == '.')
      continue;
    char path[512];
    snprintf(path, sizeof path, FW_CLASS "/%s/attributes", provider->d_name);
    DIR *attrs = opendir(path);
    struct dirent *entry;
    while (attrs && (entry = readdir(attrs))) {
      if (entry->d_name[0] == '.')
        continue;
      struct stat st;
      if (fstatat(dirfd(attrs), entry->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
          !S_ISDIR(st.st_mode))
        continue;
      int seen = 0;
      for (int i = 0; i < option_count; i++)
        if (!strcmp(options_fw[i].provider, provider->d_name) &&
            !strcmp(options_fw[i].key, entry->d_name)) {
          seen = 1;
          break;
        }
      if (!seen)
        cat_add('T', entry->d_name, "Attribute name only", provider->d_name);
    }
    if (attrs)
      closedir(attrs);
  }
  if (providers)
    closedir(providers);
  // Variable names and sizes are metadata, not individual setup settings.
  DIR *dir = opendir(EFI_ROOT);
  struct dirent *e;
  while (dir && (e = readdir(dir))) {
    char *key = e->d_name;
    size_t len = strlen(key);
    if (len < 38 || key[len - 37] != '-')
      continue;
    struct stat st;
    char detail[160], name[260];
    snprintf(name, sizeof name, "%.*s", (int)len - 37, key);
    if (fstatat(dirfd(dir), key, &st, AT_SYMLINK_NOFOLLOW) ||
        !S_ISREG(st.st_mode))
      continue;
    snprintf(detail, sizeof detail,
             "Live variable   /   %s   /   %lld bytes including attributes",
             key + len - 36, (long long)st.st_size);
    cat_add('T', name, "UEFI metadata", detail);
  }
  if (dir)
    closedir(dir);
}
static void cat_load(void) {
  for (int i = 0; i < cat_count; i++) {
    free(catalog[i].name);
    free(catalog[i].menu);
    free(catalog[i].info);
  }
  cat_partial = cat_count = 0;
  if (!catalog)
    catalog = calloc(36864, sizeof *catalog);
  if (!results)
    results = calloc(36864, sizeof *results);
  cat_live();
  strcpy(cat_source, "No image");
  FILE *f = fopen("/run/bios-index", "r");
  if (!f)
    f = fopen("/etc/msi-index", "r");
  if (f) {
    char line[1400];
    if (fgets(cat_source, sizeof cat_source, f) &&
        fgets(line, sizeof line, f)) {
      cat_source[strcspn(cat_source, "\r\n")] = 0;
      while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n')) {
          cat_partial = 1;
          break;
        }
        line[strcspn(line, "\r\n")] = 0;
        char *p = line, *type = strsep(&p, "\t"), *name = strsep(&p, "\t"),
             *menu = strsep(&p, "\t");
        if (!p || !name || !menu || (*type != 'I' && *type != 'T')) {
          cat_partial = 1;
          continue;
        }
        cat_add(*type, name, menu, p);
      }
    }
    fclose(f);
  }
  cat_query[0] = 0;
  cat_filter();
}
static void cat_draw(void) {
  int x = wx + 16, w = ww - 32, y = wy + 102;
  char buf[210];
  snprintf(buf, sizeof buf, "%s   /   %d%s", cat_source, cat_hits,
           cat_partial ? " (limit)" : "");
  fit(x + 4, y + 2, w - 256, buf, mint, 15);
  roundbox(x + w - 245, y - 2, 245, 30, 5, bg);
  text(x + w - 235, y + 1, "Find", 14, dim, 0);
  input_text(x + w - 189, y + 1, 174, cat_query);
  cat_move(0);
  if (cat_detail && cat_hits) {
    CatalogRow *r = catalog + results[cat_pos];
    y = wy + 139;
    roundbox(x, y, w, wh - 237, 6, panel);
    fit(x + 14, y + 8, w - 28, r->name, mint, fw_font());
    fit(x + 14, y + 38, w - 28, r->menu, dim, 15);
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
          "More in Terminal: rebit-bios inspect list | less", dim, 14);
  }
  for (int i = 0; !cat_detail && i < cat_rows() && i + cat_top < cat_hits;
       i++) {
    CatalogRow *r = catalog + results[i + cat_top];
    if (r->info[0] == 'Q' && strlen(r->info) > 5 && r->info[5] == ' ')
      snprintf(buf, sizeof buf, "%.5s   /   %s", r->info, r->menu);
    else
      snprintf(buf, sizeof buf, "%s", r->menu);
    fw_row(wy + 139 + i * row_height(), i, r->name, buf,
           i + cat_top == cat_pos);
  }
  if (!cat_hits) {
    fit(x + 8, y + 54, w - 16,
        *cat_query ? "No matches. Press Esc to clear the filter."
                   : "No records. In Terminal, run one of these commands.",
        ink, 16);
    if (!*cat_query) {
      fit(x + 8, y + 90, w - 16,
          "rebit-bios inspect image /path/to/firmware.rom", mint, 15);
      fit(x + 8, y + 118, w - 16,
          "rebit-bios inspect chip    (desktop only, check risks first)", dim,
          15);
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
