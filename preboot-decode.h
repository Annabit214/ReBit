// SPDX-License-Identifier: GPL-2.0-or-later
// Decode the private preboot handoff, keeping only a display index in RAM.
#include "preboot.h"
static const struct rb_header *snapshot;
static const Byte *payload[RB_KEYS];
static char store_names[RB_STORES][115];
static unsigned seen_store[RB_STORES];
static void init_names(void) {
  for (unsigned i = 0; i < RB_STORES; i++) {
    if (!rb_keys[i].name)
      continue;
    const struct rb_guid *g = &rb_keys[i].guid;
    snprintf(store_names[i], sizeof store_names[i],
             "%s-%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             rb_keys[i].name, g->a, g->b, g->c, g->d[0], g->d[1], g->d[2],
             g->d[3], g->d[4], g->d[5], g->d[6], g->d[7]);
  }
}
static char captured[180], origin[90];
static void emit_preboot(const char *name, const char *group, const char *info,
                         const char *value) {
  printf("P\t%s\t%s\t%s\t%s\n", name, group, info, value);
}
static void globals(void) {
  for (unsigned i = RB_STORES; i < RB_KEYS; i++) {
    unsigned n = snapshot->length[i];
    if (!n)
      continue;
    const Byte *p = payload[i];
    const char *key = rb_keys[i].name;
    char val[800] = "";
    if (!strcmp(key, "BootOrder") || !strcmp(key, "BootCurrent") ||
        !strcmp(key, "BootNext")) {
      if (n % 2 || n > 256)
        continue;
      for (unsigned k = 0; k < n; k += 2)
        snprintf(val + strlen(val), sizeof val - strlen(val), "%s%04X",
                 k ? ", " : "", u16(p + k));
    } else if (!strcmp(key, "PlatformLang")) {
      if (n > 80 || p[n - 1])
        continue;
      for (unsigned k = 0; k + 1 < n; k++)
        val[k] = p[k] >= 32 && p[k] < 127 ? p[k] : '?';
    } else if (!strcmp(key, "Timeout")) {
      if (n == 2)
        snprintf(val, sizeof val, "%u seconds", u16(p));
    } else if (n == 1 && p[0] <= 1) {
      if (!strcmp(key, "VendorKeys"))
        strcpy(val, *p ? "Vendor managed" : "Modified");
      else
        strcpy(val, *p ? "Enabled" : "Disabled");
    }
    if (*val)
      emit_preboot(key, "UEFI variable", "Snapshot before Linux started", val);
  }
}
// Look up the exact question backing store, without consulting Linux runtime
// variables or joining a definition from a different ROM.
static int capture_value(const Byte *q, unsigned len, uint64_t *out) {
  if (len < 14 || !u16(q + 8) || (*q != 5 && *q != 6 && *q != 7))
    return 0;
  unsigned width = *q == 6 ? 1 : 1u << (q[13] & 3), off = u16(q + 10);
  if (*q != 6 && len < 14 + 3 * width)
    return 0;
  const Store *s = NULL;
  for (unsigned k = 0; k < store_count; k++) {
    if (stores[k].id != u16(q + 8))
      continue;
    if (s)
      return 0;
    s = stores + k;
  }
  if (!s || off + width > s->size)
    return 0;
  for (unsigned i = 0; i < RB_STORES; i++) {
    if (snapshot->length[i] != s->size || strcmp(s->file, store_names[i]))
      continue;
    seen_store[i] = 1;
    snprintf(origin, sizeof origin, "%s / %s",
             snapshot->routed & (1u << i) ? "HII driver" : "EFI variable",
             rb_keys[i].name);
    *out = 0;
    memcpy(out, payload[i] + off, width);
    if (*q == 6 && *out <= 1)
      strcpy(captured, *out ? "Enabled" : "Disabled");
    if (*q == 7 && (q[13] & 0x30))
      snprintf(captured, sizeof captured, "%llu", (unsigned long long)*out);
    return 1;
  }
  return 0;
}

// An exact local board reference can describe stores not published in HII.
// It supplies field definitions only. The bytes must come from this boot.
static const Byte *store_bytes(const char *file, unsigned size) {
  for (unsigned i = 0; i < RB_STORES; i++)
    if (!seen_store[i] && size && size == snapshot->length[i] &&
        !strcmp(file, store_names[i]))
      return payload[i];
  return NULL;
}
#include "field.h"
#ifndef RB_DMI
#define RB_DMI "/sys/class/dmi/id/"
#define RB_INDEX "/etc/msi-index"
#endif
static void msi_supplement(void) {
  FILE *ref = fopen(RB_INDEX, "r");
  if (!ref)
    return;
  char fields[4][160] = {{0}};
  const char *paths[] = {RB_DMI "board_vendor", RB_DMI "board_name",
                         RB_DMI "bios_version", RB_DMI "bios_date"};
  for (int i = 0; i < 4; i++) {
    FILE *f = fopen(paths[i], "r");
    if (f) {
      if (fgets(fields[i], sizeof fields[i], f))
        fields[i][strcspn(fields[i], "\r\n")] = 0;
      fclose(f);
    }
  }
  if (matches_msi(fields[0], fields[1], fields[2], fields[3])) {
    char line[2800];
    while (fgets(line, sizeof line, ref)) {
      if (strncmp(line, "I\t", 2))
        continue;
      line[strcspn(line, "\r\n")] = 0;
      char *spec = line + 2, *name = strsep(&spec, "\t"),
           *menu = strsep(&spec, "\t"), *info = strsep(&spec, "\t");
      if (!info || !menu || !spec || strcasestr(name, "secret") ||
          strcasestr(name, "password"))
        continue;
      char val[160], detail[800];
      const char *decoded = resolve_field(spec, info, val);
      if (decoded) {
        snprintf(detail, sizeof detail,
                 "Preboot bytes / MSI reference map / %s", info);
        emit_preboot(name, menu, detail, decoded);
      }
    }
  }
  fclose(ref);
}
