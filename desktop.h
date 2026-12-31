// SPDX-License-Identifier: GPL-2.0-or-later
enum { COG = 24, SET_ONE, SET_TWO, SETTINGS_CLOSE };
static int settings;
static void gear(int x, int y, unsigned c) {
  for (int i = 0; i < 8; i++) {
    double a = i * M_PI / 4;
    box(x + round(9 * cos(a)) - 2, y + round(9 * sin(a)) - 2, 5, 5, c);
  }
  roundbox(x - 8, y - 8, 17, 17, 8, c);
  roundbox(x - 4, y - 4, 9, 9, 4, panel);
}
static int settings_hit(void) {
  int x = width / 2 - 174, y = height / 2 - 92;
  if (inside(x + 18, y + 52, 312, 29))
    return SET_ONE;
  if ((drives == FILES || drives == DISK) && inside(x + 18, y + 88, 312, 29))
    return SET_TWO;
  return SETTINGS_CLOSE;
}
static void settings_draw(void) {
  int x = width / 2 - 174, y = height / 2 - 92;
  roundbox(x - 1, y - 1, 350, 186, 12, dim);
  roundbox(x, y, 348, 184, 12, panel);
  gear(x + 31, y + 26, mint);
  char title[80];
  snprintf(title, sizeof title, "%s settings", names[drives]);
  text(x + 54, y + 14, title, 16, ink, 0);
  const char *option =
      drives == BIOS
          ? (show_board ? "Show motherboard model" : "Show firmware date")
      : drives == TERM ? (wheel_lines == 3 ? "Wheel scroll   /   3 lines"
                                           : "Wheel scroll   /   1 line")
      : drives == EDITOR
          ? (line_numbers ? "Line numbers   /   On" : "Line numbers   /   Off")
      : (drives == DISK ? disk_binary : binary_units)
          ? "Size units   /   MiB and GiB"
          : "Size units   /   MB and GB";
  d_button(x + 18, y + 52, 312, option, mint, 1);
  if (drives == FILES)
    d_button(x + 18, y + 88, 312,
             show_hidden ? "Show hidden files   /   On"
                         : "Show hidden files   /   Off",
             ink, 1);
  if (drives == DISK)
    d_button(x + 18, y + 88, 312,
             show_start ? "Last column   /   Start offset"
                        : "Last column   /   Flags",
             ink, 1);
  d_button(x + 217, y + 136, 113, "Done", ink, 1);
}
static void change_setting(int id) {
  if (id == SETTINGS_CLOSE)
    settings = 0;
  if (id == SET_ONE) {
    if (drives == BIOS)
      show_board = !show_board;
    if (drives == TERM)
      wheel_lines = 4 - wheel_lines;
    if (drives == EDITOR)
      line_numbers = !line_numbers;
    if (drives == DISK)
      disk_binary = !disk_binary;
    if (drives == FILES)
      binary_units = !binary_units;
  }
  if (id == SET_TWO) {
    if (drives == FILES) {
      show_hidden = !show_hidden;
      read_dir();
    }
    if (drives == DISK)
      show_start = !show_start;
  }
}
static int task_hit(void) {
  if (inside(6, height - 50, 48, 48))
    return CONSOLE;
  if (inside(width - 54, height - 50, 48, 48))
    return OFF;
  if (inside(width - 104, height - 50, 48, 48))
    return RESTART;
  int x = 66;
  for (int i = 0; i < 5; i++)
    if (windows[apps[i]].opened) {
      if (inside(x, height - 50, 48, 48))
        return TASK + i;
      x += 50;
    }
  return -1;
}
static void power_icon(int x, int y, int restart) {
  unsigned c = restart ? ink : 0xffad9c;
  for (int i = 0; i <= 48; i++) {
    double a = -.95 + i * .105;
    box(x + round(10 * cos(a)) - 1, y + round(10 * sin(a)) - 1, 3, 3, c);
  }
  if (restart) {
    box(x, y - 10, 8, 2, c);
    box(x + 6, y - 15, 2, 7, c);
  } else
    box(x - 1, y - 14, 3, 12, c);
}
static void taskbar(int hover) {
  int y = height - 26, x = 66;
  roundbox(18, y - 10, 24, 18, 3, dim);
  box(20, y - 8, 20, 14, bg);
  box(24, y + 10, 12, 2, dim);
  text(30, y - 13, ">_", 12, mint, 1);
  box(59, y - 13, 1, 26, 0x40516a);
  for (int i = 0; i < 5; i++)
    if (windows[apps[i]].opened) {
      int app = apps[i];
      icon(app, x + 4, y - 21);
      if (!hidden && drives == app)
        roundbox(x + 12, y + 21, 24, 3, 1, mint);
      x += 50;
    }
  char clockbuf[32];
  time_t now = time(NULL);
  strftime(clockbuf, sizeof clockbuf, "%H:%M UTC", gmtime(&now));
  text(width - 168, y - 12, clockbuf, 14, dim, 1);
  power_icon(width - 80, y, 1);
  power_icon(width - 30, y, 0);
  int id = hover >= TASK && hover < TASK + 5 ? apps[hover - TASK] : hover;
  if ((my >= height - 52 && id >= 0 && id <= CONSOLE) || hover == COG) {
    int left = clamp(mx - 77, 4, width - 158);
    int top = hover == COG ? my + 23 : height - 94;
    roundbox(left, top, 154, 33, 7, 0x34516c);
    text(left + 77, top + 5, hover == COG ? "App settings" : names[id], 14, ink,
         1);
  }
}
