// SPDX-License-Identifier: GPL-2.0-or-later
// The queue binds a semantic request to a live layout. Only a newly
// discovered layout may be passed to the firmware router.
struct binding {
  uint8_t list[16], set[16], store[16], path[256], name[48];
  uint16_t pathlen, form, id[8];
  uint8_t kind, offset[8], low[8], high[8], step[8], codes[3], before[8];
};
struct submission {
  struct guide goal;
  struct binding expected;
};
static inline int prepare_block(const struct binding *m, const struct guide *g,
                                uint8_t *out) {
  if (!guide_valid(g) || (g->fan && g->profile))
    return 0;
  if (m->kind == 1 && g->profile) {
    if (m->before[0] != m->codes[0] && m->before[0] != m->codes[1] &&
        m->before[0] != m->codes[2])
      return 0;
    out[0] = m->codes[g->profile - 1];
    return out[0] != m->before[0];
  }
  if (m->kind != 2 || !g->fan)
    return 0;
  unsigned mask = 0, changed = 0;
  struct guide old = *g;
  for (unsigned j = 0; j < 8; j++) {
    unsigned k = m->offset[j];
    if (k >= 8 || (mask & (1u << k)))
      return 0;
    mask |= 1u << k;
    unsigned a = m->before[k], v = (j % 2 ? g->speed : g->temp)[j / 2];
    (j % 2 ? old.speed : old.temp)[j / 2] = a;
    if (!m->step[j] || a < m->low[j] || a > m->high[j] ||
        (a - m->low[j]) % m->step[j] || v < m->low[j] || v > m->high[j] ||
        (v - m->low[j]) % m->step[j] || (j % 2 ? v < a : v > a) || (!v && a))
      return 0;
    out[k] = v;
    changed |= a != v;
  }
  return changed && guide_valid(&old);
}
