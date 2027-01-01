// SPDX-License-Identifier: GPL-2.0-or-later
// Disposable fixture tree only. No real EFI variables or device access.
#define _GNU_SOURCE
#define FW_SYS "."
#include "firmware.h"
#include "fw-plan.h"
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
  put("class/hwmon/hwmon0/fan10_input", "800", 3);
  put("class/hwmon/hwmon0/fan2_input", "600", 3);
  fw_sensors();
  assert(sensor_count == 3 && sensors_fw[0].channel == 2 &&
         sensors_fw[1].channel == 10 && !sensors_fw[2].fan);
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
  char msg[200], check[128];
  assert(fw_stage(options_fw, 0) && fw_stage(options_fw, 0) && planned == 1);
  assert(!system("cp -r class/firmware-attributes/mock/attributes/Panel "
                 "class/firmware-attributes/mock/attributes/Test"));
  FwOption second = *options_fw;
  strcpy(second.key, "Test");
  assert(fw_option_read(&second, 0) && fw_stage(&second, 0) && planned == 2);
  const char *other =
      "class/firmware-attributes/mock/attributes/Test/current_value";
  put(other, "new", 3);
  assert(!fw_apply_plan(msg, sizeof msg) && planned == 2);
  assert(fw_prop(options_fw, "current_value", check, sizeof check) &&
         !strcmp(check, "max"));
  put(other, "max", 3);
  put(lock, "1", 1);
  assert(!fw_apply_plan(msg, sizeof msg));
  put(lock, "0", 1);
  assert(fw_apply_plan(msg, sizeof msg) && !planned);
  assert(fw_prop(&second, "current_value", check, sizeof check) &&
         !strcmp(check, "low"));
  FIELD("dell_modifier", "dependent setting");
  fw_options();
  assert(option_count == 2 &&
         (!options_fw[0].editable || !options_fw[1].editable));
  assert(profile_label("AMD EXPO") && profile_label("Intel XMP") &&
         !profile_label("Export keys"));
  assert(!fan_slot("CPU Fan1 level 1 Fan Speed (V)") &&
         !fan_slot("Pump Point 1 PWM"));
  for (int k = 1; k <= 8; k++) {
    char path[256], buf[128];
    snprintf(path, sizeof path, "class/firmware-attributes/mock/attributes/p%d",
             k);
    assert(!mkdir(path, 0700));
    char *end = path + strlen(path);
    strcpy(end, "/type");
    put(path, "enumeration", 11);
    strcpy(end, "/display_name");
    snprintf(buf, sizeof buf, "CPU Fan Point %d %s", (k + 1) / 2,
             k % 2 ? "Temperature" : "PWM");
    put(path, buf, strlen(buf));
    strcpy(end, "/current_value");
    const char *val = (const char *[]){"0 C",  "20%", "20 C", "20%",
                                       "65 C", "75%", "70 C", "100%"}[k - 1];
    put(path, val, strlen(val));
    strcpy(end, "/possible_values");
    snprintf(buf, sizeof buf, "%s;%s", val, k % 2 ? "19 C" : "25%");
    put(path, buf, strlen(buf));
  }
  fw_options();
  for (int i = 0; i < option_count; i++)
    if (fan_slot(options_fw[i].name) == 4)
      assert(fw_stage(options_fw + i, 1));
  assert(planned == 1 && fw_apply_plan(msg, sizeof msg));
  fw_options();
  for (int i = 0; i < option_count; i++)
    if (fan_slot(options_fw[i].name) == 4) {
      assert(!strcmp(options_fw[i].value, "25%"));
      assert(fw_stage(options_fw + i, 0));
    }
  assert(planned == 1 && !fw_apply_plan(msg, sizeof msg));
  assert(!system("rm -r firmware class"));
  assert(!chdir("/") && !rmdir(tmp));
  puts("Firmware checks passed");
}
