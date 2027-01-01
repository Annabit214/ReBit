// SPDX-License-Identifier: GPL-2.0-or-later
#include <string.h>
// Prefer the individual prompt to generic menus such as "Accept". Each
// pattern is a case-insensitive stem.
static const struct {
  const char *name;
  const char *pattern[34];
} topics[] = {
    {"Diagnostics", {"Diagnostics"}},
    {"Cooling & temperatures",
     {"fan", "pump", "thermal", "temperature", "cooling", "hw monitor",
      "hardware monitor", "pwm"}},
    {"Memory profiles & timings", {"xmp",          "expo profile",
                                   "d.o.c.p",      "memory try",
                                   "dram",         "dimm",
                                   "ddr",          "memory timing",
                                   "memory speed", "cad bus",
                                   "trfc",         "trcd",
                                   "cas latency",  "procodt",
                                   "tcl ",         "rtt_",
                                   "dqs",          "timing configuration",
                                   "memory clock", "memory profile",
                                   "docp",         "aemp",
                                   "gear down",    "command rate",
                                   "trp ",         "tras ",
                                   "tfaw",         "twr ",
                                   "twtr",         "trrd",
                                   "tcwl",         "trtp"}},
    {"Memory & fabric",
     {"memory", "ecc", "uma ", "infinity fabric", "fclk", "uclk", "umc ",
      "interleav", "bankgroup", "df common", "data fabric", "numa", "gear mode",
      "memclk", "sodimm", "memory training"}},
    {"Security & access",
     {"secure boot", "secureboot", "password", "tpm", "trusted", "security",
      "encryption", "vendor keys", "key management", "setupmode", "signature",
      "measured boot", "secure erase", "psp ", "sev-"}},
    {"Boot & recovery",
     {"boot", "csm", "uefi shell", "legacy support", "startup", "save & exit",
      "recovery", "fastboot", "os type", "bcd", "restore default", "timeout",
      "b b s", "bbs"}},
    {"Storage & RAID",
     {"sata", "raid", "nvme", "drive", "disk", "ahci", "storage", "array",
      "smart test", "hot plug", "m.2", "hdd", "ssd"}},
    {"Graphics & display",
     {"graphics", "graphic", "display", "gop ", "video", "gpu", "vga", "hdmi",
      "gfx", "igpu", "frame buffer", "lcd", "monitor"}},
    {"USB & input",
     {"usb", "keyboard", "mouse", "xhci", "ehci", "ps/2", "usbsupport"}},
    {"Network & remote access",
     {"network", "lan ", " lan", "ethernet", "ipv4", "ipv6", "pxe", "wifi",
      "wi-fi", "http", "iscsi", "mac address", "ip4", "ip6", "tcp", " dhcp"}},
    {"Power & voltages",
     {"voltage", "vdd", "power", "watt", "acpi", "wake", "sleep", "suspend",
      "c-state", "erp ", "supply", "current limit", "loadline", "vrm",
      "cool'n'quiet"}},
    {"Processor & overclocking",
     {"cpu",     "core",      "smt",      "svm",       "virtualiz", "p-state",
      "pstate",  "processor", "boost",    "overclock", "ratio",     "clock",
      "mhz",     "frequency", "prefetch", "cache",     "cpb",       "pbo",
      "thread",  "zen ",      "fpu",      "apic",      "ccx",       "cbs",
      "oc mode", "amd pbs",   "turbo"}},
    {"PCIe & expansion",
     {"pci", "iommu", "nbio", "bifurcation", "aspm", "slot", "link speed",
      "mmio", "above 4g", "resize bar", "lane", "sr-iov"}},
    {"Onboard devices",
     {"audio", "serial", "uart", "onboard", "peripheral", "controller", "ports",
      "smbus", "i2c", "gpio", "super io", "azalia", "bluetooth", "device",
      "integrated", "led ", "chipset"}},
    {"System information",
     {"this pc", "smbios", "version", "date", "language", "system time",
      "board", "firmware", "platformlang", "manufacturer"}},
    {"Menu links", {NULL}},
    {"Actions & workflows", {NULL}},
    {"Vendor extensions", {NULL}},
    {"Unnamed numbers", {NULL}},
    {"Unnamed switches & choices", {NULL}},
    {"Firmware metadata", {"UEFI metadata"}},
    {"Unnamed fields & opcodes", {"String #", "IFR opcode"}},
    {"Other settings", {NULL}}};
enum { TOPICS = sizeof topics / sizeof topics[0], CATEGORY = 36864 };
static int topic_for(const char *name, const char *menu) {
  if (!strcmp(menu, "Diagnostics"))
    return 0;
  if (!strcmp(menu, "UEFI metadata"))
    return TOPICS - 3;
  if (!strncmp(name, "String #", 8) || !strncmp(name, "IFR opcode", 10))
    return TOPICS - 2;
  // Short timing names need word boundaries (e.g. Trc versus Trace).
  static const char *timings[] = {
      "tcl",     "trp",     "tras",     "trc",     "trcpage",  "twr",
      "tcke",    "trdrdsc", "trdrdsd",  "trdrddd", "trdrdscl", "twrwrsc",
      "twrwrsd", "twrwrdd", "twrwrscl", "trdwr",   "twrrd"};
  for (unsigned i = 0; i < sizeof timings / sizeof *timings; i++) {
    size_t len = strlen(timings[i]);
    if (!strncasecmp(name, timings[i], len) && (!name[len] || name[len] == ' '))
      return 2;
  }
  if (strcasestr(name, "DFE Read Training") ||
      strcasestr(name, "FFE Write Training") ||
      strcasestr(name, "PMU Pattern Bits"))
    return 2;
  if (!strcasecmp(name, "PPT") || strcasestr(name, "EDC throttling") ||
      strcasestr(name, "PwrGood") || strcasestr(name, "D3 Cold"))
    return 10;
  if (strcasestr(name, "eMMC"))
    return 6;
  if (strcasestr(name, "VendorKeys") || strcasestr(name, "Certificate Hash"))
    return 4;
  if (!strcasecmp(name, "BIOS Mode") ||
      !strcasecmp(name, "Enter setup at restart"))
    return 5;
  if (strcasestr(menu, "ram disk") || strcasestr(name, "ram disk") ||
      strcasestr(name, "disk memory"))
    return 6; // Storage & RAID
  if (!strcasecmp(name, "EXPO") || !strncasecmp(name, "EXPO ", 5))
    return 2;
  for (int pass = 0; pass < 2; pass++) {
    const char *s = pass ? menu : name;
    for (int j = 1; j < TOPICS - 3; j++)
      for (int k = 0; topics[j].pattern[k]; k++)
        if (strcasestr(s, topics[j].pattern[k]))
          return j;
  }
  return TOPICS - 1;
}

static inline int memory_topic(int topic) { return topic == 2 || topic == 3; }
static const char *record_id(const char *p) {
  for (; *p; p++)
    if (*p == 'Q' && strspn(p + 1, "0123456789ABCDEF") == 4 &&
        !strncmp(p + 5, "  /  ", 5))
      return p;
  return NULL;
}
static const char *record_type(const char *name, const char *menu,
                               const char *info) {
  if (!strcmp(menu, "UEFI metadata"))
    return "Variable";
  if (!strncmp(name, "IFR opcode", 10))
    return "Opcode";
  if (!strncmp(info, "Preboot text / ", 15))
    return "Display text";
  const char *q = record_id(info);
  if (q) {
    static const char *types[] = {
        "Number", "Choice", "Checkbox", "Action",       "Password",
        "Text",   "Date",   "Time",     "Ordered list", "Menu link"};
    for (unsigned i = 0; i < sizeof types / sizeof *types; i++) {
      size_t n = strlen(types[i]);
      if (!strncmp(q + 10, types[i], n) && !strncmp(q + 10 + n, "  /  ", 5))
        return types[i];
    }
  }
  return "Record";
}
static int record_topic(const char *name, const char *menu, const char *info) {
  const char *type = record_type(name, menu, info);
  if (!strcmp(type, "Menu link"))
    return TOPICS - 8;
  if (!strcmp(type, "Action"))
    return TOPICS - 7;
  if (!strncmp(name, "IFR opcode 0x5F", 15))
    return TOPICS - 6;
  if (!strncmp(name, "String #", 8)) {
    if (!strcmp(type, "Number"))
      return TOPICS - 5;
    if (!strcmp(type, "Choice") || !strcmp(type, "Checkbox"))
      return TOPICS - 4;
  }
  return topic_for(name, menu);
}
