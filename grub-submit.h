// SPDX-License-Identifier: GPL-3.0-or-later
static char *snapshot(size_t *length);
// A queue entry alone never authorizes a write. Match the fresh HII layout,
// present the actual change, and require an explicit key at this console.
static int commit_block(struct routing *router, const struct route *r,
                        unsigned i, const struct binding *m,
                        const struct guide *g) {
  uint8_t next[8], check[8];
  if (!router || !router->route || r->seen != 1 ||
      r->size != (m->kind == 1 ? 1u : 8u) || r->bytes != m->pathlen ||
      grub_memcmp(r->path, m->path, r->bytes) || !prepare_block(m, g, next) ||
      !extract(router, r, i, (char *)check) ||
      grub_memcmp(check, m->before, r->size))
    return 0;
  uint16_t request[800], *p = literal(route_header(request, r, i), "&VALUE=");
  for (unsigned j = r->size; j; j--)
    p = encode(p, next[j - 1], 2);
  *p = 0;
  uint16_t *progress = NULL;
  if (router->route(router, request, &progress) || progress != p ||
      !extract(router, r, i, (char *)check) ||
      grub_memcmp(check, next, r->size))
    return -1;
  return 1;
}
static int try_submission(const struct submission *sub) {
  size_t n = 0;
  struct rb_header *h = (struct rb_header *)snapshot(&n);
  if (!h)
    return 0;
  struct binding m = {0};
  const struct guide *g = &sub->goal;
  unsigned i = find_binding(h, g->fan ? 2 : 1, &m);
  int rc = 0;
  uint8_t buf[8];
  if (i && !grub_memcmp(&m, &sub->expected, sizeof m) &&
      prepare_block(&m, g, buf)) {
    struct route routes[RB_STORES] = {0};
    read_routes(routes, (uint8_t *)(h + 1), h->hii);
    struct routing *router = grub_efi_locate_protocol(&routing_guid, NULL);
    grub_printf("\nReBit / Firmware change / %s / form %x\n", rb_keys[i].name,
                (unsigned)m.form);
    if (g->fan) {
      for (unsigned j = 0; j < 4; j++)
        grub_printf("CPU PWM P%u: %u C %u%% -> %u C %u%%\n", j + 1,
                    (unsigned)m.before[m.offset[2 * j]],
                    (unsigned)m.before[m.offset[2 * j + 1]],
                    (unsigned)g->temp[j], (unsigned)g->speed[j]);
    } else {
      const char *profiles[] = {"Disabled", "Profile 1", "Profile 2"};
      unsigned a = m.before[0] == m.codes[0]   ? 0
                   : m.before[0] == m.codes[1] ? 1
                                               : 2;
      grub_printf("Memory: %s -> %s. This can prevent startup.\n", profiles[a],
                  profiles[g->profile - 1]);
    }
    grub_printf("Permanent firmware change. No rollback. Press uppercase Y to "
                "apply, any other key cancels.\n");
    if (grub_getkey() == 'Y')
      rc = commit_block(router, routes + i, i, &m, g);
  }
  grub_free(h);
  return rc;
}
static void review_submission(const struct submission *sub) {
  int rc = try_submission(sub);
  grub_printf(rc == 1
                  ? "Firmware readback matched. Restart and verify in setup.\n"
              : rc < 0 ? "Write or verification failed. State uncertain. Check "
                         "setup before retrying.\n"
                       : "Canceled or live layout, baseline or rules differ. "
                         "No settings written.\n");
  grub_printf("Press a key to continue.\n");
  grub_getkey();
}
