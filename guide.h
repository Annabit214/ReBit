// SPDX-License-Identifier: GPL-2.0-or-later
// Data-only reminder. No addresses, executable strings or setup writes.
struct page_ref {
  uint8_t guid[16];
  uint16_t form, question;
  uint8_t opcode, reserved;
};
#define GUIDE_NAME "ReBitGuide"
#define GUIDE_SUFFIX "-0b41032f-6ffa-4176-85e4-e8622bb251e3"
struct guide {
  uint8_t magic[4], profile, fan, temp[4], speed[4];
};
struct page_guide {
  struct guide goal;
  struct page_ref pages[2];
};
static int guide_valid(const struct guide *g) {
  if (g->magic[0] != 'R' || g->magic[1] != 'B' || g->magic[2] != 'G' ||
      g->magic[3] != 1 || g->profile > 3 || g->fan > 1 ||
      (!g->profile && !g->fan))
    return 0;
  for (unsigned i = 0; i < 4; i++) {
    if (!g->fan) {
      if (g->temp[i] || g->speed[i])
        return 0;
      continue;
    }
    if ((g->temp[i] < 10 && (i || g->temp[i] != 0)) || g->temp[i] > 95 ||
        g->speed[i] < 1 || g->speed[i] > 100 ||
        (i && (g->temp[i] <= g->temp[i - 1] || g->speed[i] < g->speed[i - 1])))
      return 0;
  }
  return 1;
}
