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
// Check the complete curve, including unchanged neighbours, before any write.
// Lower thresholds coldest first. Raise duties hottest first. This preserves
// the order of intermediate points even if a later write fails.
static int curve_preflight(void) {
  int last = 5, first = 0;
  const char *provider = NULL;
  for (int i = 0; i < planned; i++) {
    FwOption *o = &fw_queue[i].before;
    if (strncasecmp(o->name, "CPU Fan1 level ", 15))
      continue;
    int k = 0;
    char expected[64];
    if (sscanf(o->name, "CPU Fan1 level %1d", &k) != 1 || k < 1 || k > 4 ||
        (provider && strcmp(provider, o->provider)))
      return 0;
    snprintf(expected, sizeof expected, "CPU Fan1 level %d Fan Speed", k);
    if (!strcmp(o->name, expected)) {
      if (k >= last)
        return 0;
      last = k;
    } else {
      snprintf(expected, sizeof expected, "CPU Fan1 level %d Temperature", k);
      if (strcmp(o->name, expected) || k <= first)
        return 0;
      first = k;
    }
    provider = o->provider;
  }
  if (!provider)
    return 1;
  int prev_temp = 0, prev_duty = 0;
  for (int k = 1; k <= 4; k++) {
    int temp = 0, speed = 0;
    for (int j = 0; j < 2; j++) {
      char name[64], expected[32];
      snprintf(name, sizeof name, "CPU Fan1 level %d %s", k,
               j ? "Fan Speed" : "Temperature");
      FwOption *o = NULL;
      for (int i = 0; i < option_count; i++) {
        if (strcmp(options_fw[i].provider, provider) ||
            strcmp(options_fw[i].name, name))
          continue;
        if (o)
          return 0;
        o = options_fw + i;
      }
      if (!o)
        return 0;
      FwOption fresh = *o;
      if (!fw_option_read(&fresh, fw_locked(provider)) ||
          strcmp(fresh.name, name) || strcmp(fresh.value, o->value))
        return 0;
      int n = 0;
      if (sscanf(o->value, "%3d", &n) != 1)
        return 0;
      snprintf(expected, sizeof expected, "%d%s", n, j ? "%" : " C");
      if (strcmp(expected, o->value))
        return 0;
      int next = n;
      for (int i = 0; i < planned; i++)
        if (!strcmp(fw_queue[i].before.name, name)) {
          if (strcmp(o->key, fw_queue[i].before.key) ||
              sscanf(fw_queue[i].after, "%3d", &next) != 1 ||
              (j ? next <= n : next >= n))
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
    if (temp < 10 || temp > 95 || temp <= prev_temp || speed < 1 ||
        speed > 100 || speed < prev_duty)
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
