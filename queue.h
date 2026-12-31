// SPDX-License-Identifier: GPL-2.0-or-later
// Use the original row numbers throughout review. Resolve by geometry on apply.
typedef struct {
  int row, op, binary;
  Bytes start, len, source, original_len;
  char arg[80], summary[256];
} Pending;
static Pending plan[5];
static int queued;
static int enqueue(Layout *l, int row, int op, const char *arg, int binary) {
  if (queued == 5)
    return dm_fail("Queue full. Apply or undo first.");
  if (strlen(arg) >= 80)
    return dm_fail("Value too long.");
  if (row < 0 || row >= l->count)
    return dm_fail("Invalid row.");
  // Project only the preceding edit to the same row. At apply time both
  // steps must independently match a freshly scanned kernel layout.
  static Layout projected;
  int pair = 0;
  Pending *prev = queued ? plan + queued - 1 : NULL;
  if (prev && prev->row == row &&
      (prev->op == DM_MOVE || prev->op == DM_RESIZE) &&
      (op == DM_MOVE || op == DM_RESIZE) && prev->op != op) {
    projected = *l;
    Slice *slice = projected.parts + row;
    if (op == DM_MOVE) {
      if (prev->len >= slice->size)
        return dm_fail("Shrink before moving, or move before growing.");
      slice->size = prev->len;
    } else {
      // Place the moved partition and its remaining free tail consecutively.
      int gap = -1;
      for (int i = 0; i < l->count; i++) {
        Slice *p = l->parts + i;
        if (!p->number && p->start <= prev->start &&
            prev->start + prev->len <= p->start + p->size)
          gap = i;
      }
      if (gap < 0 || row == 255)
        return dm_fail("No space after move.");
      slice->start = prev->start;
      Bytes end = l->parts[gap].start + l->parts[gap].size;
      projected.parts[row + 1] = (Slice){.start = prev->start + prev->len,
                                         .size = end - prev->start - prev->len};
      projected.count = row + 2;
    }
    pair = 1;
    l = &projected;
  }
  if (!dm_valid(l, row, op, arg, binary))
    return 0;
  Slice *s = l->parts + row;
  Pending p = {.row = row,
               .op = op,
               .binary = binary,
               .source = s->start,
               .original_len = s->size};
  if (!dm_geometry(l, row, op, arg, binary, &p.start, &p.len))
    return 0;
  if (pair && op == DM_RESIZE &&
      (p.len <= s->size || p.len - s->size < 1048576))
    return dm_fail("After moving, grow by at least 1 MiB.");
  for (int i = 0; i < queued; i++) {
    Pending *q = plan + i;
    if (q->row == row) {
      if (pair && q == prev)
        continue;
      if (q->op == DM_RENAME && op != DM_RENAME && op != DM_DELETE)
        continue;
      return dm_fail("Use Rename first, then one other edit per row.");
    }
    if (p.start < q->start + q->len && q->start < p.start + p.len)
      return dm_fail("Destination overlaps a queued change.");
  }
  strcpy(p.arg, arg);
  const char *unit = (op == DM_CREATE || op == DM_RESIZE || op == DM_MOVE) &&
                             strcmp(arg, "max")
                         ? (binary ? " MiB" : " MB")
                         : "";
  snprintf(p.summary, sizeof p.summary, "%d. %s %s %s%s%s", queued + 1,
           dm_verbs[op], s->path, op == DM_MOVE ? "to offset " : "", arg, unit);
  if ((op == DM_MOVE || op == DM_RESIZE) && strchr(arg, 'B')) {
    char val[32];
    dm_size(val, op == DM_MOVE ? p.start : p.len, binary);
    snprintf(p.summary, sizeof p.summary, "%d. %s %s %s%s (%s)", queued + 1,
             dm_verbs[op], s->path, op == DM_MOVE ? "to " : "", val, arg);
  }
  if (op == DM_CREATE)
    snprintf(p.summary, sizeof p.summary, "%d. New %s%s at %llu B", queued + 1,
             arg, unit, p.start);
  plan[queued++] = p;
  return 1;
}
static int apply_plan(Layout *original, int *done) {
  static Layout live;
  *done = 0;
  live = *original;
  for (; *done < queued; (*done)++) {
    Pending *p = plan + *done;
    Slice *s = original->parts + p->row;
    int row = 0;
    for (; row < live.count; row++) {
      Slice *candidate = live.parts + row;
      if (s->number) {
        if (candidate->number == s->number && candidate->start == p->source &&
            candidate->size == p->original_len &&
            !strcmp(s->uuid, candidate->uuid) && !strcmp(s->fs, candidate->fs))
          break;
      } else if (!candidate->number && candidate->start == s->start &&
                 candidate->size == s->size)
        break;
    }
    if (row == live.count)
      return dm_fail("Target changed. Review remaining edits.");
    Bytes start, len;
    if (!dm_geometry(&live, row, p->op, p->arg, p->binary, &start, &len) ||
        start != p->start || len != p->len)
      return dm_fail("Planned range changed. Review layout.");
    if (!dm_apply(&live, row, p->op, p->arg, p->binary))
      return 0;
    if (!dm_scan(&live, original->node) || live.seq != original->seq ||
        *live.lock || (p->op != DM_INIT && strcmp(live.id, original->id)))
      return dm_fail("Write completed. Cannot verify disk. Inspect layout.");
    if (p->op == DM_INIT && strcmp(live.table, "gpt"))
      return dm_fail("Cannot verify new GPT.");
    if (p->op == DM_RENAME || p->op == DM_DELETE) {
      int found = 0;
      for (int i = 0; i < live.count; i++) {
        Slice *t = live.parts + i;
        if (t->number == s->number && t->start == s->start &&
            (p->op == DM_DELETE || !strcmp(t->name, p->arg)))
          found = 1;
      }
      if (found != (p->op == DM_RENAME))
        return dm_fail("Check partition table before continuing.");
    }
    if (p->op == DM_MOVE || p->op == DM_RESIZE || p->op == DM_CREATE) {
      int found = 0;
      for (int i = 0; i < live.count; i++) {
        Slice *t = live.parts + i;
        if (t->number && t->start == p->start && t->size == p->len &&
            (p->op == DM_CREATE ||
             (t->number == s->number && !strcmp(t->uuid, s->uuid))))
          found = 1;
      }
      if (!found)
        return dm_fail("Write completed. Check geometry before continuing.");
    }
  }
  return 1;
}
