// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "topics.h"
int main(void) {
  assert(topic_for("CPU Fan 10", "CPU") ==
         topic_for("Pump PWM", "Hardware Monitor"));
  assert(topic_for("EXPO", "Overclocking") ==
         topic_for("A-XMP", "Overclocking"));
  assert(topic_for("String #0", "Save & Exit") == TOPICS - 2);
  assert(topic_for("Platform Key", "UEFI metadata") == TOPICS - 3);
  assert(topic_for("Unknown", "Unknown") == TOPICS - 1);
  int count[TOPICS] = {0};
  char b[2800];
  while (fgets(b, sizeof b, stdin)) {
    char *s = b;
    strsep(&s, "\t");
    char *name = strsep(&s, "\t"), *menu = strsep(&s, "\t");
    if (name && menu)
      count[topic_for(name, menu)]++;
  }
  for (int j = 0; j < TOPICS; j++)
    if (count[j])
      printf("%4d %s\n", count[j], topics[j].name);
}
