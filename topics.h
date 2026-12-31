// SPDX-License-Identifier: GPL-2.0-or-later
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
    {"Memory profiles & timings",
     {"xmp", "expo", "d.o.c.p", "memory try", "dram", "dimm", "ddr",
      "memory timing", "memory speed", "cad bus", "trfc", "trcd", "cas latency",
      "procodt", "tcl ", "rtt_", "dqs", "timing configuration",
      "memory clock"}},
    {"Memory & fabric",
     {"memory", "ecc", "uma ", "infinity fabric", "fclk", "uclk", "umc ",
      "interleav", "bankgroup", "df common", "data fabric"}},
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
  for (int pass = 0; pass < 2; pass++) {
    const char *s = pass ? menu : name;
    for (int j = 1; j < TOPICS - 3; j++)
      for (int k = 0; topics[j].pattern[k]; k++)
        if (strcasestr(s, topics[j].pattern[k]))
          return j;
  }
  return TOPICS - 1;
}
