// SPDX-License-Identifier: GPL-2.0-or-later
// Use the original row numbers throughout review. Resolve by geometry on apply.
typedef struct {
  int row, op, binary;
  Bytes start, len;
  char arg[80], summary[256];
} Pending;
static Pending plan[5];
static int queued;
static int enqueue(Layout *l, int row, int op, const char *arg, int binary) {
  if (queued == 5)
    return dm_fail("Queue full. Apply or undo first.");
  if (strlen(arg) >= 80)
    return dm_fail("Value too long.");
  if (!dm_valid(l, row, op, arg, binary))
    return 0;
  Pending p = {.row = row, .op = op, .binary = binary};
  if (!dm_geometry(l, row, op, arg, binary, &p.start, &p.len))
    return 0;
  Slice *s = &l->parts[row];
  for (int i = 0; i < queued; i++) {
    Pending *q = plan + i;
    if (q->row == row) {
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
        if (candidate->number == s->number && candidate->start == s->start &&
            candidate->size == s->size && !strcmp(s->uuid, candidate->uuid) &&
            !strcmp(s->fs, candidate->fs))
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
