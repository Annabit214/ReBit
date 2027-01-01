// SPDX-License-Identifier: GPL-2.0-or-later
// Strict subset of IFR. A dedicated buffer with a single plain form and
// complete byte coverage. Unknown opcodes, scopes and callback flags reject.
static int label_is(const uint8_t *s, unsigned id, const char *text) {
  if (!id)
    return 0;
  unsigned end = pkglen(s), p = word(s + 8);
  while (p < end) {
    unsigned op = s[p++];
    if (op == 0x22 && p < end) {
      if (id <= s[p])
        return 0;
      id -= s[p++];
      continue;
    }
    if (op == 0x21 && p + 2 <= end) {
      if (id <= word(s + p))
        return 0;
      id -= word(s + p);
      p += 2;
      continue;
    }
    if (op != 0x14)
      return 0;
    while (p + 2 <= end && word(s + p)) {
      if (id == 1) {
        unsigned a = word(s + p), b = (unsigned char)*text++;
        if (!b || (a != b && !(a < 128 && (a | 32) >= 'a' && (a | 32) <= 'z' &&
                               (a | 32) == (b | 32))))
          return 0;
      }
      p += 2;
    }
    if (p + 2 > end)
      return 0;
    if (!--id)
      return !*text;
    p += 2;
  }
  return 0;
}
static int plain_form(struct binding *m, const uint8_t *list, unsigned n) {
  const uint8_t *s = NULL, *f = NULL, *path = NULL;
  unsigned bytes = 0;
  for (unsigned j = 20; j < n;) {
    if (n - j < 4)
      return 0;
    const uint8_t *p = list + j;
    unsigned l = pkglen(p);
    if (l < 4 || l > n - j)
      return 0;
    if (p[3] == 2) {
      if (f)
        return 0;
      f = p;
    }
    if (p[3] == 4 && l >= 50 && !grub_memcmp(p + 46, "en", 2) &&
        (p[48] == '-' || !p[48])) {
      if (s || l > 32768 || word(p + 4) < 49 || word(p + 4) >= l ||
          word(p + 6) || grub_memcmp(p + 4, p + 8, 4))
        return 0;
      s = p;
    }
    if (p[3] == 8) {
      if (path || l <= 8 || l > 260)
        return 0;
      path = p + 4;
      bytes = l - 4;
    }
    j += l;
  }
  if (!s || !f || !path)
    return 0;
  // Require a fully terminated English package language.
  unsigned z = 46;
  while (z < word(s + 4) && s[z])
    z++;
  if (z >= word(s + 4))
    return 0;
  unsigned end = pkglen(f), pos = 4;
  if (end < 27 || f[pos] != 14 || !(f[pos + 1] & 128) ||
      (f[pos + 1] & 127) != 23 + 16 * (f[pos + 22] & 3))
    return 0;
  grub_memmove(m->set, f + pos + 2, 16);
  grub_memmove(m->list, list, 16);
  grub_memmove(m->path, path, bytes);
  m->pathlen = bytes;
  pos += f[pos + 1] & 127;
  if (pos + 24 > end)
    return 0;
  const uint8_t *st = f + pos;
  unsigned l = st[1], size = word(st + 20), sid = word(st + 18);
  if (st[0] != 0x24 || !sid || l < 24 || l > 69 || pos + l > end || st[l - 1] ||
      (size != 1 && size != 8))
    return 0;
  for (unsigned j = 22; j < l - 1; j++)
    if (!st[j])
      return 0;
  grub_memmove(m->store, st + 2, 16);
  grub_memmove(m->name, st + 22, l - 22);
  if (!config_name((const char *)m->name))
    return 0;
  m->kind = size == 1 ? 1 : 2;
  pos += l;
  if (pos + 6 > end || f[pos] != 1 || f[pos + 1] != 134 || !word(f + pos + 2))
    return 0;
  m->form = word(f + pos + 2);
  pos += 6;
  unsigned mask = 0, points = 0;
  for (unsigned j = 0; j < size; j++) {
    if (pos + 17 > end)
      return 0;
    const uint8_t *q = f + pos;
    unsigned id = word(q + 6), off = word(q + 10), prompt = word(q + 2),
             help = word(q + 4);
    if (!id || word(q + 8) != sid || off >= size || (mask & (1u << off)) ||
        q[12] || q[13] != 16)
      return 0;
    for (unsigned a = 0; a < j; a++)
      if (m->id[a] == id)
        return 0;
    mask |= 1u << off;
    m->id[j] = id;
    pos += 17;
    if (size == 1) {
      if (*q != 5 || q[1] != 145 || q[16] > 1 ||
          !(label_is(s, prompt, "A-XMP") || label_is(s, prompt, "XMP") ||
            label_is(s, prompt, "EXPO") || label_is(s, prompt, "DOCP") ||
            (label_is(s, prompt, "Memory Profile") &&
             (label_is(s, help, "Select XMP profile") ||
              label_is(s, help, "Select EXPO profile")))))
        return 0;
      unsigned seen = 0;
      for (unsigned k = 0; k < 3; k++) {
        const uint8_t *o = f + pos;
        if (pos + 7 > end || *o != 9 || o[1] != 7 || o[5] || (o[4] & ~0x30))
          return 0;
        unsigned t = word(o + 2), code = o[6],
                 idx = label_is(s, t, "Disabled")    ? 0
                       : label_is(s, t, "Profile 1") ? 1
                       : label_is(s, t, "Profile 2") ? 2
                                                     : 3;
        if (idx == 3 || (seen & (1u << idx)) || code < q[14] || code > q[15])
          return 0;
        m->codes[idx] = code;
        seen |= 1u << idx;
        pos += 7;
      }
      if (m->codes[0] == m->codes[1] || m->codes[0] == m->codes[2] ||
          m->codes[1] == m->codes[2] || pos + 2 > end || word(f + pos) != 0x229)
        return 0;
      pos += 2;
    } else {
      if (*q != 7 || q[1] != 17 || !q[16] || q[14] > q[15])
        return 0;
      char temp[] = "CPU Fan Point 1 Temperature (C)",
           pwm[] = "CPU Fan Point 1 PWM (%)";
      unsigned slot = 0;
      for (; slot < 8; slot++) {
        temp[14] = pwm[14] = '1' + slot / 2;
        if (label_is(s, prompt, slot % 2 ? pwm : temp))
          break;
      }
      if (slot == 8 || (points & (1u << slot)))
        return 0;
      points |= 1u << slot;
      m->offset[slot] = off;
      m->low[slot] = q[14];
      m->high[slot] = q[15];
      m->step[slot] = q[16];
    }
  }
  return pos + 4 == end && word(f + pos) == 0x229 && word(f + pos + 2) == 0x229;
}
static int find_binding(const struct rb_header *h, unsigned kind,
                        struct binding *out) {
  if (h->status || h->hii > RB_MAX_HII)
    return 0;
  const uint8_t *p = (const uint8_t *)(h + 1);
  int found = -1;
  unsigned candidates = 0;
  for (unsigned j = 0; j < h->hii;) {
    if (h->hii - j < 24)
      return 0;
    unsigned n = pkglen(p + j + 16);
    if (p[j + 19] || n < 24 || n > h->hii - j)
      return 0;
    struct binding m = {0};
    if (plain_form(&m, p + j, n) && m.kind == kind) {
      if (++candidates != 1)
        return 0;
      for (unsigned i = RB_FIXED; i < RB_STORES; i++)
        if (rb_keys[i].name && (h->routed & (1u << i)) &&
            h->length[i] == (kind == 1 ? 1 : 8) &&
            !grub_memcmp(&rb_keys[i].guid, m.store, 16)) {
          unsigned k = 0;
          while (m.name[k] && m.name[k] == rb_keys[i].name[k])
            k++;
          if (m.name[k] || rb_keys[i].name[k])
            continue;
          const uint8_t *data = p + h->hii;
          for (unsigned a = 0; a < i; a++)
            data += h->length[a];
          grub_memmove(m.before, data, h->length[i]);
          grub_memmove(out, &m, sizeof m);
          found = i;
        }
    }
    j += n;
  }
  return found < 0 ? 0 : found;
}
