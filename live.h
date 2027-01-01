// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only, per-request inventory shared by the desktop and terminal.
#include <inttypes.h>
#include <json-c/json.h>
#ifndef PREBOOT_INDEX
#define PREBOOT_INDEX "/run/preboot-index"
#define PREBOOT_ERROR "/run/preboot-error"
#endif
#ifndef LIVE_INDEX
#define LIVE_INDEX "/run/bios-index"
#define MSI_INDEX "/etc/msi-index"
#endif
#include "inventory.h"
static int live_count, known, partial;
static void live_add(char kind, const char *value, const char *name,
                     const char *menu, const char *info) {
  if (live_count >= 36864) {
    partial = 1;
    return;
  }
  if (inventory_mode) {
    live_count++;
    inventory_row(kind, value, name, menu, info);
    return;
  }
  struct json_object *r = json_object_new_object();
  json_object_object_add(r, "group",
                         json_object_new_string(kind == 'P'   ? "preboot"
                                                : kind == 'U' ? "preboot-other"
                                                : kind == 'T' ? "other"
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
  if (kind != 'T' && kind != 'U' && value)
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
#include "field.h"
static int live_json(int preboot_only) {
  char board[160], vendor[160], version[128], date[64], source[96] = "This PC",
                                                        hash[80] = "";
  fw_line(FW_SYS "/class/dmi/id/board_name", board, sizeof board);
  fw_line(FW_SYS "/class/dmi/id/board_vendor", vendor, sizeof vendor);
  fw_line(FW_SYS "/class/dmi/id/bios_version", version, sizeof version);
  fw_line(FW_SYS "/class/dmi/id/bios_date", date, sizeof date);
  int msi = matches_msi(vendor, board, version, date);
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
  FILE *snap = fopen(PREBOOT_INDEX, "r");
  char state[96] = "No snapshot";
  unsigned lists = 0, forms = 0, buffers = 0, bytes = 0;
  if (!access(FW_SYS "/firmware/efi", F_OK))
    strcpy(state, access(PREBOOT_ERROR, F_OK) ? "Reader skipped or unavailable"
                                              : "Capture rejected");
  else
    strcpy(state, "Legacy boot");
  if (snap) {
    char line[1600];
    int valid = 0;
    while (fgets(line, sizeof line, snap)) {
      if (sscanf(line, "H\t%95[^\t]\t%u\t%u\t%u\t%u", state, &lists, &forms,
                 &buffers, &bytes) == 5) {
        valid = 1;
        break;
      }
    }
    if (!valid) {
      fclose(snap);
      snap = NULL;
      strcpy(state, "Invalid snapshot");
      partial = 1;
    } else
      rewind(snap);
  }
  json_object_object_add(header, "preboot", json_object_new_string(state));
  json_object_object_add(header, "package_lists", json_object_new_int(lists));
  json_object_object_add(header, "form_packages", json_object_new_int(forms));
  json_object_object_add(header, "preboot_buffers",
                         json_object_new_int(buffers));
  json_object_object_add(header, "hii_bytes", json_object_new_int(bytes));
  if (inventory_mode)
    printf("ReBit firmware inventory / %s / %s\nSource: %s / %s\n",
           inventory_mode, state, source, version);
  else
    printf("{\"system\":%s,\"settings\":[\n",
           json_object_to_json_string_ext(header, JSON_C_TO_STRING_PLAIN));
  json_object_put(header);
  if (snap) {
    char line[1600];
    while (fgets(line, sizeof line, snap)) {
      if (line[0] == 'H')
        continue;
      if (!strchr(line, '\n')) {
        partial = 1;
        break;
      }
      line[strcspn(line, "\r\n")] = 0;
      char *v = line, *type = strsep(&v, "\t"), *name = strsep(&v, "\t"),
           *menu = strsep(&v, "\t"), *info = strsep(&v, "\t");
      if (!v || !name || !menu || !info || (*type != 'P' && *type != 'T')) {
        partial = 1;
        continue;
      }
      live_add(*type == 'T' ? 'U' : 'P', *v ? v : NULL, name, menu, info);
    }
    fclose(snap);
  }
  if (!preboot_only) {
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
    }
  }
  if (f)
    fclose(f);
  for (unsigned i = 0; i < sizeof live_stores / sizeof *live_stores; i++)
    free(live_stores[i].data);
  if (inventory_mode)
    inventory_end(partial || fw_overflow);
  else
    printf("\n],\"known\":%d,\"limited\":%s}\n", known,
           partial || fw_overflow ? "true" : "false");
  return fflush(stdout) || ferror(stdout);
}
