// SPDX-License-Identifier: GPL-2.0-or-later
// Shared scalar decoding. The caller supplies a source-specific store_bytes.
#include <errno.h>
#include <inttypes.h>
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
static int matches_msi(const char *vendor, const char *board,
                       const char *version, const char *date) {
  return (strcasestr(vendor, "micro-star") || !strcasecmp(vendor, "MSI")) &&
         !strcmp(board, "A320M-A PRO (MS-7C51)") && !strcmp(version, "1.30") &&
         !strcmp(date, "11/08/2019");
}
