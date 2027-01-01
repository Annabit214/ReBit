// SPDX-License-Identifier: GPL-2.0-or-later
// Read a small subset of IFR predicates. Unknown expressions stay unknown.
// No firmware execution, no evaluation of writes or callbacks.
typedef struct {
  unsigned depth, op, ref;
  int truth;
  char predicate[36];
} Guard;
static const Byte *refs[65536];
static int guard_test(const Byte *q, const Byte *end, unsigned *ref,
                      char *predicate) {
  if (end - q < 2)
    return -1;
  unsigned len = q[1] & 127;
  if (len < 2 || end - q < len)
    return -1;
  if (*q == 0x46 || *q == 0x47)
    return len == 2 && !(q[1] & 128) ? *q == 0x46 : -1;
  if ((*q != 0x12 && *q != 0x14) || len < 6)
    return -1;
  *ref = u16(q + 2);
  const Byte *field = refs[*ref];
  if (!field || field == end)
    return -1;
  unsigned count = *q == 0x12 ? 1 : u16(q + 4), at = *q == 0x12 ? 4 : 6;
  if (!count || len != at + 2 * count)
    return -1;
  int negate = q[1] & 128;
  if (negate && (end - q < len + 4 || q[len] != 0x17 || q[len + 1] != 2 ||
                 q[len + 2] != 0x29 || q[len + 3] != 2))
    return -1;
  if (count <= 4) {
    strcpy(predicate, negate ? " != " : " = ");
    for (unsigned k = 0; k < count; k++)
      snprintf(predicate + strlen(predicate), 36 - strlen(predicate), "%s%u",
               k ? "," : "", u16(q + at + 2 * k));
  }
  uint64_t v;
  if (!capture_value(field, field[1] & 127, &v))
    return -1;
  captured[0] = origin[0] = 0;
  unsigned match = 0;
  for (unsigned k = 0; k < count; k++)
    match |= u16(q + at + 2 * k) == v;
  return negate ? !match : match;
}
static void probe_refs(const Byte *p, unsigned n) {
  memset(refs, 0, sizeof refs);
  spend(sizeof refs);
  unsigned vendor = 0, depth = 0;
  for (unsigned i = 4; i < n;) {
    const Byte *q = p + i;
    unsigned l = q[1] & 127;
    if (*q == 0x29) {
      if (depth == vendor)
        vendor = 0;
      depth--;
    }
    if (q[1] & 128) {
      depth++;
      if (*q == 0x5f && !vendor)
        vendor = depth;
    }
    if (l >= 14 && (*q == 5 || *q == 6 || *q == 7)) {
      unsigned id = u16(q + 6);
      refs[id] = vendor || refs[id] ? p + n : q;
    }
    i += l;
  }
}
static void probe_label(char *out, size_t cap, const Guard *guards,
                        unsigned count, unsigned uncertain, const Byte *q,
                        unsigned form, const char *guid, const Byte *end) {
  int hide = 0, locked = q[12] & 1, gray_unknown = 0;
  char deps[94] = "", reasons[252] = "";
  for (unsigned j = 0; j < count; j++) {
    Guard g = guards[j];
    if (g.op == 0x19) {
      locked |= g.truth == 1;
      gray_unknown |= g.truth < 0;
    } else {
      hide |= g.truth == 1;
      uncertain |= g.truth < 0;
    }
    if (g.ref) {
      char prompt[48] = "";
      const Byte *field = refs[g.ref];
      if (field && field != end)
        label(u16(field + 2), prompt, sizeof prompt);
      for (char *p = prompt; *p; p++)
        if (*p == '/' || *p == '|')
          *p = ' ';
      const char *effect = g.op == 0x19   ? "Gray"
                           : g.op == 0x1e ? "Disable"
                                          : "Hide";
      char reason[128];
      snprintf(reason, sizeof reason, "  /  %s %s Q%04X %s%s", effect,
               g.truth < 0 ? "?"
               : g.truth   ? "yes"
                           : "no",
               g.ref,
               *prompt        ? prompt
               : !field       ? "missing"
               : field == end ? "ambiguous"
                              : "unnamed",
               g.predicate);
      if (strlen(reason) + strlen(reasons) < sizeof reasons)
        strcat(reasons, reason);
    }
    if (g.ref)
      snprintf(deps + strlen(deps), sizeof deps - strlen(deps), " Q%04X%s",
               g.ref,
               g.truth < 0 ? "?"
               : g.truth   ? "=T"
                           : "=F");
  }
  snprintf(out, cap, "  /  %s %s %s  /  %s-F%04X%s%s",
           hide        ? "hidden"
           : uncertain ? "unknown"
                       : "candidate",
           locked         ? "locked"
           : gray_unknown ? "lock?"
                          : "unlocked",
           q[12] & 4 ? "callback" : "plain", guid, form, deps, reasons);
}
