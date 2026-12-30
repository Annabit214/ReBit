#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <ft2build.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <math.h>
#include <poll.h>
#include <pty.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include FT_FREETYPE_H
#include <vterm.h>

enum {
  bg = 0x0d141e,
  panel = 0x172332,
  mint = 0x55e6bf,
  ink = 0xe2eef7,
  dim = 0x91a8bf,
  cw = 10,
  ch = 22
};
static FT_Face face, mono, ui;
static int wx, wy, ww, wh, mx, my, maximized, hidden, modal, focus = -1;
static int master = -1, mouse = -1, running = 1, dragging, dx, dy, down = -1;
static pid_t child;
static struct termios old;
static uint32_t *display;
static int pitch;
static int clamp(int n, int low, int high) {
  return n < low ? low : n > high ? high : n;
}

static uint32_t *pixels;
static int width, height, stride, cols, rows, drives;
static VTerm *term;
static VTermScreen *screen;

static void box(int x, int y, int w, int h, unsigned color) {
  for (int j = y; j < y + h && j < height; j++)
    for (int i = x; i < x + w && i < width; i++)
      if (i >= 0 && j >= 0)
        pixels[j * stride + i] = color;
}

static void glyph(int x, int y, unsigned c, unsigned fg, unsigned base) {
  if (c <= 32 || FT_Load_Char(face, c, FT_LOAD_RENDER))
    return;
  FT_GlyphSlot g = face->glyph;
  x += g->bitmap_left;
  y += 17 - g->bitmap_top;
  for (int j = 0; j < (int)g->bitmap.rows; j++) {
    for (int i = 0; i < (int)g->bitmap.width; i++) {
      if (x + i < 0 || x + i >= width || y + j < 0 || y + j >= height)
        continue;
      base = pixels[(y + j) * stride + x + i];
      unsigned a = g->bitmap.buffer[j * g->bitmap.pitch + i], out = 0;
      for (int b = 0; b < 24; b += 8)
        out |= ((((fg >> b) & 255) * a + ((base >> b) & 255) * (255 - a)) / 255)
               << b;
      pixels[(y + j) * stride + x + i] = out;
    }
  }
}

static void label(int x, int y, const char *s, unsigned fg, unsigned base) {
  for (; *s; s++, x += cw)
    glyph(x, y, (unsigned char)*s, fg, base);
}

static unsigned rgb(VTermColor c) {
  vterm_screen_convert_color_to_rgb(screen, &c);
  return c.rgb.red * 65536u + c.rgb.green * 256u + c.rgb.blue;
}

#include "scroll.h"
static void shell(void) {
  VTermPos cursor;
  vterm_state_get_cursorpos(vterm_obtain_state(term), &cursor);
  for (int j = 0; j < rows; j++)
    for (int i = 0; i < cols; i++) {
      VTermScreenCell cell = {0};
      if (!read_cell(j, i, &cell))
        continue;
      unsigned fg = VTERM_COLOR_IS_DEFAULT_FG(&cell.fg) ? ink : rgb(cell.fg);
      unsigned base = VTERM_COLOR_IS_DEFAULT_BG(&cell.bg) ? bg : rgb(cell.bg);
      int x = wx + 16 + i * cw, y = wy + 56 + j * ch;
      if (cell.attrs.reverse) {
        unsigned tmp = fg;
        fg = base;
        base = tmp;
      }
      box(x, y, cw, ch, base);
      glyph(x, y, cell.chars[0], fg, base);
      if (!offset && i == cursor.col && j == cursor.row)
        box(x, y + 20, cw, 2, mint);
    }
  if (used) {
    int h = rows * ch, thumb = clamp(h * rows / (rows + used), 12, h);
    box(wx + ww - 9, wy + 56, 4, h, panel);
    box(wx + ww - 9, wy + 56 + (h - thumb) * (used - offset) / used, 4, thumb,
        offset ? mint : dim);
  }
}

static void disks(void) {
  char line[256], name[80];
  unsigned long long blocks;
  int y = wy + 102;
  label(wx + 20, wy + 66, "DEVICE                    SIZE", mint, bg);
  FILE *f = fopen("/proc/partitions", "r");
  if (!f)
    return;
  while (fgets(line, sizeof line, f) && y < wy + wh - 36) {
    if (sscanf(line, "%*u %*u %llu %79s", &blocks, name) != 2)
      continue;
    if (!strncmp(name, "ram", 3) || !strncmp(name, "loop", 4))
      continue;
    snprintf(line, sizeof line, "/dev/%-16s %8.1f MiB", name, blocks / 1024.);
    label(wx + 20, y, line, ink, bg);
    y += 30;
  }
  fclose(f);
}

enum {
  TERM,
  DISK,
  FILES,
  BOOT,
  DRIVERS,
  BIOS,
  MOD,
  EDITOR,
  RESTART,
  OFF,
  CONSOLE,
  MIN,
  MAX,
  CLOSE,
  TITLE,
  OK,
  CANCEL,
  TASK
};
static const char *names[] = {"Terminal",    "Disk Management", "File System",
                              "Boot Config", "Drivers",         "BIOS",
                              "BIOS Mod",    "Text Editor",     "Reboot",
                              "Shut down",   "Text console"};
static const char *details[] = {
    "",
    "",
    "Browse files, including hidden system files.",
    "Inspect and configure boot partitions.",
    "Find and download drivers for offline systems.",
    "View supported firmware settings.",
    "Advanced firmware tools.",
    "",
    "Restart the PC now?",
    "Shut down the PC now?",
    "Leave the desktop and return to the text console?"};
static const unsigned accents[] = {0x55e6bf, 0x82c5ff, 0xffcb73, 0xc2abff,
                                   0x70dcf1, 0xf39dc0, 0xff9779, 0x94dda8};
static int savedX, savedY;
static void text(int x, int y, const char *s, int size, unsigned color,
                 int center) {
  face = ui;
  FT_Set_Pixel_Sizes(ui, 0, size);
  int len = 0;
  for (const char *p = s; *p; p++)
    if (!FT_Load_Char(ui, *p, FT_LOAD_DEFAULT))
      len += ui->glyph->advance.x >> 6;
  if (center)
    x -= len / 2;
  for (; *s; s++) {
    glyph(x, y, *s, color, 0);
    if (!FT_Load_Char(ui, *s, FT_LOAD_DEFAULT))
      x += ui->glyph->advance.x >> 6;
  }
  face = mono;
}
static void roundbox(int x, int y, int w, int h, int r, unsigned c) {
  for (int i = 0; i < h; i++) {
    int a = r - i - 1, b = i - h + r, d = a > b ? a : b;
    int inset = d > 0 ? r - (int)sqrt(r * r - d * d) : 0;
    box(x + inset, y + i, w - 2 * inset, 1, c);
  }
}
static void line(int x, int y, int u, int v, unsigned c) {
  int n = abs(u - x) + abs(v - y);
  for (int i = 0; i <= n && n; i++)
    box(x + (u - x) * i / n, y + (v - y) * i / n, 2, 2, c);
}
static unsigned mix(unsigned a, unsigned b, int t) {
  unsigned out = 0;
  for (int i = 0; i < 24; i += 8)
    out |= ((((a >> i) & 255) * (256 - t) + ((b >> i) & 255) * t) / 256) << i;
  return out;
}
static uint32_t *wall;
static void landscape(void) {
  // Cache the sky and ridgelines once. No wallpaper files or animation loop.
  for (int y = 0; y < height; y++) {
    int t = clamp(y * 390 / height, 0, 256);
    box(0, y, width, 1, mix(0x0a1834, 0x499fa8, t * t / 256));
  }
  for (int i = 0; i < width / 4; i++) {
    int x = rand() % width, y = rand() % (height / 2);
    box(x, y, i % 8 ? 1 : 2, 1, 0x95bdcf);
  }
  int r = height / 21;
  roundbox(width * 82 / 100 - r, height / 11 - r, 2 * r, 2 * r, r, 0xffe6b9);
  unsigned colors[] = {0x376e88, 0x245875, 0x173b5b, 0x102844, 0x0d2035};
  for (int l = 0; l < 5; l++)
    for (int x = 0; x < width; x++) {
      double p = (double)x / width;
      double wave = 0;
      for (int j = 1; j < 100; j *= 2)
        wave += asin(sin(p * 10 * j + l * 4 + j * 1.7)) / j;
      int y = (.50 + .092 * l + .067 * wave) * height;
      box(x, y, 1, height - y, colors[l]);
    }
  wall = malloc((size_t)width * height * 4);
  if (wall)
    memcpy(wall, pixels, (size_t)width * height * 4);
}
static void icon(int id, int x, int y) {
  unsigned c = accents[id], k = 0x102338;
  roundbox(x, y + 2, 40, 40, 10, 0x0c192b);
  roundbox(x, y, 40, 40, 10, c);
  x += 7;
  y += 7;
  switch (id) {
  case TERM:
    roundbox(x, y + 2, 26, 22, 4, k);
    line(x + 5, y + 8, x + 10, y + 13, c);
    line(x + 5, y + 18, x + 10, y + 13, c);
    box(x + 14, y + 17, 7, 2, c);
    break;
  case EDITOR:
    roundbox(x + 3, y, 20, 26, 3, k);
    for (int j = 5; j < 23; j += 5)
      box(x + 6, y + j, j == 20 ? 8 : 14, 2, c);
    break;
  case FILES:
    roundbox(x, y + 4, 12, 8, 2, k);
    roundbox(x, y + 7, 26, 17, 3, k);
    box(x + 2, y + 10, 22, 2, c);
    break;
  case DISK:
    for (int j = 1; j <= 15; j += 14) {
      roundbox(x, y + j, 26, 10, 3, k);
      box(x + 17, y + j + 4, 5, 2, c);
    }
    break;
  case BOOT:
    box(x + 12, y + 1, 3, 17, k);
    line(x + 5, y + 8, x + 12, y + 1, k);
    line(x + 20, y + 8, x + 13, y + 1, k);
    box(x + 1, y + 21, 24, 3, k);
    box(x + 1, y + 16, 3, 6, k);
    box(x + 22, y + 16, 3, 6, k);
    break;
  case DRIVERS:
    for (int j = 4; j < 25; j += 9) {
      box(x, y + j, 26, 2, k);
      roundbox(x + (j == 13 ? 15 : 4), y + j - 3, 7, 7, 3, k);
    }
    break;
  default:
    for (int j = 6; j < 24; j += 6) {
      box(x + j, y, 2, 26, k);
      box(x, y + j, 26, 2, k);
    }
    roundbox(x + 3, y + 3, 20, 20, 3, k);
    box(x + 8, y + 8, 10, 10, c);
    if (id == MOD) {
      box(x + 12, y + 9, 2, 8, k);
      box(x + 9, y + 12, 8, 2, k);
    }
  }
}
static int inside(int x, int y, int w, int h) {
  return mx >= x && mx < x + w && my >= y && my < y + h;
}
static int step(void) { return clamp((height - 58) / 8, 52, 98); }
#include "files.h"
#include "operations.h"

#include "editor.h"
static int hit(void) {
  if (menu || prompt)
    return overlay_hit();
  int bx = width / 2, by = height / 2;
  if (modal) {
    if (inside(bx + 64, by + 31, 132, 36))
      return OK;
    if (modal >= RESTART && inside(bx - 76, by + 31, 125, 36))
      return CANCEL;
    return -1;
  }
  if (my >= height - 52) {
    if (mx >= width - 121)
      return OFF;
    if (mx >= width - 231)
      return RESTART;
    if (mx < 110)
      return CONSOLE;
    if (mx < 248)
      return TASK;
    return -1;
  }
  if (!hidden && inside(wx, wy, ww, wh)) {
    if (my >= wy + 42)
      return drives == EDITOR  ? editor_hit()
             : drives == FILES ? file_hit()
                               : -1;
    if (mx >= wx + ww - 40)
      return CLOSE;
    if (mx >= wx + ww - 80)
      return MAX;
    if (mx >= wx + ww - 120)
      return MIN;
    return TITLE;
  }
  for (int i = 0; i < 8; i++)
    if (inside(4, 5 + i * step(), 146, step()))
      return i;
  return -1;
}
static void button(int id, int x, int y, int w, const char *s, unsigned color) {
  unsigned base = (hit() == id || focus == id) ? 0x37506a : 0x213247;
  roundbox(x, y, w, 36, 8, base);
  text(x + w / 2, y + 6, s, 15, color, 1);
}
static void draw(void) {
  if (wall)
    memcpy(pixels, wall, (size_t)width * height * 4);
  else
    box(0, 0, width, height, 0x122944);
  for (int i = 0; i < 8; i++) {
    int y = 5 + i * step(), cy = y + (step() - 60) / 2;
    if (hit() == i || focus == i)
      roundbox(4, y, 146, step(), 10, 0x294861);
    icon(i, 57, cy);
    text(78, cy + 42, names[i], 14, 0x0a152a, 1);
    text(77, cy + 41, names[i], 14, 0xffffff, 1);
  }
  int bar = height - 52;
  box(0, bar, width, 52, 0x0c1523);
  button(CONSOLE, 8, bar + 8, 99, "Console", dim);
  button(TASK, 116, bar + 8, 130,
         drives == EDITOR  ? "Text Editor"
         : drives == FILES ? "Files"
         : drives          ? "Drives"
                           : ">_  Terminal",
         mint);
  if (!hidden)
    box(135, bar + 48, 92, 3, mint);
  if (width >= 860) {
    int left = width / 2 - 87;
    for (int i = 0; i < 3; i++)
      box(left + i * 6, bar + 29 - 5 * i, 4, 7 + i * 5, mint);
    text(left + 25, bar + 14, "ReBit", 16, ink, 0);
    text(left + 80, bar + 14, "LIVE", 12, mint, 0);
  }
  char clockbuf[32];
  time_t now = time(NULL);
  strftime(clockbuf, sizeof clockbuf, "%H:%M UTC", gmtime(&now));
  text(width - 293, bar + 14, clockbuf, 14, dim, 1);
  button(RESTART, width - 228, bar + 8, 103, "Reboot", ink);
  button(OFF, width - 116, bar + 8, 108, "Shut down", 0xffad9c);
  if (!hidden) {
    roundbox(wx - 3, wy + 3, ww + 6, wh + 3, 14, 0x0a1928);
    roundbox(wx - 1, wy - 1, ww + 2, wh + 2, 12, 0x486178);
    roundbox(wx, wy, ww, wh, 11, bg);
    roundbox(wx, wy, ww, 42, 11, panel);
    box(wx, wy + 26, ww, 16, panel);
    roundbox(wx + 14, wy + 10, 24, 22, 5, mint);
    text(wx + 26, wy + 8,
         drives == EDITOR  ? "T"
         : drives == FILES ? "F"
         : drives          ? "D"
                           : ">_",
         14, bg, 1);
    text(wx + 50, wy + 9,
         drives == EDITOR  ? (doc.binary ? "Hex Viewer" : "Text Editor")
         : drives == FILES ? (writable() ? "File System   /   Read & write"
                                         : "File System   /   Read only")
         : drives          ? "Disk Management   /   View only"
                           : "Terminal   /   root@rebit",
         15, ink, 0);
    for (int i = 0; i < 3; i++) {
      int x = wx + ww - 100 + 40 * i, y = wy + 20;
      if (hit() == MIN + i)
        roundbox(x - 16, y - 15, 32, 31, 6, i == 2 ? 0xb4474b : 0x365069);
      if (!i)
        box(x - 6, y + 4, 12, 2, ink);
      if (i == 1) {
        box(x - 6, y - 6, 13, 13, ink);
        box(x - 4, y - 4, 9, 9, panel);
      }
      if (i == 2) {
        line(x - 5, y - 5, x + 5, y + 5, ink);
        line(x - 5, y + 5, x + 5, y - 5, ink);
      }
    }
    if (drives == EDITOR)
      editor_draw();
    else if (drives == FILES)
      file_draw();
    else if (drives)
      disks();
    else if (term)
      shell();
  }
  if (menu || prompt)
    file_overlay();
  if (modal) {
    int x = width / 2 - 220, y = height / 2 - 90;
    roundbox(x - 1, y - 1, 442, 182, 14, 0x637e93);
    roundbox(x, y, 440, 180, 14, panel);
    text(x + 24, y + 14, names[modal], 20, ink, 0);
    text(x + 24, y + 51, details[modal], 14, ink, 0);
    text(x + 24, y + 76,
         modal < RESTART ? "Planned for a future release."
                         : "Save your work first. The terminal will close.",
         14, dim, 0);
    if (modal >= RESTART)
      button(CANCEL, x + 144, y + 121, 125, "Cancel", ink);
    button(OK, x + 284, y + 121, 132, modal < RESTART ? "Got it" : names[modal],
           mint);
  }
}
static void geometry(void) {
  ww = maximized ? width - 4 : clamp(width - 224, 456, 840);
  wh = maximized ? height - 58 : clamp(height * 59 / 100, 290, 580);
  wx = maximized ? 2 : savedX;
  wy = maximized ? 2 : savedY;
  cols = (ww - 32) / cw;
  rows = (wh - 68) / ch;
  if (term) {
    vterm_set_size(term, rows, cols);
    struct winsize sz = {rows, cols, 0, 0};
    ioctl(master, TIOCSWINSZ, &sz);
  }
}
static void stop_shell(void) {
  if (master < 0)
    return;
  close(master);
  master = -1;
  kill(child, SIGHUP);
  waitpid(child, NULL, WNOHANG);
  vterm_free(term);
  clear_lines(NULL);
  term = NULL;
  if (!drives)
    hidden = 1;
}
static void start_shell(void) {
  if (term)
    return;
  struct winsize sz = {rows, cols, 0, 0};
  child = forkpty(&master, NULL, &old, &sz);
  if (child < 0) {
    master = -1;
    hidden = 1;
    return;
  }
  if (!child) {
    setenv("REBIT_GUI", "1", 1);
    setenv("TERM", "xterm", 1);
    printf("\033[96mReBit  0.4\033[0m     Live maintenance shell\n\n"
           "  fdisk -l      List disks and partitions\n"
           "  free -m       Show memory usage\n"
           "  mount         List mounted filesystems\n\n"
           "  PgUp / PgDn   Scroll terminal history\n"
           "  Ctrl+Space    Select desktop apps\n\n");
    fflush(stdout);
    execl("/bin/sh", "sh", "-i", NULL);
    _exit(127);
  }
  term = vterm_new(rows, cols);
  vterm_set_utf8(term, 1);
  screen = vterm_obtain_screen(term);
  vterm_screen_set_callbacks(screen, &callbacks, NULL);
  vterm_screen_enable_altscreen(screen, 1);
  vterm_screen_reset(screen, 1);
}
static void action(int id) {
  focus = -1;
  if (drives == EDITOR && id != EDITOR && id != MIN && id != MAX &&
      id != TASK && id != TITLE && id < BACK) {
    if (doc.dirty) {
      ask(DISCARD_EDIT, doc.name);
      hidden = 0;
      return;
    }
    leave_editor();
    if (id == CLOSE)
      return;
  }
  switch (id) {
  case EDITOR:
    hidden = 0;
    if (doc.data) {
      drives = EDITOR;
      break;
    }
    if (!nvol)
      scan();
    drives = FILES;
    strcpy(note, "Text Editor   /   Select a file, or right-click to create a "
                 "text file.");
    break;
  case FILES:
    if (!nvol)
      scan();
    drives = FILES;
    hidden = 0;
    break;
  case TERM:
    drives = 0;
    hidden = 0;
    start_shell();
    break;
  case DISK:
    drives = 1;
    hidden = 0;
    break;
  case TASK:
    if (!hidden)
      hidden = 1;
    else
      action(drives);
    break;
  case MIN:
    hidden = 1;
    break;
  case MAX:
    maximized = !maximized;
    geometry();
    break;
  case CLOSE:
    if (drives == FILES && !close_browser())
      return;
    if (drives) {
      drives = 0;
      hidden = !term;
    } else
      stop_shell();
    break;
  case CANCEL:
    modal = 0;
    break;
  case OK:
    if (modal == CONSOLE)
      running = 0;
    if (modal == RESTART || modal == OFF) {
      sync();
      running = modal == OFF ? -1 : -2;
    }
    modal = 0;
    break;
  default:
    if (id >= BACK)
      file_action(id);
    else if (id >= BOOT && id <= CONSOLE) {
      modal = id;
      focus = id >= RESTART ? CANCEL : OK;
    }
  }
}
static void key(char *buf, int n) {
  unsigned c = buf[0];
  if (menu || prompt) {
    overlay_key(buf, n);
    return;
  }
  if (!modal && !hidden && drives == EDITOR) {
    edit_key(buf, n);
    return;
  }
  if (modal) {
    if (c == 27)
      action(CANCEL);
    else if (c == 9 && modal >= RESTART)
      focus = focus == OK ? CANCEL : OK;
    else if (c == 13 && focus >= 0)
      action(focus);
  } else if (n == 1 && c == 7)
    action(drives ? TERM : DISK);
  else if (n == 1 && c == 20)
    action(TERM);
  else if (n == 1 && c == 0) {
    hidden = 1;
    focus = 0;
  } else if (n == 1 && c == 5 && (!term || drives || hidden))
    action(FILES);
  else if (!hidden && drives == FILES && focus < 0)
    file_key(buf, n);
  else if (hidden || focus >= 0 || drives) {
    if (c == 9)
      focus = (focus + 1) % 11;
    if (c == 13)
      action(focus < 0 ? TERM : focus);
    if (c == 27)
      action(TERM);
  } else if (master >= 0) {
    if (matches(buf, n, "\033[5~"))
      offset = clamp(offset + rows - 1, 0, used);
    else if (matches(buf, n, "\033[6~"))
      offset = clamp(offset - rows + 1, 0, used);
    else {
      offset = 0;
      write(master, buf, n);
    }
  }
}
static int packet = 3;
static int connect_mouse(void) {
  int fd = open("/dev/input/mice", O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0)
    return -1;
  // Linux mousedev starts in 3-byte PS/2 mode. Negotiate IntelliMouse wheel
  // packets.
  unsigned char commands[] = {0xf3, 200, 0xf3, 100, 0xf3, 80, 0xf2}, ack[2];
  packet = 3;
  for (size_t i = 0; i < sizeof commands; i++) {
    if (write(fd, commands + i, 1) != 1)
      break;
    int len = read(fd, ack, i == sizeof commands - 1 ? 2 : 1);
    if (len < 1 || ack[0] != 0xfa)
      break;
    if (len == 2 && ack[1] == 3)
      packet = 4;
  }
  return fd;
}
static int pointer(void) {
  unsigned char b[4];
  static int pressed, right;
  int redraw = 0;
  while (read(mouse, b, packet) == packet) {
    if (packet == 4 && b[3] && !modal && !menu && !prompt && !hidden &&
        inside(wx, wy, ww, wh)) {
      int delta = (int8_t)b[3] * 3;
      if (drives == EDITOR)
        editor_scroll(delta);
      else if (drives == FILES)
        file_scroll(delta);
      else if (!drives)
        offset = clamp(offset - delta, 0, used);
      redraw = 1;
    }
    int before = hit(), left = b[0] & 1;
    mx = clamp(mx + (int)b[1] - ((b[0] & 16) ? 256 : 0), 0, width - 1);
    my = clamp(my - (int)b[2] + ((b[0] & 32) ? 256 : 0), 0, height - 1);
    if (dragging) {
      savedX = wx = clamp(mx - dx, 0, width - ww);
      savedY = wy = clamp(my - dy, 0, height - 52 - wh);
      redraw = 1;
    }
    if ((b[0] & 2) && !right && !pressed) {
      menu = 0;
      context_menu();
      redraw = 1;
    }
    right = b[0] & 2;
    int id = hit();
    if (before != id || left != pressed)
      redraw = 1;
    if (left && !pressed) {
      down = id;
      if (id == TITLE && !maximized) {
        dragging = 1;
        dx = mx - wx;
        dy = my - wy;
      }
    }
    if (!left && pressed) {
      if (id == down && id >= 0 && id != TITLE)
        action(id);
      dragging = 0;
      down = -1;
    }
    pressed = left;
  }
  return redraw;
}
static void present(int full) {
  static int px, py;
  int x = full ? 0 : px, y = full ? 0 : py;
  int w = full ? width : clamp(width - x, 0, 16),
      h = full ? height : clamp(height - y, 0, 22);
  for (int i = y; i < y + h; i++)
    memcpy(display + i * pitch + x, pixels + i * stride + x, w * 4);
  px = mx;
  py = my;
  for (int j = 0; j < 20 && my + j < height; j++) {
    int end = j < 14 ? j : 8, begin = j < 14 ? 0 : 5;
    for (int i = begin; i <= end && mx + i < width; i++)
      display[(my + j) * pitch + mx + i] =
          (i == begin || i == end || j == 19 || j == 13) ? 0x041220 : 0xffffff;
  }
}
int main(void) {
  setlocale(LC_CTYPE, "C.UTF-8");
  struct fb_var_screeninfo v;
  struct fb_fix_screeninfo f;
  struct termios raw;
  FT_Library lib;
  int fb = open("/dev/fb0", O_RDWR | O_CLOEXEC);
  if (getenv("REBIT_GUI") || fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &v) ||
      ioctl(fb, FBIOGET_FSCREENINFO, &f) || v.bits_per_pixel != 32 ||
      v.red.offset != 16 || v.green.offset != 8 || v.blue.offset ||
      v.xres < 640 || v.yres < 480 || f.line_length < v.xres * 4 ||
      (uint64_t)f.line_length * v.yres > f.smem_len || tcgetattr(0, &old)) {
    puts("GUI needs a local 32-bit RGB framebuffer and a plain console.");
    return 1;
  }
  display = mmap(NULL, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
  if (display == MAP_FAILED || FT_Init_FreeType(&lib) ||
      FT_New_Face(lib, "/etc/mono.ttf", 0, &face) ||
      FT_Set_Pixel_Sizes(face, 0, 16))
    return 1;
  pitch = f.line_length / 4;
  width = v.xres;
  height = v.yres;
  mono = face;
  stride = width;
  pixels = malloc((size_t)width * height * 4);
  if (!pixels || FT_New_Face(lib, "/etc/ui.ttf", 0, &ui))
    return 1;
  landscape();
  mx = width / 2;
  my = height / 2;
  geometry();
  savedX = (width - ww + 150) / 2;
  savedY = (height - 52 - wh) / 2;
  geometry();
  mouse = connect_mouse();
  raw = old;
  cfmakeraw(&raw);
  if (ioctl(0, KDSETMODE, KD_GRAPHICS) || tcsetattr(0, TCSANOW, &raw)) {
    ioctl(0, KDSETMODE, KD_TEXT);
    return 1;
  }
  action(TERM);
  int redraw = 1;
  time_t last = 0;
  while (running == 1) {
    time_t now = time(NULL);
    if (now / 60 != last / 60 || (drives == DISK && now != last))
      redraw = 1;
    last = now;
    if (redraw)
      draw();
    present(redraw);
    redraw = 0;
    struct pollfd p[] = {
        {0, POLLIN, 0}, {master, POLLIN, 0}, {mouse, POLLIN, 0}};
    int n = poll(p, 3, 1000);
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0 || (p[0].revents & (POLLHUP | POLLERR)))
      break;
    char buf[8192];
    if (p[1].revents) {
      int len = read(master, buf, sizeof buf);
      if (len <= 0) {
        stop_shell();
        redraw = 1;
      } else {
        vterm_input_write(term, buf, len);
        while ((len = vterm_output_read(term, buf, sizeof buf)) > 0)
          if (write(master, buf, len) < 0)
            break;
        if (!hidden && !drives)
          redraw = 1;
      }
    }
    if (p[0].revents & POLLIN) {
      int len = read(0, buf, sizeof buf);
      if (len <= 0)
        break;
      key(buf, len);
      redraw = 1;
    }
    if (p[2].revents & POLLIN)
      redraw |= pointer();
    if (mouse < 0)
      mouse = connect_mouse();
    while (waitpid(-1, NULL, WNOHANG) > 0) {
    }
  }
  close_browser();
  stop_shell();
  tcsetattr(0, TCSANOW, &old);
  ioctl(0, KDSETMODE, KD_TEXT);
  if (running < 0) {
    const char *cmd = running == -1 ? "poweroff" : "reboot";
    execlp(cmd, cmd, NULL);
    perror(cmd);
  }
  return 0;
}
