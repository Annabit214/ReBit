// SPDX-License-Identifier: GPL-2.0-or-later
#include "guide.h"
#include "route-plan.h"
#ifndef GUIDE_INDEX
#define GUIDE_INDEX "/run/preboot-index"
#endif
static int legacy_pages(void) {
  char board[160], version[128], date[64], maker[160];
  if (!fw_line(FW_SYS "/class/dmi/id/board_name", board, sizeof board) ||
      !fw_line(FW_SYS "/class/dmi/id/board_vendor", maker, sizeof maker) ||
      !fw_line(FW_SYS "/class/dmi/id/bios_version", version, sizeof version) ||
      !fw_line(FW_SYS "/class/dmi/id/bios_date", date, sizeof date) ||
      (!strcasestr(maker, "micro-star") && strcasecmp(maker, "MSI")) ||
      strcmp(board, "A320M-A PRO (MS-7C51)") || strcmp(version, "1.30") ||
      strcmp(date, "11/08/2019"))
    return 0;
  FILE *f = fopen(GUIDE_INDEX, "r");
  char line[1600];
  int pages = 0;
  while (f && fgets(line, sizeof line, f)) {
    unsigned x, fan;
    if (sscanf(line, "H\tUEFI snapshot\t%*u\t%*u\t%*u\t%*u\t%u\t%u", &x,
               &fan) == 2) {
      pages = (x == 1) + 2 * (fan == 1);
      break;
    }
  }
  if (f)
    fclose(f);
  return pages;
}
// Only page navigation. A label or description never authorizes a write.
static int live_pages(struct page_ref pages[2]) {
  FILE *f = fopen(GUIDE_INDEX, "r");
  char line[1600];
  int seen = 0, ambiguous = 0;
  while (f && fgets(line, sizeof line, f)) {
    if (strncmp(line, "P\t", 2) || strstr(line, "MSI reference map"))
      continue;
    char *p = line + 2, *name = strsep(&p, "\t");
    if (!p || !strsep(&p, "\t") || !p)
      continue;
    char *info = strsep(&p, "\t");
    const char *marker = strstr(info, " / Q");
    if (!marker)
      continue;
    unsigned q = 0, form = 0;
    char type[16], guid[33];
    if (sscanf(marker, " / Q%4x / %15s / %*s / %*s %*s %*s / %32[0-9A-F]-F%4x",
               &q, type, guid, &form) != 4 ||
        !q || !form || strlen(guid) != 32)
      continue;
    int fan = !strcmp(type, "Number") && strcasestr(name, "CPU Fan") &&
              (strcasestr(name, "temperature") || strcasestr(name, "pwm") ||
               strcasestr(name, "fan speed"));
    if (!fan && (strcmp(type, "Choice") ||
                 !(strcasestr(name, "XMP") || !strcasecmp(name, "EXPO") ||
                   !strcasecmp(name, "DOCP") || !strcasecmp(name, "D.O.C.P.") ||
                   (strcasestr(name, "memory profile") &&
                    (strcasestr(info, "XMP") || strcasestr(info, "EXPO"))))))
      continue;
    struct page_ref r = {.form = form, .question = q, .opcode = fan ? 7 : 5};
    for (int i = 0; i < 16; i++)
      sscanf(guid + 2 * i, "%2hhx", r.guid + i);
    int bit = 1 << fan;
    if ((seen & bit) &&
        (pages[fan].form != form || memcmp(pages[fan].guid, r.guid, 16)))
      ambiguous |= bit;
    pages[fan] = r;
    seen |= bit;
  }
  if (f)
    fclose(f);
  for (int j = 0; j < 2; j++)
    if (ambiguous & (1 << j))
      memset(pages + j, 0, sizeof *pages);
  return seen & ~ambiguous;
}
static int guide_pages(void) {
  struct page_ref refs[2] = {0};
  return live_pages(refs) | legacy_pages();
}
static int guide_pending(void) {
  struct guide check;
  return efi_file_value(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX, &check,
                        sizeof check) != -1;
}
static int direct_map(unsigned kind, struct binding *out) {
  FILE *f = fopen(GUIDE_INDEX, "r");
  char line[1600];
  int found = 0;
  while (f && fgets(line, sizeof line, f)) {
    if (strncmp(line, "HMAP\t", 5) || strlen(line) != 6 + sizeof *out * 2)
      continue;
    struct binding m;
    for (unsigned i = 0; i < sizeof m; i++)
      if (sscanf(line + 5 + 2 * i, "%2hhx", ((uint8_t *)&m) + i) != 1) {
        fclose(f);
        return 0;
      }
    if (m.kind == kind) {
      if (kind == 2)
        for (int j = 0; j < 8; j++)
          if (m.offset[j] >= 8 || !m.step[j]) {
            fclose(f);
            return 0;
          }
      *out = m;
      found++;
    }
  }
  if (f)
    fclose(f);
  return found == 1;
}
static int queue_record(const void *data, size_t n) {
  uint8_t record[4 + sizeof(struct submission)] = {7},
                                   check[sizeof(struct submission)];
  if (n > sizeof check || guide_pending())
    return 0;
  memcpy(record + 4, data, n);
  int fd = open(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX,
                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0)
    return 0;
  int ok = write(fd, record, n + 4) == (ssize_t)(n + 4);
  return !close(fd) && ok &&
         efi_file_value(EFI_ROOT GUIDE_NAME GUIDE_SUFFIX, check,
                        sizeof check) == (int)n &&
         !memcmp(data, check, n);
}
static int submit_next(const struct guide *g) {
  struct submission sub = {.goal = *g};
  uint8_t block[8];
  return direct_map(g->fan ? 2 : 1, &sub.expected) &&
         prepare_block(&sub.expected, g, block) &&
         queue_record(&sub, sizeof sub);
}
static int guide_save(const struct guide *g) {
  int wanted = !!g->profile + 2 * g->fan;
  if (!guide_valid(g) || (guide_pages() & wanted) != wanted || guide_pending())
    return 0;
  struct page_guide request = {.goal = *g};
  if (live_pages(request.pages) & wanted)
    return queue_record(&request, sizeof request);
  return queue_record(g, sizeof *g);
}
