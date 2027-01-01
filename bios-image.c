// SPDX-License-Identifier: GPL-2.0-or-later
// Offline, read-only HII package discovery. Never execute firmware or IFR.
#define _GNU_SOURCE
#include <fcntl.h>
#include <lzma.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
typedef unsigned char Byte;
#define MB (1024u * 1024)
static unsigned u16(const Byte *p) { return p[0] + 256u * p[1]; }
static unsigned len24(const Byte *p) { return u16(p) + 65536u * p[2]; }
static unsigned u32(const Byte *p) { return len24(p) + ((unsigned)p[3] << 24); }
static int raw;
static char binding[1024];
// HII buffer stores and UEFI variables share a layout only on some firmware.
// Export candidate coordinates, never a write location or a presumed value.
typedef struct {
  unsigned id, size;
  char file[115];
} Store;
static Store stores[512];
static unsigned store_count;
static void get_stores(const Byte *p, unsigned n) {
  store_count = 0;
  for (unsigned j = 4; j < n;) {
    const Byte *q = p + j;
    unsigned len = q[1] & 127;
    j += len;
    if (*q != 0x24 && *q != 0x26)
      continue;
    int efi = *q == 0x26;
    unsigned start = efi ? 26 : 22;
    if (len <= start + 1 || q[len - 1] || len - start > 76)
      continue;
    if (store_count == 512) {
      store_count = 0;
      return;
    }
    Store *s = stores + store_count++;
    s->id = u16(q + (efi ? 2 : 18));
    s->size = u16(q + start - 2);
    const Byte *g = q + (efi ? 4 : 2);
    for (unsigned k = start; k < len - 1; k++)
      if (!((q[k] >= 'A' && q[k] <= 'Z') || (q[k] >= 'a' && q[k] <= 'z') ||
            (q[k] >= '0' && q[k] <= '9') || q[k] == '_'))
        s->size = 0;
    snprintf(s->file, sizeof s->file,
             "%.75s-%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             q + start, u32(g), u16(g + 4), u16(g + 6), g[8], g[9], g[10],
             g[11], g[12], g[13], g[14], g[15]);
  }
}
static void bind_question(const Byte *q, unsigned len) {
  if (len < 14 || !u16(q + 8) || (*q != 5 && *q != 6 && *q != 7))
    return;
  unsigned width = *q == 6 ? 1 : 1u << (q[13] & 3);
  if (*q != 6 && (len < 14 + 3 * width || !(q[13] & 0x30)))
    return;
  unsigned off = u16(q + 10);
  Store *found = NULL;
  for (unsigned k = 0; k < store_count; k++) {
    if (stores[k].id != u16(q + 8))
      continue;
    if (found)
      return;
    found = stores + k;
  }
  if (!found || off + width > found->size)
    return;
  snprintf(binding, sizeof binding, "%s %u %u %u %u", found->file, found->size,
           off, width, *q);
}

#include "preboot-decode.h"
static unsigned packages, questions, gaps, volumes, expanded, records;
static size_t work = 256 * MB;
static void spend(size_t n) {
  if (n > work) {
    fprintf(stderr, "Image parsing budget exceeded.\n");
    exit(2);
  }
  work -= n;
}
static void row(char group, const char *name, const char *detail,
                const char *info) {
  if (++records > 32768) {
    fprintf(stderr, "Too many records.\n");
    exit(2);
  }
  if (snapshot) {
    printf("%c\t%s\t%s\t%s%s%s\t%s\n", group == 'I' ? 'P' : 'T', name, detail,
           *captured ? origin : "Preboot", " / ", info, captured);
    captured[0] = origin[0] = 0;
  } else if (!raw)
    printf("%c\t%s\t%s\t%s\t%s\n", group, name, detail, info, binding);
  binding[0] = 0;
  if (group == 'T')
    gaps++;
  else
    questions++;
}
static const Byte *strings[65536];
// Index common UCS-2 blocks. Stop on unknown encodings to avoid shifting IDs.
static int index_strings(const Byte *s) {
  memset(strings, 0, sizeof strings);
  unsigned n = len24(s), i = u32(s + 8), id = 1;
  spend(n + sizeof strings);
  while (i < n && id < 65536) {
    unsigned t = s[i++], count = 1;
    if (!t)
      return 1;
    if (t == 0x21 && n - i >= 2) {
      id += u16(s + i);
      i += 2;
      continue;
    }
    if (t == 0x22 && i < n) {
      id += s[i++];
      continue;
    }
    if (t == 0x20 && n - i >= 2) {
      unsigned ref = u16(s + i);
      if (ref >= id)
        return 0;
      strings[id++] = strings[ref];
      i += 2;
      continue;
    }
    if (t < 0x14 || t > 0x17)
      return 0;
    if (t & 1) {
      if (i >= n)
        return 0;
      i++;
    }
    if (t & 2) {
      if (n - i < 2)
        return 0;
      count = u16(s + i);
      i += 2;
    }
    while (count--) {
      if (id >= 65536)
        return 0;
      unsigned start = i;
      while (i + 1 < n && u16(s + i))
        i += 2;
      if (i + 1 >= n)
        return 0;
      strings[id++] = s + start;
      i += 2;
    }
  }
  return 0;
}
static void label(unsigned id, char *out, size_t cap) {
  const Byte *p = strings[id];
  size_t i = 0;
  for (; p && u16(p) && i + 4 < cap; p += 2) {
    unsigned c = u16(p);
    if (c < 32 || c == 127)
      c = ' ';
    if (c >= 0xd800 && c <= 0xdfff)
      c = '?';
    if (c < 128)
      out[i++] = c;
    else {
      if (c >= 2048) {
        out[i++] = 224 | (c >> 12);
        out[i++] = 128 | ((c >> 6) & 63);
      } else
        out[i++] = 192 | (c >> 6);
      out[i++] = 128 | (c & 63);
    }
  }
  while (i && out[i - 1] == ' ')
    i--;
  out[i] = 0;
}
static int valid(const Byte *p, unsigned n) {
  unsigned depth = 0;
  spend(n);
  for (unsigned i = 4; i < n;) {
    if (n - i < 2)
      return 0;
    unsigned len = p[i + 1] & 127;
    if (len < 2 || len > n - i)
      return 0;
    if (p[i] == 0x29) {
      if (!depth)
        return 0;
      depth--;
    }
    if (p[i + 1] & 128)
      depth++;
    i += len;
  }
  return !depth;
}
#include "visibility.h"
static void forms(const Byte *p, unsigned offset, unsigned section,
                  const Byte *s) {
  unsigned n = len24(p);
  packages++;
  get_stores(p, n);
  Guard guards[32];
  unsigned guard_count = 0, uncertain = 0, form_id = 0;
  char guid[33] = "";
  if (snapshot)
    probe_refs(p, n);
  unsigned depth_now = 0, vendor_scope = 0;
  char loc[130], menu[130] = "", name[200], info[900];
  snprintf(loc, sizeof loc, "Section %X / forms %X", section, offset);
  if (!s || !index_strings(s)) {
    if (!s) {
      spend(sizeof strings);
      memset(strings, 0, sizeof strings);
    }
    row('T', s ? "Partial string table" : "Missing English strings", loc,
        "Unresolved names use their string IDs");
  }
  for (unsigned i = 4; i < n;) {
    const Byte *q = p + i;
    unsigned op = *q, len = q[1] & 127, pos = i;
    i += len;
    if (raw) {
      printf("%08X/%08X+%06X  %02X  ", section, offset, pos, op);
      for (unsigned k = 0; k < len; k++)
        printf("%02X", q[k]);
      putchar('\n');
    }
    if (op == 0x29) {
      if (depth_now == vendor_scope)
        vendor_scope = 0;
      depth_now--;
    }
    if (q[1] & 128) {
      depth_now++;
      if (op == 0x5f && !vendor_scope)
        vendor_scope = depth_now;
    }
    if (snapshot) {
      while (guard_count && guards[guard_count - 1].depth > depth_now)
        guard_count--;
      if (op == 14 && len >= 18) {
        for (int k = 0; k < 16; k++)
          sprintf(guid + 2 * k, "%02X", q[k + 2]);
        form_id = 0;
      }
      if (op == 1 && len >= 6)
        form_id = u16(q + 2);
      if (op == 0xa || op == 0x19 || op == 0x1e) {
        if (guard_count >= 32 || !(q[1] & 128))
          uncertain = 1;
        else {
          Guard *g = guards + guard_count++;
          *g = (Guard){depth_now, op, 0, -1, ""};
          g->truth = guard_test(p + i, p + n, &g->ref, g->predicate);
        }
      }
    }
    if (snapshot && op == 3 && len >= 8) {
      label(u16(q + 2), name, sizeof name);
      label(u16(q + 6), captured, sizeof captured);
      if (*name && *captured && !strcasestr(name, "password") &&
          !strcasestr(name, "secret"))
        printf("T\t%s\t%s\tPreboot text / %s\t\n", name,
               *menu ? menu : "Firmware text", captured);
      captured[0] = 0;
    }
    if (op == 1 && len >= 6) {
      label(u16(q + 4), menu, sizeof menu);
      continue;
    }
    const char *type = op == 5                 ? "Choice"
                       : op == 6               ? "Checkbox"
                       : op == 7               ? "Number"
                       : op == 8               ? "Password"
                       : op == 12              ? "Action"
                       : op == 15 && len >= 15 ? "Menu link"
                       : op == 0x1a            ? "Date"
                       : op == 0x1b            ? "Time"
                       : op == 0x1c            ? "Text"
                       : op == 0x23            ? "Ordered list"
                                               : NULL;
    if (!type || len < 13) {
      if (op == 0x5f || op >= 0x65 || type) {
        snprintf(name, sizeof name, "IFR opcode 0x%02X", op);
        snprintf(info, sizeof info, "+%X   ", pos);
        for (unsigned k = 0; k < len; k++)
          sprintf(info + strlen(info), "%02X", q[k]);
        row('T', name, loc, info);
      }
      continue;
    }
    label(u16(q + 2), name, sizeof name);
    int supported = *name && (op == 5 || op == 6 || op == 7);
    if (!*name)
      snprintf(name, sizeof name, "String #%u", u16(q + 2));
    snprintf(info, sizeof info, "Q%04X  /  %s  /  %X:%X+%X", u16(q + 6), type,
             section, offset, pos);
    if (op == 15)
      snprintf(info + strlen(info), sizeof info - strlen(info),
               "  Target form F%04X", u16(q + 13));
    if (snapshot && supported &&
        (strcasestr(name, "xmp") || strcasestr(name, "expo") ||
         strcasestr(name, "memory profile") || strcasestr(name, "fan") ||
         strcasestr(name, "pwm") || strcasestr(name, "pump") ||
         strcasestr(name, "d.o.c.p") || strcasestr(name, "docp"))) {
      probe_label(info + strlen(info), sizeof info - strlen(info), guards,
                  guard_count, uncertain || vendor_scope, q, form_id, guid,
                  p + n);
    }
    char help[240] = {0};
    if (u16(q + 4))
      label(u16(q + 4), help, sizeof help);
    if (*help && strcmp(help, name) && !strchr(help, '|'))
      snprintf(info + strlen(info), sizeof info - strlen(info), "  Help: %s",
               help);
    uint64_t current = 0;
    int matched = 0, have = 0;
    if (supported && !vendor_scope) {
      if (!snapshot)
        bind_question(q, len);
      else if (!strcasestr(name, "password") && !strcasestr(name, "secret"))
        have = capture_value(q, len, &current);
    }
    if (op == 5 && (q[1] & 128)) {
      unsigned depth = 1;
      for (unsigned j = i; j < n && depth;) {
        unsigned l = p[j + 1] & 127;
        spend(l);
        if (p[j] == 9 && l >= 6) {
          char choice[110];
          label(u16(p + j + 2), choice, sizeof choice);
          if (have && p[j + 5] <= 3 && l >= 6 + (1u << p[j + 5])) {
            uint64_t code = 0;
            memcpy(&code, p + j + 6, 1u << p[j + 5]);
            if (code == current) {
              if (!matched++)
                strcpy(captured, choice);
              else
                captured[0] = 0;
            }
          }
          if (*binding) {
            unsigned t = p[j + 5];
            if (!*choice || t > 3 || l < 6 + (1u << t) ||
                strlen(binding) > sizeof binding - 24 ||
                strlen(info) + strlen(choice) + 6 >= sizeof info ||
                strstr(choice, "  |  "))
              binding[0] = 0;
            else {
              uint64_t value = 0;
              memcpy(&value, p + j + 6, 1u << t);
              snprintf(binding + strlen(binding),
                       sizeof binding - strlen(binding), " %llu",
                       (unsigned long long)value);
            }
          }
          if (*choice)
            snprintf(info + strlen(info), sizeof info - strlen(info), "  |  %s",
                     choice);
        }
        if (p[j] == 0x29)
          depth--;
        if (p[j + 1] & 128)
          depth++;
        j += l;
      }
    }
    row(supported ? 'I' : 'T', name, *menu ? menu : type, info);
  }
}
static void scan(const Byte *b, unsigned n, unsigned section) {
  // Adjacent packages may be ordered strings/forms or forms/strings.
  for (unsigned i = 0; i + 28 <= n; i++) {
    if (b[i + 3] != 2 || b[i + 4] != 14 || !(b[i + 5] & 128) ||
        (b[i + 5] & 127) < 23)
      continue;
    unsigned l = len24(b + i);
    if (l < 28 || l > n - i)
      continue;
    if (b[i + l - 2] != 0x29 || b[i + l - 1] != 2)
      continue;
    if (!valid(b + i, l)) {
      row('T', "Malformed forms candidate", "Skipped",
          "Invalid length or scope");
      continue;
    }
    const Byte *best = NULL;
    unsigned gap = 16385;
    unsigned start = i > 4 * MB ? i - 4 * MB : 0,
             end = i + l + 4096 < n ? i + l + 4096 : n;
    spend(end - start);
    for (unsigned j = start; j < end && j + 52 <= n; j++) {
      if (b[j + 3] != 4 || memcmp(b + j + 46, "en-", 3))
        continue;
      unsigned size = len24(b + j), hdr = u32(b + j + 4);
      if (size > n - j || hdr < 52 || hdr >= size || u32(b + j + 8) != hdr ||
          !memchr(b + j + 46, 0, hdr - 46))
        continue;
      unsigned d = j >= i + l      ? j - i - l
                   : j + size <= i ? i - j - size
                                   : 16385;
      if (d < gap) {
        best = b + j;
        gap = d;
      }
    }
    forms(b + i, i, section, best);
    i += l - 1;
  }
}
static void image(const Byte *b, unsigned n) {
  static const Byte guid[] = {0x98, 0x58, 0x4e, 0xee, 0x14, 0x39, 0x59, 0x42,
                              0x9d, 0x6e, 0xdc, 0x7b, 0xd7, 0x94, 0x03, 0xcf};
  scan(b, n, 0);
  for (unsigned i = 0; i + 37 <= n; i++) {
    if (b[i + 3] != 2 || memcmp(b + i + 4, guid, 16))
      continue;
    unsigned len = len24(b + i), skip = u16(b + i + 20);
    if (skip < 24 || len > n - i || skip > len || len - skip < 13) {
      row('T', "Invalid LZMA section", "Skipped", "Bad section bounds");
      continue;
    }
    const Byte *src = b + i + skip;
    unsigned out = u32(src + 5);
    if (!out || out > 48 * MB || u32(src + 9) || expanded + out > 96 * MB) {
      row('T', "LZMA size limit", "Skipped",
          "Unrecognized or oversized volume");
      continue;
    }
    expanded += out;
    Byte *d = malloc(out);
    lzma_stream z = LZMA_STREAM_INIT;
    int ok = d && lzma_alone_decoder(&z, 32 * MB) == LZMA_OK;
    if (ok) {
      z.next_in = src;
      z.avail_in = len - skip;
      z.next_out = d;
      z.avail_out = out;
      ok = lzma_code(&z, LZMA_FINISH) == LZMA_STREAM_END && z.total_out == out;
    }
    if (ok) {
      volumes++;
      scan(d, out, i);
    } else
      row('T', "Unreadable LZMA section", "Skipped", "Could not decode volume");
    free(d);
    lzma_end(&z);
    i += len - 1;
  }
}
#define grub_memcmp memcmp
#define word u16
#define pkglen len24
#include "form-match.h"
#define grub_memmove memmove
#include "discovered.h"
#include "guide.h"
#include "route-plan.h"
#include "route-match.h"
#undef grub_memmove
#undef pkglen
#undef word
#undef grub_memcmp
// Each exported HII package list carries its own string IDs. Do not guess
// adjacency across lists as the offline ROM scanner sometimes has to.
static int preboot(const Byte *b, unsigned n) {
  if (n < sizeof(struct rb_header))
    return 0;
  snapshot = (const struct rb_header *)b;
  unsigned start = sizeof *snapshot;
  if (snapshot->magic != RB_MAGIC || snapshot->hii > RB_MAX_HII ||
      snapshot->hii > n - start || snapshot->status > RB_LOW_MEMORY ||
      snapshot->routed >> RB_STORES)
    return 0;
  unsigned end = start + snapshot->hii, pos = end, count = 0;
  for (unsigned i = 0; i < RB_KEYS; i++) {
    unsigned size = snapshot->length[i];
    if (size > RB_MAX_STORE || size > n - pos)
      return 0;
    payload[i] = b + pos;
    pos += size;
    if (size)
      count++;
  }
  if (pos != n)
    return 0;
  discover(b + start, snapshot->hii);
  init_names();
  globals();
  unsigned lists = 0, xmp_pages = 0, fan_pages = 0;
  while (start < end) {
    if (end - start < 24)
      return 0;
    unsigned size = u32(b + start + 16);
    if (size < 24 || size > end - start)
      return 0;
    xmp_pages += target_form(b + start, size, &msi_setup, 0x2713);
    fan_pages += target_form(b + start, size, &msi_setup, 0x28be);
    unsigned limit = start + size;
    const Byte *strings_pkg = NULL;
    for (unsigned j = start + 20; j < limit;) {
      if (limit - j < 4)
        return 0;
      unsigned l = len24(b + j);
      if (l < 4 || l > limit - j)
        return 0;
      const Byte *s = b + j;
      if (s[3] == 4 && l >= 50) {
        unsigned hdr = u32(s + 4);
        if (hdr >= 49 && hdr < l && hdr == u32(s + 8) &&
            memchr(s + 46, 0, hdr - 46) &&
            (!memcmp(s + 46, "en-", 3) || !memcmp(s + 46, "en\0", 3)))
          strings_pkg = s;
      }
      j += l;
    }
    for (unsigned j = start + 20; j < limit;) {
      unsigned l = len24(b + j);
      if (b[j + 3] == 2) {
        if (l >= 28 && b[j + 4] == 14 && (b[j + 5] & 127) >= 23 &&
            valid(b + j, l))
          forms(b + j, j, start, strings_pkg);
        else
          row('T', "Unsupported form package", "Preboot",
              "Malformed or nonstandard IFR");
      }
      j += l;
    }
    start = limit;
    lists++;
  }
  const char *message[] = {"UEFI snapshot", "No HII protocol",
                           "HII export failed", "HII over 16 MiB",
                           "Not enough firmware memory"};
  printf("H\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n", message[snapshot->status],
         lists, packages, count, snapshot->hii, xmp_pages, fan_pages,
         snapshot->routed);
  for (unsigned kind = 1; kind <= 2; kind++) {
    struct binding m = {0};
    if (!find_binding(snapshot, kind, &m))
      continue;
    printf("HMAP\t");
    for (unsigned j = 0; j < sizeof m; j++)
      printf("%02X", ((uint8_t *)&m)[j]);
    putchar('\n');
  }
  msi_supplement();
  return !fflush(stdout) && !ferror(stdout);
}

int main(int argc, char **argv) {
  int boot = argc == 3 && !strcmp(argv[1], "--preboot");
  if (boot) {
    argv++;
    argc--;
  }
  if (argc == 3 && !strcmp(argv[1], "--raw")) {
    raw = 1;
    argv++;
    argc--;
  }
  if (argc != 2)
    return 2;
  int fd = open(argv[1], O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
      st.st_size > 64 * MB) {
    fprintf(stderr,
            "Expected an extracted BIOS image (regular file, up to 64 MiB).\n");
    return 2;
  }
  unsigned n = st.st_size;
  Byte *b = malloc(n);
  FILE *f = fdopen(fd, "rb");
  if (!b || !f || fread(b, 1, n, f) != n)
    return 2;
  fclose(f);
  if (boot) {
    int ok = preboot(b, n);
    free(b);
    return ok ? 0 : 1;
  }
  image(b, n);
  free(b);
  fprintf(stderr,
          "%u bytes scanned, %u LZMA sections decoded, %u form packages, %u "
          "recognized questions, %u other records. Partial definitions only.\n",
          n, volumes, packages, questions, gaps);
  return !packages || fflush(stdout) || ferror(stdout);
}
