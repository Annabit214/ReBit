// SPDX-License-Identifier: GPL-2.0-or-later
// In-memory checks only. Never open a drive.
#define _GNU_SOURCE
#include "disk.h"
#include <assert.h>
#define M (1024ULL * 1024)
int main(void) {
  static Layout l = {
      .table = "gpt",
      .sector = 512,
      .size = 1024 * M,
      .count = 3,
      .parts = {
          {.number = 1, .fs = "ext4", .start = M, .size = 100 * M},
          {.start = 101 * M, .size = 499 * M},
          {.number = 2, .fs = "ntfs", .start = 600 * M, .size = 100 * M}}};
  assert(!enqueue(&l, 0, DM_MOVE, "90", 1));
  assert(!enqueue(&l, 0, DM_MOVE, "501", 1));
  assert(!enqueue(&l, 0, DM_RESIZE, "600", 1));
  assert(!enqueue(&l, 0, DM_RESIZE, "-1", 1));
  assert(!enqueue(&l, 0, DM_RESIZE, "18446744073709551616", 0));
  assert(enqueue(&l, 0, DM_RESIZE, "max", 1));
  assert(plan[0].len == 599 * M);
  assert(!enqueue(&l, 1, DM_CREATE, "32", 1));
  queued = 0;
  assert(enqueue(&l, 0, DM_MOVE, "200", 1));
  assert(!enqueue(&l, 2, DM_MOVE, "299", 1));
  assert(enqueue(&l, 2, DM_MOVE, "300", 1));
  queued = 0;
  assert(enqueue(&l, 0, DM_RENAME, "Work", 0));
  assert(enqueue(&l, 0, DM_RESIZE, "90", 0));
  assert(plan[1].len == 90000000 / 512 * 512);
  assert(!enqueue(&l, 0, DM_DELETE, "", 0));
  assert(enqueue(&l, 2, DM_FORMAT, "ntfs", 0));
  queued = 0;
  assert(enqueue(&l, 0, DM_RESIZE, "70", 1));
  assert(enqueue(&l, 0, DM_MOVE, "520", 1));
  assert(plan[1].original_len == 70 * M && plan[1].start == 520 * M);
  queued = 0;
  assert(enqueue(&l, 0, DM_MOVE, "200", 1));
  assert(!enqueue(&l, 0, DM_RESIZE, "401", 1));
  assert(enqueue(&l, 0, DM_RESIZE, "160", 1));
  assert(plan[1].source == 200 * M && plan[1].len == 160 * M);
  queued = 0;
  assert(enqueue(&l, 0, DM_CHECK, "", 0));
  assert(enqueue(&l, 2, DM_REPAIR, "", 0));
  queued = 0;
  strcpy(l.parts[0].fs, "vfat");
  assert(!enqueue(&l, 0, DM_RESIZE, "75", 1));
  strcpy(l.lock, "protected");
  assert(!enqueue(&l, 2, DM_FORMAT, "ntfs", 0));
  puts("Queue checks passed");
}
