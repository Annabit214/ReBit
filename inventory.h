// SPDX-License-Identifier: GPL-2.0-or-later
// Stream the same rows as the desktop. Never print values, help, or raw bytes.
#include "topics.h"
static const char *inventory_mode;
static unsigned inventory_counts[TOPICS], inventory_total, inventory_known;
static int inventory_valid(void) {
  return !strcmp(inventory_mode, "summary") ||
         !strcmp(inventory_mode, "other") ||
         !strcmp(inventory_mode, "stored") ||
         !strcmp(inventory_mode, "preboot") ||
         !strcmp(inventory_mode, "missing") || !strcmp(inventory_mode, "all");
}
static void inventory_text(const char *s) {
  for (; *s; s++)
    putchar((unsigned char)*s < 32 || *s == 127 ? ' ' : *s);
}
static void inventory_row(char kind, const char *value, const char *name,
                          const char *menu, const char *info) {
  const char *tab = kind == 'U' || kind == 'T' ? "other"
                    : kind == 'P'              ? "preboot"
                                               : "stored";
  int topic = record_topic(name, menu, info);
  int summary = !strcmp(inventory_mode, "summary");
  if (!strcmp(inventory_mode, "missing")) {
    if (value && topic != TOPICS - 1 && strcmp(tab, "other"))
      return;
  } else if (!summary && strcmp(inventory_mode, "all") &&
             strcmp(tab, inventory_mode))
    return;
  inventory_counts[topic]++;
  inventory_known += value != NULL;
  if (!inventory_total++ && !summary)
    puts("Tab\tOrigin\tTopic\tType\tStatus\tID\tMenu\tLabel");
  if (summary)
    return;
  const char *type = record_type(name, menu, info);
  const char *q = record_id(info);
  const char *state = value                       ? "read"
                      : !strcmp(type, "Variable") ? "metadata"
                      : !strcmp(type, "Menu link") || !strcmp(type, "Action") ||
                              !strcmp(type, "Display text")
                          ? "interface"
                      : !strncmp(name, "String #", 8)         ? "no label"
                      : !strcmp(type, "Opcode")               ? "undecoded"
                      : strstr(info, "Offline definition")    ? "offline"
                      : strstr(info, "No supported mapping")  ? "unmapped"
                      : strstr(info, "Store unavailable")     ? "no store"
                      : strstr(info, "Requires UEFI runtime") ? "needs UEFI"
                                                              : "unknown";
  const char *origin =
      kind == 'U' || kind == 'P'
          ? (strstr(info, "MSI reference map") ? "reference" : "preboot")
      : kind == 'L' || !strcmp(type, "Variable") ||
              !strcmp(menu, "Live / read only") ||
              !strcmp(menu, "Attribute name only")
          ? "system"
          : "image";
  printf("%s\t%s\t%s\t%s\t%s\t%.5s\t", tab, origin, topics[topic].name, type,
         state, q ? q : "-");
  inventory_text(menu);
  putchar('\t');
  inventory_text(name);
  putchar('\n');
}
static void inventory_end(int limited) {
  printf("\n%u records / %u with readings / %u without%s\n", inventory_total,
         inventory_known, inventory_total - inventory_known,
         limited ? " / PARTIAL" : "");
  for (int i = 0; i < TOPICS; i++)
    if (inventory_counts[i])
      printf("%5u  %s\n", inventory_counts[i], topics[i].name);
}
