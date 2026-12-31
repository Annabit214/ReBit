// SPDX-License-Identifier: GPL-2.0-or-later
// Disposable fixture tree only. No real EFI variables or device access.
#define _GNU_SOURCE
#define FW_SYS "."
#include "firmware.h"
#include <assert.h>
static void put(const char *path, const void *data, size_t length) {
  FILE *f = fopen(path, "wb");
  assert(f);
  assert(fwrite(data, 1, length, f) == length);
  assert(!fclose(f));
}
#define FIELD(key, val)                                                        \
  put("class/firmware-attributes/mock/attributes/Panel/" key, val, strlen(val))
int main(void) {
  char tmp[] = "/tmp/rebit-firmware-XXXXXX";
  assert(mkdtemp(tmp) && !chdir(tmp));
  assert(!system("mkdir -p class/hwmon/hwmon0 firmware/efi/efivars "
                 "class/firmware-attributes/mock/attributes/Panel "
                 "class/firmware-attributes/mock/authentication/Admin"));
  assert(fw_setup_state() == -1 && !fw_setup(1));
  uint32_t supported[] = {6, 1, 0}, os[] = {7, 4, 0};
  put(EFI_ROOT "OsIndicationsSupported" EFI_GUID, supported, sizeof supported);
  assert(fw_setup_state() == 0 && fw_setup(1) && !fw_setup(1) && fw_setup(0));
  put(EFI_ROOT "OsIndications" EFI_GUID, os, sizeof os);
  assert(fw_setup(1));
  uint64_t bits;
  assert(efi_value("OsIndications", &bits, 8) == 8 && bits == 5);
  assert(fw_setup(0) && efi_value("OsIndications", &bits, 8) == 8 && bits == 4);
  put(EFI_ROOT "OsIndications" EFI_GUID, os, 7);
  assert(fw_setup_state() == -1 && !fw_setup(1));
  put("class/hwmon/hwmon0/name", "gigabyte_wmi", 12);
  put("class/hwmon/hwmon0/temp1_input", "41600", 5);
  fw_sensors();
  assert(sensor_count == 1 && strstr(sensors_fw[0].label, "Gigabyte board") &&
         !strcmp(sensors_fw[0].value, "41.6 C"));
  FIELD("type", "enumeration");
  FIELD("current_value", "low");
  FIELD("possible_values", "low;max");
  const char *lock =
      "class/firmware-attributes/mock/authentication/Admin/is_enabled";
  put(lock, "1", 1);
  fw_options();
  assert(option_count == 1 && !options_fw[0].editable);
  put(lock, "0", 1);
  fw_options();
  assert(options_fw[0].editable);
  FIELD("possible_values", "low;new");
  assert(!fw_set(options_fw, 1));
  FIELD("possible_values", "low;max");
  assert(!fw_set(options_fw, 2) && fw_set(options_fw, 1));
  assert(!fw_set(options_fw, 1));
  fw_options();
  assert(!strcmp(options_fw->value, "max"));
  FIELD("dell_modifier", "dependent setting");
  fw_options();
  assert(!options_fw[0].editable);
  assert(!system("rm -r firmware class"));
  assert(!chdir("/") && !rmdir(tmp));
  puts("Firmware checks passed");
}
