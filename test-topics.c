// SPDX-License-Identifier: GPL-2.0-or-later
#define _GNU_SOURCE
#include "topics.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  assert(topic_for("CPU Fan 10", "CPU") ==
         topic_for("Pump PWM", "Hardware Monitor"));
  assert(topic_for("EXPO", "Overclocking") ==
         topic_for("A-XMP", "Overclocking"));
  assert(topic_for("String #0", "Save & Exit") == TOPICS - 2);
  assert(topic_for("Platform Key", "UEFI metadata") == TOPICS - 3);
  assert(topic_for("Unknown", "Unknown") == TOPICS - 1);
  assert(record_topic("String #0", "Exit", "Q0001  /  Number  /  0") ==
         TOPICS - 5);
  assert(record_topic("String #0", "Exit", "Q0001  /  Choice  /  0") ==
         TOPICS - 4);
  assert(record_topic("IFR opcode 0x5F", "Misc", "") == TOPICS - 6);
  assert(record_topic("CPU", "Main", "Q1122  /  Menu link  /  0") ==
         TOPICS - 8);
  assert(topic_for("Export settings", "Main") != topic_for("EXPO", "Main"));
  assert(!memory_topic(
      topic_for("Disk Memory Type:", "RAM Disk HII Main Screen")));
  assert(memory_topic(topic_for("tRFC", "Tweaker")));
  assert(memory_topic(topic_for("TwrwrScL Ctrl", "Overclocking")));
  assert(memory_topic(topic_for("Trp", "Overclocking")));
  assert(!memory_topic(topic_for("Trace", "Processor")));
  int count[TOPICS] = {0};
  char b[2800];
  while (fgets(b, sizeof b, stdin)) {
    char *s = b;
    strsep(&s, "\t");
    char *name = strsep(&s, "\t"), *menu = strsep(&s, "\t");
    if (name && menu)
      count[record_topic(name, menu, s ? s : "")]++;
  }
  for (int j = 0; j < TOPICS; j++)
    if (count[j])
      printf("%4d %s\n", count[j], topics[j].name);
}
