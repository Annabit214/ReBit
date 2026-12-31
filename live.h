// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only, per-request inventory shared by the desktop and terminal.
#include <inttypes.h>
#include <json-c/json.h>
#ifndef LIVE_INDEX
#define LIVE_INDEX "/run/bios-index"
#define MSI_INDEX "/etc/msi-index"
#endif
static int live_count, known, partial;
static void live_add(char kind, const char *value, const char *name,
                     const char *menu, const char *info) {
  if (live_count >= 36864) {
    partial = 1;
    return;
  }
  struct json_object *r = json_object_new_object();
  json_object_object_add(r, "group",
                         json_object_new_string(kind == 'T'   ? "other"
                                                : kind == 'I' ? "definition"
                                                              : "live"));
  json_object_object_add(r, "name", json_object_new_string(name));
  json_object_object_add(r, "source", json_object_new_string(menu));
  json_object_object_add(r, "current",
                         value ? json_object_new_string(value) : NULL);
  json_object_object_add(r, "detail", json_object_new_string(info));
  if (live_count++)
    puts(",");
  fputs(json_object_to_json_string_ext(r, JSON_C_TO_STRING_PLAIN), stdout);
  if (kind != 'T' && value)
    known++;
  json_object_put(r);
}
static void standard_values(void) {
  const char *names[] = {"Secure Boot", "Secure Boot setup mode",
                         "Deployed mode", "Audit mode", "Vendor keys"};
  const char *flags[] = {"SecureBoot", "SetupMode", "DeployedMode", "AuditMode",
                         "VendorKeys"};
  for (unsigned i = 0; i < sizeof flags / sizeof *flags; i++) {
    unsigned char b;
    if (efi_value(flags[i], &b, 1) == 1 && b < 2)
      live_add('L',
               i == 4 ? (b ? "Vendor managed" : "Modified")
                      : (b ? "Enabled" : "Disabled"),
               names[i], "UEFI", flags[i]);
  }
  const char *boot_labels[] = {"Current boot entry", "One-time boot entry",
                               "Boot timeout", "Boot order"};
  const char *keys[] = {"BootCurrent", "BootNext", "Timeout", "BootOrder"};
  for (int i = 0; i < 4; i++) {
    uint16_t ids[128];
    char buf[830] = "";
    int n = efi_value(keys[i], ids, i == 3 ? sizeof ids : 2);
    if (n < 2 || n % 2)
      continue;
    if (i == 2)
      snprintf(buf, sizeof buf, "%u seconds", ids[0]);
    else
      for (int j = 0; j < n / 2; j++)
        snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%04X",
                 j ? ", " : "", ids[j]);
    live_add('L', buf, boot_labels[i], "UEFI", keys[i]);
  }
  int request = fw_setup_state();
  if (request >= 0)
    live_add('L', request ? "Requested" : "Off", "Enter setup at restart",
             "UEFI", "OsIndications");
  for (int i = 0; i < option_count; i++) {
    FwOption *o = options_fw + i;
    live_add('L', o->value, o->name, o->provider,
             o->choices[0] ? o->choices : o->key);
    if (!o->editable)
      live_add('T', o->value, o->name, "Live / read only", o->provider);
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
        live_add('T', NULL, entry->d_name, "Attribute name only",
                 provider->d_name);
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
    live_add('T', NULL, name, "UEFI metadata", detail);
  }
  if (dir)
    closedir(dir);
}
// Only read known firmware configuration stores. No paths from imported ROMs.
// Cache each store once so every field uses the same snapshot.
typedef struct {
  const char *file;
  unsigned char *data;
  unsigned size;
  int tried;
} LiveStore;
static LiveStore live_stores[] = {
    {.file = "Setup-ec87d643-eba4-4bb5-a1e5-3f3e36b20da9"},
    {.file = "AmdSetup-3a997502-647a-4c82-998e-52ef9486a247"},
    {.file = "AMD_PBS_SETUP-a339d746-f678-49b3-9fc7-54ce0f9df226"},
    {.file = "AOD_SETUP-5ed15dc0-edef-4161-9151-6014c4cc630c"},
    {.file = "UsbSupport-ec87d643-eba4-4bb5-a1e5-3f3e36b20da9"}};
static const unsigned char *store_bytes(const char *file, unsigned size) {
  for (unsigned i = 0; i < sizeof live_stores / sizeof *live_stores; i++) {
    LiveStore *s = live_stores + i;
    if (strcmp(s->file, file))
      continue;
    if (!s->tried) {
      s->tried = 1;
      char path[256];
      snprintf(path, sizeof path, EFI_ROOT "%s", s->file);
      int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
      if (fd < 0)
        return NULL;
      struct stat st;
      if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 4 &&
          st.st_size <= 65539) {
        unsigned n = st.st_size;
        s->data = malloc(n + 1);
        if (s->data && read(fd, s->data, n + 1) == (ssize_t)n)
          s->size = n - 4;
      }
      close(fd);
    }
    return s->size == size && size ? s->data + 4 : NULL;
  }
  return NULL;
}
static const char *resolve_field(char *spec, const char *detail,
                                 char out[160]) {
  char file[120];
  unsigned size, off, width, op;
  int pos = 0;
  if (!spec ||
      sscanf(spec, "%119s %u %u %u %u%n", file, &size, &off, &width, &op,
             &pos) != 5 ||
      (width != 1 && width != 2 && width != 4 && width != 8) || off >= size ||
      width > size - off)
    return NULL;
  const unsigned char *data = store_bytes(file, size);
  if (!data)
    return NULL;
  uint64_t v = 0;
  memcpy(&v, data + off, width);
  if (op == 6)
    return v > 1 ? NULL : v ? "Enabled" : "Disabled";
  if (op == 7) {
    snprintf(out, 160, "%" PRIu64, v);
    return out;
  }
  if (op != 5)
    return NULL;
  const char *p = detail;
  char *t = spec + pos;
  int found = 0;
  while (*t) {
    char *end;
    errno = 0;
    uint64_t choice = strtoull(t, &end, 10);
    if (end == t || errno || !(p = strstr(p, "  |  ")))
      return NULL;
    p += 5;
    if (choice == v) {
      if (found++)
        return NULL;
      const char *next = strstr(p, "  |  ");
      snprintf(out, 160, "%.*s", (int)(next ? (size_t)(next - p) : strlen(p)),
               p);
    }
    t = end;
  }
  return found ? out : NULL;
}
static int live_json(void) {
  char board[160], vendor[160], version[128], date[64], source[96] = "This PC",
                                                        hash[80] = "";
  fw_line(FW_SYS "/class/dmi/id/board_name", board, sizeof board);
  fw_line(FW_SYS "/class/dmi/id/board_vendor", vendor, sizeof vendor);
  fw_line(FW_SYS "/class/dmi/id/bios_version", version, sizeof version);
  fw_line(FW_SYS "/class/dmi/id/bios_date", date, sizeof date);
  int msi = (strcasestr(vendor, "micro-star") || !strcasecmp(vendor, "MSI")) &&
            !strcmp(board, "A320M-A PRO (MS-7C51)") &&
            !strcmp(version, "1.30") && !strcmp(date, "11/08/2019");
  FILE *f = fopen(LIVE_INDEX, "r");
  int reference = 0, resolve = 0;
  if (!f && msi && errno == ENOENT) {
    f = fopen(MSI_INDEX, "r");
    reference = 1;
  }
  if (f) {
    if (!fgets(source, sizeof source, f) || !fgets(hash, sizeof hash, f)) {
      fclose(f);
      f = NULL;
      strcpy(source, "This PC");
      partial = 1;
    } else {
      source[strcspn(source, "\r\n")] = 0;
      hash[strcspn(hash, "\r\n")] = 0;
      resolve = reference || !strcmp(source, "Chip");
    }
  }
  struct json_object *header = json_object_new_object();
  json_object_object_add(header, "board", json_object_new_string(board));
  json_object_object_add(header, "manufacturer",
                         json_object_new_string(vendor));
  json_object_object_add(header, "bios", json_object_new_string(version));
  json_object_object_add(header, "date", json_object_new_string(date));
  json_object_object_add(header, "source", json_object_new_string(source));
  json_object_object_add(header, "image_sha256",
                         *hash ? json_object_new_string(hash) : NULL);
  printf("{\"system\":%s,\"settings\":[\n",
         json_object_to_json_string_ext(header, JSON_C_TO_STRING_PLAIN));
  json_object_put(header);
  live_add('L', access(FW_SYS "/firmware/efi", F_OK) ? "Legacy" : "UEFI",
           "Boot mode", "This PC", board);
  if (*version)
    live_add('L', strcasecmp(version, "unknown") ? version : NULL,
             "BIOS version", "SMBIOS", date);
  standard_values();
  if (f) {
    char line[2800];
    while (fgets(line, sizeof line, f)) {
      if (!strchr(line, '\n')) {
        partial = 1;
        break;
      }
      line[strcspn(line, "\r\n")] = 0;
      char *p = line, *type = strsep(&p, "\t"), *name = strsep(&p, "\t"),
           *menu = strsep(&p, "\t"), *info = strsep(&p, "\t");
      if (!info || !name || !menu || (*type != 'I' && *type != 'T')) {
        partial = 1;
        continue;
      }
      char value[160], detail[850];
      const char *result = resolve && *type == 'I' &&
                                   !strcasestr(name, "password") &&
                                   !strcasestr(name, "secret")
                               ? resolve_field(p, info, value)
                               : NULL;
      const char *origin = result      ? "Stored EFI value"
                           : !resolve  ? "Offline definition"
                           : !p || !*p ? "No supported mapping"
                           : access(FW_SYS "/firmware/efi/efivars", F_OK)
                               ? "Requires UEFI runtime access"
                               : "Store unavailable or incompatible";
      snprintf(detail, sizeof detail, "%s   /   %s", origin, info);
      live_add(*type, result, name, menu, detail);
    }
    fclose(f);
  }
  for (unsigned i = 0; i < sizeof live_stores / sizeof *live_stores; i++)
    free(live_stores[i].data);
  printf("\n],\"known\":%d,\"limited\":%s}\n", known,
         partial || fw_overflow ? "true" : "false");
  return fflush(stdout) || ferror(stdout);
}
