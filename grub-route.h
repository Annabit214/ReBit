// SPDX-License-Identifier: GPL-3.0-or-later
// Read a matching driver's buffer using EFI_HII_CONFIG_ROUTING_PROTOCOL.
// Only verified dedicated tuning blocks are eligible for RouteConfig.
#define EFI_CALL __attribute__((ms_abi))
struct routing {
  size_t(EFI_CALL *extract)(struct routing *, uint16_t *, uint16_t **,
                            uint16_t **);
  void *export_config;
  size_t(EFI_CALL *route)(struct routing *, uint16_t *, uint16_t **);
};
struct boot_services {
  uint64_t header[3];
  void *before_free_pool[6];
  size_t(EFI_CALL *free_pool)(void *);
};
struct system_table {
  uint64_t before_boot_services[12];
  struct boot_services *boot;
};
extern struct system_table *grub_efi_system_table;
extern int grub_memcmp(const void *, const void *, size_t);
static const struct rb_guid routing_guid = {
    0x587e72d7, 0xcc50, 0x4f79, {0x82, 9, 0xca, 0x29, 0x1f, 0xc1, 0xa1, 0x0f}};
struct route {
  const uint8_t *path;
  unsigned bytes, size;
  int seen;
};
static unsigned word(const uint8_t *p) { return p[0] + 256u * p[1]; }
static unsigned pkglen(const uint8_t *p) { return word(p) + 65536u * p[2]; }
#include "discovered.h"
static int usable_path(const uint8_t *p, unsigned n) {
  if (n > 256)
    return 0;
  while (n >= 4) {
    unsigned l = word(p + 2);
    if (l < 4 || l > n)
      return 0;
    if (p[0] == 127)
      return p[1] == 255 && n == 4 && l == 4;
    n -= l;
    p += l;
  }
  return 0;
}
static void read_routes(struct route *r, const uint8_t *data, size_t n) {
  while (n >= 20) {
    unsigned size = pkglen(data + 16);
    if (data[19] || size < 24 || size > n)
      return;
    const uint8_t *path = NULL;
    unsigned bytes = 0;
    for (unsigned j = 20; j < size;) {
      if (size - j < 4)
        return;
      unsigned len = pkglen(data + j);
      if (len < 4 || len > size - j)
        return;
      if (data[j + 3] == 8 && usable_path(data + j + 4, len - 4)) {
        path = data + j + 4;
        bytes = len - 4;
      }
      j += len;
    }
    for (unsigned j = 20; path && j < size;) {
      unsigned len = pkglen(data + j);
      if (data[j + 3] == 2) {
        for (unsigned k = 4; k + 2 <= len;) {
          const uint8_t *q = data + j + k;
          unsigned l = q[1] & 127;
          if (l < 2 || l > len - k)
            break;
          if (q[0] == 0x24 && l > 23 && !q[l - 1] && word(q + 20)) {
            for (unsigned i = 0; i < RB_STORES; i++) {
              const char *name = rb_keys[i].name;
              if (!name)
                continue;
              unsigned t = 0;
              while (name[t])
                t++;
              if (l == 23 + t && !grub_memcmp(name, q + 22, t) &&
                  !grub_memcmp(&rb_keys[i].guid, q + 2, 16)) {
                r[i].seen++;
                r[i].path = path;
                r[i].bytes = bytes;
                r[i].size = word(q + 20);
              }
            }
          }
          k += l;
        }
      }
      j += len;
    }
    data += size;
    n -= size;
  }
}
static uint16_t *literal(uint16_t *p, const char *str) {
  while (*str)
    *p++ = *str++;
  return p;
}
static uint16_t *encode(uint16_t *p, unsigned v, unsigned digits) {
  while (digits)
    *p++ = "0123456789abcdef"[(v >> (4 * --digits)) & 15];
  return p;
}
static int nibble(unsigned c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  c |= 32;
  return c >= 'a' && c <= 'f' ? (int)c - 'a' + 10 : -1;
}
static uint16_t *route_header(uint16_t *request, const struct route *r,
                              unsigned i) {
  uint16_t *p = literal(request, "GUID=");
  const uint8_t *g = (const uint8_t *)&rb_keys[i].guid;
  for (unsigned k = 0; k < 16; k++)
    p = encode(p, g[k], 2);
  p = literal(p, "&NAME=");
  for (const char *q = rb_keys[i].name; *q; q++)
    p = encode(p, *q, 4);
  p = literal(p, "&PATH=");
  for (unsigned k = 0; k < r->bytes; k++)
    p = encode(p, r->path[k], 2);
  p = literal(p, "&OFFSET=0&WIDTH=");
  p = encode(p, r->size, 4);
  *p = 0;
  return p;
}
static int extract(struct routing *router, const struct route *r, unsigned i,
                   char *out) {
  if (!router || !router->extract || r->seen != 1 || !r->size ||
      r->size > 16384)
    return 0;
  uint16_t request[800], *p = route_header(request, r, i);
  uint16_t *result = NULL, *progress = NULL;
  size_t code = router->extract(router, request, &progress, &result);
  int ok = 0;
  if (!code && result) {
    // Accept only an exact echoed request followed by a single full block.
    p = literal(p, "&VALUE=");
    unsigned k = 0;
    while (k < (unsigned)(p - request) && result[k] &&
           (result[k] | 32) == (request[k] | 32))
      k++;
    if (k == (unsigned)(p - request)) {
      unsigned j = 0;
      for (; j < r->size; j++) {
        int high = nibble(result[k++]);
        if (high < 0)
          break;
        int low = nibble(result[k++]);
        if (low < 0)
          break;
        out[r->size - j - 1] = (char)((high << 4) | low);
      }
      ok = j == r->size && (!result[k] || result[k] == '&');
    }
  }
  if (result)
    grub_efi_system_table->boot->free_pool(result);
  return ok;
}
