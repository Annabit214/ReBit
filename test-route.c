// SPDX-License-Identifier: GPL-3.0-or-later
// Run the real GRUB module against a disposable firmware protocol double.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "grub-hii.c"
static unsigned writes, reads, refuse, ignore, allowed, cleared;
static uint8_t data[8], hii[4096];
static size_t width, length;
static struct submission pending;
int grub_memcmp(const void *a, const void *b, size_t n) {
  return memcmp(a, b, n);
}
void *grub_memmove(void *a, const void *b, size_t n) {
  return memmove(a, b, n);
}
void *grub_zalloc(size_t n) { return calloc(1, n); }
void grub_free(void *p) { free(p); }
int grub_getkey(void) { return allowed ? 'Y' : 'n'; }
int grub_printf(const char *s, ...) {
  (void)s;
  return 0;
}
static size_t EFI_CALL release(void *p) {
  free(p);
  return 0;
}
static struct boot_services boot = {.free_pool = release};
static struct system_table table = {.boot = &boot};
struct system_table *grub_efi_system_table = &table;
static size_t EFI_CALL export_lists(struct hii_database *db, void *handle,
                                    size_t *n, void *out) {
  (void)db;
  (void)handle;
  if (!out || *n < length) {
    *n = length;
    return TOO_SMALL;
  }
  *n = length;
  memcpy(out, hii, length);
  return 0;
}
static size_t EFI_CALL get(struct routing *r, uint16_t *req,
                           uint16_t **progress, uint16_t **out) {
  (void)r;
  reads++;
  size_t n = 0;
  while (req[n])
    n++;
  *out = calloc(800, 2);
  memcpy(*out, req, n * 2);
  uint16_t *p = literal(*out + n, "&VALUE=");
  for (unsigned i = width; i; i--)
    p = encode(p, data[i - 1], 2);
  *progress = req + n;
  return 0;
}
static size_t EFI_CALL put(struct routing *r, uint16_t *req,
                           uint16_t **progress) {
  (void)r;
  writes++;
  assert(cleared && allowed);
  if (refuse)
    return 1;
  size_t n = 0;
  while (req[n])
    n++;
  *progress = req + n;
  if (!ignore)
    for (unsigned j = 0; j < width; j++) {
      unsigned k = n - 2 * (j + 1);
      data[j] = 16 * nibble(req[k]) + nibble(req[k + 1]);
    }
  return 0;
}
static struct routing router = {get, NULL, put};
static struct hii_database db = {.export_lists = export_lists};
void *grub_efi_locate_protocol(const struct rb_guid *g, void *reg) {
  (void)reg;
  return g == &hii_guid       ? (void *)&db
         : g == &routing_guid ? (void *)&router
                              : NULL;
}
size_t grub_efi_get_variable(const char *name, const struct rb_guid *g,
                             size_t *n, void **v) {
  (void)g;
  if (strcmp(name, GUIDE_NAME) || cleared)
    return 1;
  *n = sizeof pending;
  *v = malloc(*n);
  memcpy(*v, &pending, *n);
  return 0;
}
int grub_efi_set_variable(const char *name, const struct rb_guid *g, void *p,
                          size_t n) {
  (void)g;
  assert(!strcmp(name, GUIDE_NAME) && !p && !n);
  cleared = 1;
  return 0;
}
int main(int argc, char **argv) {
  assert(argc == 3);
  FILE *f = fopen(argv[1], "rb");
  assert(f);
  length = fread(hii, 1, sizeof hii, f);
  fclose(f);
  f = fopen(argv[2], "rb");
  assert(f);
  assert(fread(&pending, 1, sizeof pending, f) == sizeof pending);
  fclose(f);
  width = pending.goal.fan ? 8 : 1;
  memcpy(data, pending.expected.before, width);
  unsigned char desired[8];
  assert(prepare_block(&pending.expected, &pending.goal, desired));
  show_guide(NULL, 0, NULL);
  assert(cleared && !writes);
  allowed = 1;
  show_guide(NULL, 0, NULL);
  assert(!writes);
  data[0] ^= 1;
  assert(try_submission(&pending) == 0 && !writes);
  data[0] ^= 1;
  pending.expected.form++;
  assert(!try_submission(&pending) && !writes);
  pending.expected.form--;
  refuse = 1;
  assert(try_submission(&pending) == -1 && writes == 1);
  refuse = 0;
  ignore = 1;
  assert(try_submission(&pending) == -1 && writes == 2);
  ignore = 0;
  cleared = 0;
  show_guide(NULL, 0, NULL);
  assert(cleared && writes == 3 && !memcmp(data, desired, width));
  show_guide(NULL, 0, NULL);
  assert(writes == 3);
  puts("Queue consumption, cancellation, stale plan, refusal, readback and "
       "submission passed");
}
