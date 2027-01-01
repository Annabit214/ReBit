// SPDX-License-Identifier: GPL-2.0-or-later
// Snapshot the enumeration, never a catalog offset or an index across refresh.
typedef struct {
  FwOption before;
  int choice;
  char after[128];
} ChangeFW;
static ChangeFW fw_queue[16];
static int planned;
static int fw_stage(FwOption *o, int pick) {
  char value[128];
  if (!o->editable || !fw_choice(o, pick, value) || !strcmp(value, o->value))
    return 0;
  int i = 0;
  while (i < planned && (strcmp(fw_queue[i].before.provider, o->provider) ||
                         strcmp(fw_queue[i].before.key, o->key)))
    i++;
  if (i == 16)
    return 0;
  fw_queue[i].before = *o;
  fw_queue[i].choice = pick;
  strcpy(fw_queue[i].after, value);
  if (i == planned)
    planned++;
  return 1;
}
// Match complete labels, never a substring, voltage, pump or chassis fan.
// Return slots 1..8 in temperature/duty order, zero for unrelated fields.
static int fan_slot(const char *name) {
  static const char *patterns[] = {
      "CPU Fan1 level %d Temperature",  "CPU Fan1 level %d Fan Speed",
      "CPU Fan Point %d Temperature",   "CPU Fan Point %d PWM",
      "CPU Fan 1 Point %d Temperature", "CPU Fan 1 Point %d Duty Cycle"};
  if (strncasecmp(name, "CPU Fan", 7))
    return 0;
  for (int i = 1; i <= 4; i++)
    for (unsigned j = 0; j < sizeof patterns / sizeof *patterns; j++) {
      char label[64];
      snprintf(label, sizeof label, patterns[j], i);
      if (!strcasecmp(name, label))
        return 2 * i - 1 + (j % 2);
    }
  return 0;
}
static inline int profile_label(const char *name) {
  const char *labels[] = {
      "XMP",       "A-XMP",    "EXPO", "AMD EXPO",
      "Intel XMP", "D.O.C.P.", "DOCP", "Extreme Memory Profile (XMP)"};
  for (unsigned i = 0; i < sizeof labels / sizeof *labels; i++)
    if (!strcasecmp(labels[i], name))
      return 1;
  return 0;
}
// Check the complete curve, including unchanged neighbours, before any write.
// Lower thresholds coldest first. Raise duties hottest first. This preserves
// the order of intermediate points even if a later write fails.
static int curve_preflight(void) {
  int last = 5, first = 0;
  const char *provider = NULL;
  for (int i = 0; i < planned; i++) {
    FwOption *o = &fw_queue[i].before;
    int slot = fan_slot(o->name);
    if (!slot) {
      if (!strncasecmp(o->name, "CPU Fan1 level ", 15) ||
          !strncasecmp(o->name, "CPU Fan Point ", 14) ||
          !strncasecmp(o->name, "CPU Fan 1 Point ", 16))
        return 0;
      continue;
    }
    if (provider && strcmp(provider, o->provider))
      return 0;
    int k = (slot + 1) / 2;
    if (!(slot % 2)) {
      if (k >= last)
        return 0;
      last = k;
    } else {
      if (k <= first)
        return 0;
      first = k;
    }
    provider = o->provider;
  }
  if (!provider)
    return 1;
  if (fw_overflow)
    return 0;
  int prev_temp = -1, prev_duty = 0;
  for (int k = 1; k <= 4; k++) {
    int temp = 0, speed = 0;
    for (int j = 0; j < 2; j++) {
      char expected[32];
      int slot = 2 * k - 1 + j;
      FwOption *o = NULL;
      for (int i = 0; i < option_count; i++) {
        if (strcmp(options_fw[i].provider, provider) ||
            fan_slot(options_fw[i].name) != slot)
          continue;
        if (o)
          return 0;
        o = options_fw + i;
      }
      if (!o)
        return 0;
      FwOption fresh = *o;
      if (!fw_option_read(&fresh, fw_locked(provider)) ||
          strcmp(fresh.name, o->name) || strcmp(fresh.value, o->value))
        return 0;
      int n = 0;
      if (sscanf(o->value, "%3d", &n) != 1)
        return 0;
      snprintf(expected, sizeof expected, "%d%s", n, j ? "%" : " C");
      if (strcmp(expected, o->value))
        return 0;
      int next = n;
      for (int i = 0; i < planned; i++)
        if (!strcmp(fw_queue[i].before.name, o->name)) {
          if (strcmp(o->key, fw_queue[i].before.key) ||
              sscanf(fw_queue[i].after, "%3d", &next) != 1 ||
              (j ? next <= n : (next >= n || next < 10)))
            return 0;
          snprintf(expected, sizeof expected, "%d%s", next, j ? "%" : " C");
          if (strcmp(expected, fw_queue[i].after))
            return 0;
        }
      if (j)
        speed = next;
      else
        temp = next;
    }
    if ((temp < 10 && (k != 1 || temp != 0)) || temp > 95 ||
        temp <= prev_temp || speed < 1 || speed > 100 || speed < prev_duty)
      return 0;
    prev_temp = temp;
    prev_duty = speed;
  }
  return 1;
}
static int fw_apply_plan(char *msg, size_t cap) {
  if (!curve_preflight()) {
    snprintf(msg, cap,
             "Check curve order, driver values and units. No writes. Clear and "
             "refresh.");
    return 0;
  }
  if (!planned)
    return 0;
  for (int i = 0; i < planned; i++) {
    FwOption *o = &fw_queue[i].before, fresh = *o;
    if (!fw_option_read(&fresh, fw_locked(o->provider)) || !fresh.editable ||
        strcmp(o->value, fresh.value) || strcmp(o->choices, fresh.choices) ||
        strcmp(o->name, fresh.name)) {
      snprintf(msg, cap,
               "Changed or locked: %.64s. No writes. Clear and refresh.",
               o->name);
      return 0;
    }
  }
  for (int i = 0; i < planned; i++) {
    if (!fw_set(&fw_queue[i].before, fw_queue[i].choice)) {
      snprintf(msg, cap,
               "%d verified. Check %.50s in setup. Stopped, no rollback.", i,
               fw_queue[i].before.name);
      planned = 0;
      return 0;
    }
  }
  snprintf(msg, cap, "%d verified by driver. Restart may be required.",
           planned);
  planned = 0;
  return 1;
}
