// SPDX-License-Identifier: GPL-2.0-or-later
// Installed only on the live system. No force flags, region overrides or
// writes.
#include <libflashrom.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int report(enum flashrom_log_level level, const char *format,
                  va_list args) {
  return level <= FLASHROM_MSG_WARN ? vfprintf(stderr, format, args) : 0;
}
int main(int argc, char **argv) {
  unsigned chassis = 0;
  FILE *d = fopen("/sys/class/dmi/id/chassis_type", "r");
  if (d) {
    if (fscanf(d, "%u", &chassis) != 1)
      chassis = 0;
    fclose(d);
  }
  if ((chassis >= 8 && chassis <= 11) || chassis == 14 ||
      (chassis >= 30 && chassis <= 32)) {
    fputs("Portable hardware detected. Chip read disabled.\n", stderr);
    return 4;
  }
  if (!(argc == 2 && !strcmp(argv[1], "--gui-confirmed") && !isatty(0))) {
    char token[16];
    fprintf(
        stderr,
        "Desktop SPI probe. Even reads may hang unsupported hardware.\n"
        "Do not use on laptops or systems with shared embedded controllers.\n"
        "Save work first. The private dump can contain device secrets.\n"
        "Type READ to request a full chip read: ");
    if (!isatty(0) || !fgets(token, sizeof token, stdin) ||
        strcmp(token, "READ\n"))
      return 2;
  }
  struct flashrom_programmer *prog = NULL;
  struct flashrom_flashctx *chip = NULL;
  int ok = 0, failure = 7;
  flashrom_set_log_callback(report);
  if (flashrom_init(1))
    return 1;
  if (flashrom_programmer_init(&prog, "internal", NULL))
    goto done;
  failure = 8;
// v1 is the API that allocates an opaque context for a unique chip.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
  if (flashrom_flash_probe(&chip, prog, NULL))
    goto stop;
#pragma GCC diagnostic pop
  failure = 9;
  size_t n = flashrom_flash_getsize(chip);
  if (n && n <= 64u * 1024 * 1024) {
    unsigned char *a = malloc(n), *b = malloc(n);
    if (a && b && !flashrom_image_read(chip, a, n) &&
        !flashrom_image_read(chip, b, n) && !memcmp(a, b, n)) {
      size_t i = 1;
      while (i < n && a[i] == a[0])
        i++;
      if (i < n && fwrite(a, 1, n, stdout) == n && !fflush(stdout))
        ok = 1;
    }
    free(a);
    free(b);
  }
  flashrom_flash_release(chip);
stop:
  if (flashrom_programmer_shutdown(prog))
    ok = 0;
done:
  flashrom_shutdown();
  if (!ok)
    fputs(failure == 7
              ? "Internal SPI access unavailable. No programmer started.\n"
          : failure == 8
              ? "No unique supported flash chip detected.\n"
              : "Could not obtain and save two matching nonblank reads.\n",
          stderr);
  return ok ? 0 : failure;
}
