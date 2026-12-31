// SPDX-License-Identifier: GPL-2.0-or-later
// Both sides of the handoff assign the same bounded slots in package order.
// Only scalar setup-related stores. No general variable enumeration.
static char extra_names[RB_STORES - RB_FIXED][48];
static int config_name(const char *name) {
  const char *words[] = {"password",   "secret",    "key",     "auth",
                         "credential", "security",  "token",   "secure",
                         "tsesetup",   "setup",     "ocinfo",  "occonfig",
                         "fan",        "cooling",   "thermal", "memoryconfig",
                         "dramconfig", "overclock", "xmp",     "expo"};
  for (unsigned i = 0; i < sizeof words / sizeof *words; i++)
    for (const char *p = name; *p; p++) {
      unsigned j = 0;
      while (words[i][j] && (p[j] | 32) == words[i][j])
        j++;
      if (!words[i][j])
        return i >= 9;
    }
  return 0;
}
static void discover_store(const uint8_t *q, unsigned l) {
  unsigned efi = *q == 0x26, start = efi ? 26 : 22;
  if ((!efi && *q != 0x24) || l <= start + 1 || l - start > 48 || q[l - 1] ||
      !word(q + start - 2) || word(q + start - 2) > 16384)
    return;
  for (unsigned i = start; i + 1 < l; i++) {
    unsigned c = q[i];
    if ((c < 'A' || c > 'Z') && (c < 'a' || c > 'z') && (c < '0' || c > '9') &&
        c != '_')
      return;
  }
  const char *name = (const char *)q + start;
  if (!config_name(name))
    return;
  for (unsigned i = 0; i < RB_STORES; i++) {
    struct rb_key *key = rb_keys + i;
    if (!key->name) {
      if (i < RB_FIXED)
        return;
      key->name = extra_names[i - RB_FIXED];
      grub_memmove(extra_names[i - RB_FIXED], name, l - start);
      grub_memmove(&key->guid, q + (efi ? 4 : 2), 16);
      return;
    }
    unsigned k = 0;
    while (name[k] && name[k] == key->name[k])
      k++;
    if (!name[k] && !key->name[k] &&
        !grub_memcmp(&key->guid, q + (efi ? 4 : 2), 16))
      return;
  }
}
static void discover(const uint8_t *p, unsigned n) {
  for (unsigned i = RB_FIXED; i < RB_STORES; i++)
    rb_keys[i].name = NULL;
  while (n >= 20 && !rb_keys[RB_STORES - 1].name) {
    unsigned end = pkglen(p + 16);
    if (p[19] || end < 24 || end > n)
      return;
    for (unsigned j = 20; j < end;) {
      if (end - j < 4)
        return;
      unsigned l = pkglen(p + j);
      if (l < 4 || l > end - j)
        return;
      if (p[j + 3] == 2)
        for (unsigned k = j + 4; k + 2 <= j + l;) {
          unsigned len = p[k + 1] & 127;
          if (len < 2 || len > j + l - k)
            break;
          discover_store(p + k, len);
          k += len;
        }
      j += l;
    }
    p += end;
    n -= end;
  }
}
