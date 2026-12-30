// libvterm hands us complete rows as they leave the primary screen.
// Allocate on demand, with a fixed memory budget even on wide displays.
enum { HISTORY = 1024, HISTORY_BYTES = 4 * 1024 * 1024 };
static struct saved_line {
  VTermScreenCell *cells;
  int count;
} history[HISTORY];
static int first, used, offset;
static size_t bytes;
static void drop_line(int i) {
  bytes -= history[i].count * sizeof(VTermScreenCell);
  free(history[i].cells);
  history[i] = (struct saved_line){0};
  used--;
}
static int clear_lines(void *data) {
  (void)data;
  while (used)
    drop_line((first + used - 1) % HISTORY);
  first = offset = 0;
  return 1;
}
static int save_line(int n, const VTermScreenCell *cells, void *data) {
  (void)data;
  size_t len = n * sizeof(*cells);
  if (len > HISTORY_BYTES)
    return 0;
  while (used == HISTORY || bytes + len > HISTORY_BYTES) {
    drop_line(first);
    first = (first + 1) % HISTORY;
  }
  VTermScreenCell *copy = malloc(len);
  if (!copy) {
    offset = clamp(offset, 0, used);
    return 0;
  }
  memcpy(copy, cells, len);
  history[(first + used) % HISTORY] = (struct saved_line){copy, n};
  bytes += len;
  used++;
  if (offset)
    offset = clamp(offset + 1, 0, used);
  return 1;
}
static int restore_line(int n, VTermScreenCell *cells, void *data) {
  (void)data;
  if (!used)
    return 0;
  int i = (first + used - 1) % HISTORY;
  int count = clamp(history[i].count, 0, n);
  memcpy(cells, history[i].cells, count * sizeof(*cells));
  for (int j = count; j < n; j++) {
    cells[j] = (VTermScreenCell){.width = 1};
    vterm_state_get_default_colors(vterm_obtain_state(term), &cells[j].fg,
                                   &cells[j].bg);
  }
  drop_line(i);
  offset = clamp(offset, 0, used);
  return 1;
}
static const VTermScreenCallbacks callbacks = {.sb_pushline = save_line,
                                               .sb_popline = restore_line,
                                               .sb_clear = clear_lines};
static int read_cell(int y, int x, VTermScreenCell *cell) {
  if (y >= offset)
    return vterm_screen_get_cell(screen, (VTermPos){y - offset, x}, cell);
  struct saved_line *l = &history[(first + used - offset + y) % HISTORY];
  if (x >= l->count)
    return 0;
  *cell = l->cells[x];
  return 1;
}
