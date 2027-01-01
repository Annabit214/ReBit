// SPDX-License-Identifier: GPL-2.0-or-later
// Same page signatures for the GRUB picker and the Linux snapshot report.
static const struct rb_guid msi_setup = {
    0x7b59104a,
    0xc00d,
    0x4158,
    {0x87, 0xff, 0xf0, 0x4d, 0x63, 0x96, 0xa9, 0x15}};
static int matching_form(const uint8_t *p, size_t n, const struct rb_guid *guid,
                         unsigned form, unsigned question, unsigned opcode) {
  if (n < 24 || p[19] || pkglen(p + 16) != n)
    return 0;
  int found = 0;
  for (size_t pos = 20; pos < n;) {
    if (n - pos < 4)
      return 0;
    unsigned size = pkglen(p + pos);
    if (size < 4 || size > n - pos)
      return 0;
    if (p[pos + 3] == 2) {
      int match = 0, inside_form = 0;
      for (size_t j = pos + 4; j < pos + size;) {
        if (pos + size - j < 2)
          return 0;
        const uint8_t *q = p + j;
        unsigned len = q[1] & 127;
        if (len < 2 || len > pos + size - j)
          return 0;
        if (*q == 14) {
          match = len >= 23 && !grub_memcmp(q + 2, guid, 16);
          inside_form = 0;
        }
        if (*q == 1)
          inside_form = match && len >= 6 && word(q + 2) == form;
        if (inside_form && question && len >= 14 && *q == opcode &&
            word(q + 6) == question) {
          if (found)
            return 0;
          found = 1;
        }
        if (!question && inside_form && len >= 13) {
          unsigned id = word(q + 6);
          if ((form == 1 && *q == 5 && id == 2) ||
              (form == 0x28be && *q == 7 && id == 0x28cb) ||
              (form == 0x2713 && *q == 5 &&
               (id == 0x9b || id == 0x29e7 || id == 0x2a40 || id == 0x2ab6)))
            found = 1;
        }
        j += len;
      }
    }
    pos += size;
  }
  return found;
}

static inline int target_form(const uint8_t *p, size_t n,
                              const struct rb_guid *guid, unsigned form) {
  return matching_form(p, n, guid, form, 0, 0);
}
