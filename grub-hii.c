// SPDX-License-Identifier: GPL-3.0-or-later
// GRUB 2.12 x86_64-efi module. Only the small ABI surface used here is
// declared. GRUB calls use SysV, calls through firmware protocol pointers use
// Microsoft ABI.
#include "preboot.h"
#include <stddef.h>
struct proc_entry {
  struct proc_entry *next, **prev;
  const char *name;
  char *(*contents)(size_t *);
};
extern struct proc_entry *grub_procfs_entries;
extern void grub_list_push(struct proc_entry **, struct proc_entry *);
extern void grub_list_remove(struct proc_entry *);
extern void *grub_efi_locate_protocol(const struct rb_guid *, void *);
extern size_t grub_efi_get_variable(const char *, const struct rb_guid *,
                                    size_t *, void **);
extern void *grub_zalloc(size_t);
extern void grub_free(void *);
extern void *grub_memmove(void *, const void *, size_t);
extern int grub_printf(const char *, ...);
struct hii_database {
  void *reserved[3];
  size_t(__attribute__((ms_abi)) * list)(struct hii_database *, uint8_t, void *,
                                         size_t *, void **);
  size_t(__attribute__((ms_abi)) * export_lists)(struct hii_database *, void *,
                                                 size_t *, void *);
};
static const struct rb_guid hii_guid = {
    0xef9fc172,
    0xa1b2,
    0x4693,
    {0xb3, 0x27, 0x6d, 0x32, 0xfc, 0x41, 0x60, 0x42}};
#define TOO_SMALL ((1UL << 63) | 5UL)
#include "grub-route.h"
#include "grub-forms.h"
#include "grub-guide.h"
static char *snapshot(size_t *length) {
  struct hii_database *db = grub_efi_locate_protocol(&hii_guid, NULL);
  size_t need = 0;
  unsigned status = RB_NO_PROTOCOL;
  if (db && db->export_lists) {
    status = RB_EXPORT_FAILED;
    if (db->export_lists(db, NULL, &need, NULL) == TOO_SMALL && need > 0)
      status = need > RB_MAX_HII ? RB_TOO_LARGE : RB_OK;
  }
  // Leave room for lists installed by export callbacks between calls.
  size_t cap = status ? 0 : need + 65536;
  if (cap > RB_MAX_HII)
    cap = RB_MAX_HII;
  struct rb_header *h = grub_zalloc(sizeof *h + cap + RB_MAX_STORE * RB_KEYS);
  if (!h)
    return NULL;
  h->magic = RB_MAGIC;
  char *out = (char *)(h + 1);
  if (!status) {
    size_t n = need;
    size_t rc = db->export_lists(db, NULL, &n, out);
    if (rc == TOO_SMALL && n > need && n <= cap)
      rc = db->export_lists(db, NULL, &n, out);
    if (rc || !n || n > cap)
      status = RB_EXPORT_FAILED;
    else {
      h->hii = n;
      out += n;
    }
  }
  h->status = status;
  struct route routes[RB_STORES] = {0};
  discover((const uint8_t *)(h + 1), h->hii);
  read_routes(routes, (const uint8_t *)(h + 1), h->hii);
  struct routing *router = grub_efi_locate_protocol(&routing_guid, NULL);
  unsigned count = 0;
  for (unsigned i = 0; i < RB_KEYS; i++) {
    if (!rb_keys[i].name)
      continue;
    if (i < RB_STORES && extract(router, routes + i, i, out)) {
      h->length[i] = routes[i].size;
      h->routed |= 1u << i;
      out += routes[i].size;
      count++;
      continue;
    }
    void *v = NULL;
    size_t n = 0;
    if (!grub_efi_get_variable(rb_keys[i].name, &rb_keys[i].guid, &n, &v) &&
        v) {
      if (n && n <= RB_MAX_STORE) {
        grub_memmove(out, v, n);
        h->length[i] = n;
        out += n;
        count++;
      }
      grub_free(v);
    }
  }
  *length = out - (char *)h;
  grub_printf("ReBit UEFI: %u HII bytes, %u buffers, routed %x, status %u\n",
              h->hii, count, h->routed, status);
  return (char *)h;
}
static struct proc_entry entry = {NULL, NULL, "rebit-hii", snapshot};
void grub_mod_init(void *mod) {
  (void)mod;
  guide_command = grub_register_command_prio("rebit_guide", show_guide, "",
                                             "Show a reviewed plan", 0);
  forms_command = grub_register_command_prio("rebit_forms", open_form, "PAGE",
                                             "Open a published UEFI form", 0);
  grub_list_push(&grub_procfs_entries, &entry);
}
void grub_mod_fini(void) {
  if (guide_command)
    grub_unregister_command(guide_command);
  if (forms_command)
    grub_unregister_command(forms_command);
  grub_list_remove(&entry);
}
#define TAG(id, section_name, value)                                           \
  static const char id[] __attribute__((used, section(section_name))) = value
TAG(license, ".module_license", "LICENSE=GPLv3+");
TAG(module, ".modname", "rebithii");
TAG(dep, ".moddeps", "procfs");
