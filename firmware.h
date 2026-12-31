// SPDX-License-Identifier: GPL-2.0-or-later
// Shared Linux firmware discovery and validated write paths.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef FW_SYS
#define FW_SYS "/sys"
#endif
#define EFI_ROOT FW_SYS "/firmware/efi/efivars/"
#define EFI_GUID "-8be4df61-93ca-11d2-aa0d-00e098032b8c"
#define FW_CLASS FW_SYS "/class/firmware-attributes"
static int fw_line(const char *path, char *out, size_t len) {
  *out = 0;
  FILE *f = fopen(path, "r");
  if (!f)
    return 0;
  int ok = fgets(out, len, f) != NULL && (strchr(out, '\n') || feof(f));
  fclose(f);
  if (!ok)
    *out = 0;
  out[strcspn(out, "\r\n")] = 0;
  return !!*out;
}
static int efi_file_value(const char *path, void *out, size_t limit) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return errno == ENOENT ? -1 : -2;
  uint32_t attr;
  int n = -2;
  if (fread(&attr, sizeof attr, 1, f) == 1) {
    n = fread(out, 1, limit, f);
    if (fgetc(f) != EOF || ferror(f))
      n = -2;
  }
  fclose(f);
  return n;
}
static int efi_value(const char *key, void *out, size_t limit) {
  char path[192];
  snprintf(path, sizeof path, EFI_ROOT "%s" EFI_GUID, key);
  return efi_file_value(path, out, limit);
}
static int fw_setup_state(void) {
  uint64_t supported = 0, value = 0;
  if (efi_value("OsIndicationsSupported", &supported, 8) != 8 ||
      !(supported & 1))
    return -1;
  int n = efi_value("OsIndications", &value, 8);
  return n == -1 ? 0 : n == 8 ? (int)(value & 1) : -1;
}
static int fw_setup(int enable) {
  if (fw_setup_state() != !enable)
    return 0;
  // UEFI global variable, NV | boot-service | runtime. Preserve all other bits.
  const char path[] = EFI_ROOT "OsIndications" EFI_GUID;
  struct __attribute__((packed)) {
    uint32_t attrs;
    uint64_t bits;
  } data = {7, 0};
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  int missing = fd < 0 && errno == ENOENT;
  if (fd >= 0) {
    unsigned char raw[sizeof data + 1];
    ssize_t n = read(fd, raw, sizeof raw);
    close(fd);
    if (n != sizeof data)
      return 0;
    memcpy(&data, raw, sizeof data);
  } else if (!missing)
    return 0;
  if (data.attrs != 7 || (int)(data.bits & 1) == enable)
    return 0;
  data.bits = (data.bits & ~UINT64_C(1)) | enable;
  fd =
      open(path,
           O_WRONLY | O_NOFOLLOW | O_CLOEXEC | (missing ? O_CREAT | O_EXCL : 0),
           0600);
  if (fd < 0)
    return 0;
  int ok = write(fd, &data, sizeof data) == sizeof data;
  return !close(fd) && ok && fw_setup_state() == enable;
}
typedef struct {
  char provider[96], key[160], name[160], value[128], choices[512];
  int editable;
} FwOption;
static FwOption options_fw[512];
static int option_count, fw_pending, fw_overflow;
static int fw_prop(FwOption *o, const char *key, char *buf, size_t cap) {
  char path[512];
  snprintf(path, sizeof path, FW_CLASS "/%.95s/attributes/%.159s/%s",
           o->provider, o->key, key);
  return fw_line(path, buf, cap);
}
static int fw_locked(const char *provider) {
  char path[512];
  snprintf(path, sizeof path, FW_CLASS "/%s/authentication", provider);
  DIR *dir = opendir(path);
  if (!dir)
    return 1;
  struct dirent *e;
  int seen = 0, locked = 0;
  while ((e = readdir(dir))) {
    if (e->d_name[0] == '.')
      continue;
    char field[640], v[32];
    snprintf(field, sizeof field, FW_CLASS "/%s/authentication/%s/is_enabled",
             provider, e->d_name);
    if (fw_line(field, v, sizeof v)) {
      seen = 1;
      if (strcmp(v, "0"))
        locked = 1;
    } else {
      struct stat st;
      if (!stat(field, &st) || errno != ENOENT)
        locked = 1;
    }
  }
  closedir(dir);
  return !seen || locked;
}
static int fw_option_read(FwOption *o, int locked) {
  char type[40], path[512];
  if (!fw_prop(o, "type", type, sizeof type) ||
      strcasestr(o->key, "password") || strcasestr(o->key, "secret"))
    return 0;
  if (!fw_prop(o, "display_name", o->name, sizeof o->name))
    strcpy(o->name, o->key);
  if (strcasestr(o->name, "password") ||
      !fw_prop(o, "current_value", o->value, sizeof o->value))
    return 0;
  o->editable = 0;
  if (strcmp(type, "enumeration") || locked ||
      !fw_prop(o, "possible_values", o->choices, sizeof o->choices))
    return 1;
  // Unknown dependencies must never be treated as permission to edit.
  const char *rules[] = {"dell_modifier", "dell_value_modifier"};
  for (int i = 0; i < 2; i++) {
    snprintf(path, sizeof path, FW_CLASS "/%.95s/attributes/%.159s/%s",
             o->provider, o->key, rules[i]);
    FILE *rule = fopen(path, "r");
    if (!rule) {
      if (errno != ENOENT)
        return 1;
      continue;
    }
    int c = fgetc(rule), bad = ferror(rule);
    fclose(rule);
    if (bad || (c != EOF && c != '\n'))
      return 1;
  }
  snprintf(path, sizeof path, FW_CLASS "/%.95s/attributes/%.159s/current_value",
           o->provider, o->key);
  struct stat st;
  o->editable =
      !stat(path, &st) && (st.st_mode & S_IWUSR) && !access(path, W_OK);
  return 1;
}
static void fw_options(void) {
  option_count = fw_pending = fw_overflow = 0;
  DIR *root = opendir(FW_CLASS);
  if (!root)
    return;
  struct dirent *provider;
  while ((provider = readdir(root))) {
    const char *p = provider->d_name;
    if (p[0] == '.' || strlen(p) >= sizeof options_fw[0].provider)
      continue;
    char path[512], val[16];
    snprintf(path, sizeof path, FW_CLASS "/%s/attributes/pending_reboot", p);
    if (fw_line(path, val, sizeof val) && !strcmp(val, "1"))
      fw_pending = 1;
    snprintf(path, sizeof path, FW_CLASS "/%s/attributes", p);
    DIR *dir = opendir(path);
    if (!dir)
      continue;
    int locked = fw_locked(p);
    struct dirent *e;
    while ((e = readdir(dir))) {
      if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof options_fw[0].key)
        continue;
      if (option_count == 512) {
        fw_overflow = 1;
        break;
      }
      FwOption *o = options_fw + option_count;
      memset(o, 0, sizeof *o);
      strcpy(o->provider, p);
      strcpy(o->key, e->d_name);
      if (fw_option_read(o, locked))
        option_count++;
    }
    closedir(dir);
  }
  closedir(root);
}
static int fw_choice(const FwOption *o, int index, char value[128]) {
  char opts[512];
  strcpy(opts, o->choices);
  char *save = NULL;
  for (char *p = strtok_r(opts, ";", &save); p;
       p = strtok_r(NULL, ";", &save)) {
    if (strlen(p) >= 128)
      continue;
    if (index-- == 0) {
      strcpy(value, p);
      return 1;
    }
  }
  return 0;
}
static int fw_set(FwOption *o, int index) {
  FwOption fresh = *o;
  char value[128], path[512];
  if (!o->editable || !fw_option_read(&fresh, fw_locked(o->provider)) ||
      !fresh.editable || strcmp(fresh.value, o->value) ||
      strcmp(fresh.choices, o->choices) || !fw_choice(o, index, value) ||
      !strcmp(o->value, value))
    return 0;
  snprintf(path, sizeof path, FW_CLASS "/%.95s/attributes/%.159s/current_value",
           o->provider, o->key);
  int fd = open(path, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return 0;
  size_t len = strlen(value);
  int ok = write(fd, value, len) == (ssize_t)len;
  return !close(fd) && ok &&
         fw_prop(o, "current_value", fresh.value, sizeof fresh.value) &&
         !strcmp(value, fresh.value);
}
typedef struct {
  char label[120], value[50], source[64];
  int fan, channel;
} FwSensor;
static FwSensor sensors_fw[96];
static int sensor_count;
static int sensor_cmp(const void *a, const void *b) {
  const FwSensor *x = a, *y = b;
  if (x->fan != y->fan)
    return y->fan - x->fan;
  int cmp = strcmp(x->source, y->source);
  if (cmp)
    return cmp;
  return x->channel != y->channel ? x->channel - y->channel
                                  : strcmp(x->label, y->label);
}
static void fw_sensors(void) {
  sensor_count = 0;
  DIR *d = opendir(FW_SYS "/class/hwmon");
  if (!d)
    return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (strncmp(e->d_name, "hwmon", 5))
      continue;
    char dir[340], path[420], name[62];
    snprintf(dir, sizeof dir, FW_SYS "/class/hwmon/%s", e->d_name);
    snprintf(path, sizeof path, "%s/name", dir);
    if (!fw_line(path, name, sizeof name))
      continue;
    DIR *hw = opendir(dir);
    if (!hw)
      continue;
    struct dirent *entry;
    while (sensor_count < 96 && (entry = readdir(hw))) {
      char key[31], suffix[15], label[50], data[40];
      if (sscanf(entry->d_name, "%30[a-z0-9]_%14s", key, suffix) != 2 ||
          strcmp(suffix, "input"))
        continue;
      int fan = !strncmp(key, "fan", 3);
      if (!fan && strncmp(key, "temp", 4))
        continue;
      snprintf(path, sizeof path, "%s/%s_input", dir, key);
      if (!fw_line(path, data, sizeof data))
        continue;
      char *tail;
      long v = strtol(data, &tail, 10);
      if (*tail || v > 250000 || v < -100000)
        continue;
      snprintf(path, sizeof path, "%s/%s_label", dir, key);
      if (!fw_line(path, label, sizeof label))
        strcpy(label, key);
      const char *source = !strcmp(name, "k10temp")        ? "AMD CPU"
                           : !strcmp(name, "coretemp")     ? "Intel CPU"
                           : !strcmp(name, "gigabyte_wmi") ? "Gigabyte board"
                           : !strcmp(name, "acpitz")       ? "Thermal zone"
                           : !strcmp(name, "nvme")         ? "NVMe storage"
                           : !strncmp(name, "iwlwifi", 7)  ? "Intel Wi-Fi"
                                                           : name;
      if (!strcmp(label, key))
        snprintf(label, sizeof label, "%s %s", fan ? "Fan" : "Sensor",
                 key + (fan ? 3 : 4));
      FwSensor *s = sensors_fw + sensor_count++;
      s->fan = fan;
      s->channel = atoi(key + (fan ? 3 : 4));
      snprintf(s->source, sizeof s->source, "%s", source);
      if (!strcmp(label, key))
        snprintf(label, sizeof label, "%s %d", fan ? "Fan" : "Temperature",
                 s->channel);
      snprintf(s->label, sizeof s->label, "%s   /   %s", source, label);
      if (fan)
        snprintf(s->value, sizeof s->value, "%ld RPM", v);
      else
        snprintf(s->value, sizeof s->value, "%.1f C", v / 1000.);
    }
    closedir(hw);
  }
  qsort(sensors_fw, sensor_count, sizeof *sensors_fw, sensor_cmp);
  closedir(d);
}
