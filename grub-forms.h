// SPDX-License-Identifier: GPL-3.0-or-later
// Explicit menu command only. The vendor browser owns input, callbacks and
// save.
struct browser2 {
  size_t(EFI_CALL *send)(struct browser2 *, void **, size_t, struct rb_guid *,
                         uint16_t, void *, size_t *);
};
static const struct rb_guid browser_guid = {
    0xb9d4c360,
    0xbcfb,
    0x4f9b,
    {0x92, 0x98, 0x53, 0xc1, 0x36, 0x98, 0x22, 0x58}};
#include "form-match.h"
static void *locate_form(struct hii_database *db, const struct rb_guid *guid,
                         unsigned form, unsigned question, unsigned opcode) {
  void *handles[256], *chosen = NULL;
  size_t bytes = sizeof handles, budget = RB_MAX_HII;
  if (!db || !db->list || !db->export_lists ||
      db->list(db, 2, NULL, &bytes, handles) || bytes > sizeof handles ||
      bytes % sizeof(void *))
    return NULL;
  for (size_t i = 0; i < bytes / sizeof(void *); i++) {
    size_t n = 0;
    if (!handles[i] ||
        db->export_lists(db, handles[i], &n, NULL) != TOO_SMALL || !n ||
        n > budget)
      return NULL;
    budget -= n;
    uint8_t *buf = grub_zalloc(n);
    if (!buf)
      return NULL;
    size_t len = n;
    int ok = !db->export_lists(db, handles[i], &len, buf) && len == n;
    int found = ok && matching_form(buf, len, guid, form, question, opcode);
    grub_free(buf);
    if (!ok || (found && chosen))
      return NULL;
    if (found)
      chosen = handles[i];
  }
  return chosen;
}
extern int grub_getkey(void);
typedef int (*rb_command)(void *, int, char **);
extern void *grub_register_command_prio(const char *, rb_command, const char *,
                                        const char *, int);
extern void grub_unregister_command(void *);
static void *forms_command;
static int display_form(struct rb_guid guid, unsigned form, unsigned question,
                        unsigned opcode) {
  struct browser2 *browser = grub_efi_locate_protocol(&browser_guid, NULL);
  void *handle = locate_form(grub_efi_locate_protocol(&hii_guid, NULL), &guid,
                             form, question, opcode);
  if (!handle || !browser || !browser->send)
    grub_printf("No unique published page or firmware browser. Use normal BIOS "
                "setup.\n");
  else {
    grub_printf("Experimental firmware page. Save only in the board "
                "browser.\nPress Enter to open, any other key to cancel.\n");
    int key = grub_getkey();
    if (key != 13 && key != 10)
      return 0;
    size_t action = 0;
    size_t rc = browser->send(browser, &handle, 1, &guid, form, NULL, &action);
    grub_printf(
        "\nBrowser status %lx, action %lu. Verify changes after reboot.\n",
        (unsigned long)rc, (unsigned long)action);
    if (action == 1)
      grub_printf(
          "Firmware requests a restart. Reboot before starting Linux.\n");
  }
  grub_printf("Press a key to return.\n");
  grub_getkey();
  return 0;
}
static int open_form(void *cmd, int argc, char **argv) {
  (void)cmd;
  if (argc != 1)
    return 0;
  unsigned form = *argv[0] == 'x' ? 0x2713 : *argv[0] == 'f' ? 0x28be : 1;
  struct rb_guid guid = form == 1 ? rb_keys[5].guid : msi_setup;
  return display_form(guid, form, 0, 0);
}
