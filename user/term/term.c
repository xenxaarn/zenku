#include <errno.h>
#include <gui.h>
#include <stdio.h>
#include <string.h>
#include <types.h>
#include <zenku.h>

#define TERM_BUF_W      1000
#define TERM_BUF_H      640
#define TERM_WANT_W     760
#define TERM_WANT_H     460
#define TERM_LINES      256
#define TERM_LINE_MAX   256
#define TERM_PAD        8

struct term_line {
    char text[TERM_LINE_MAX];
    unsigned short len;
    unsigned int color;
};

static struct term_line g_lines[TERM_LINES];
static int g_start;
static int g_count;
static unsigned int g_color;
static int g_theme;

static int g_esc;
static char g_escbuf[24];
static int g_esclen;

static const unsigned int g_palette_dark[16] = {
    0x1C2430, 0xE06C75, 0x98C379, 0xE5C07B,
    0x61AFEF, 0xC678DD, 0x56B6C2, 0xD8E2EA,
    0x5C6370, 0xFF7B86, 0xB5E890, 0xFFD68A,
    0x7FC4FF, 0xE39BFF, 0x7FD6E0, 0xFFFFFF,
};

static const unsigned int g_palette_light[16] = {
    0x3A4654, 0xB3261E, 0x2E7D32, 0x9A6700,
    0x1565C0, 0x7B1FA2, 0x00695C, 0x1B2430,
    0x8A98A8, 0xD32F2F, 0x388E3C, 0xB8860B,
    0x1976D2, 0x8E24AA, 0x00796B, 0x0B1220,
};

static unsigned int default_fg(void)
{
    return g_theme == GUI_THEME_LIGHT ? 0x1B2430 : 0xD8E2EA;
}

static unsigned int term_bg(void)
{
    return g_theme == GUI_THEME_LIGHT ? 0xF7F9FC : 0x0A0F18;
}

static unsigned int palette_color(int index)
{
    if (index < 0 || index > 15) {
        return default_fg();
    }
    return g_theme == GUI_THEME_LIGHT ? g_palette_light[index] :
                                       g_palette_dark[index];
}

/*
 * Lines store a logical color code rather than a resolved RGB value, so a
 * theme switch recolors existing scrollback instead of leaving dark-theme
 * text on a light background. 0 is the default foreground, 1..8 are normal
 * ANSI colors (30..37), and 9..16 are bright (90..97).
 */
static unsigned int line_color(unsigned int code)
{
    if (code == 0) {
        return default_fg();
    }
    if (code <= 8) {
        return palette_color((int)code - 1);
    }
    return palette_color((int)code - 9 + 8);
}

static struct term_line *current_line(void)
{
    if (g_count == 0) {
        memset(&g_lines[0], 0, sizeof(g_lines[0]));
        g_start = 0;
        g_count = 1;
        g_lines[0].color = g_color;
    }
    return &g_lines[(g_start + g_count - 1) % TERM_LINES];
}

static struct term_line *line_at(int index)
{
    return &g_lines[(g_start + index) % TERM_LINES];
}

static void new_line(void)
{
    int index;

    if (g_count < TERM_LINES) {
        g_count++;
        index = (g_start + g_count - 1) % TERM_LINES;
    } else {
        g_start = (g_start + 1) % TERM_LINES;
        index = (g_start + g_count - 1) % TERM_LINES;
    }
    memset(&g_lines[index], 0, sizeof(g_lines[index]));
    g_lines[index].color = g_color;
}

static void line_put(char c)
{
    struct term_line *line = current_line();

    if (line->len + 1 >= TERM_LINE_MAX) {
        new_line();
        line = current_line();
    }
    line->text[line->len++] = c;
    line->text[line->len] = '\0';
}

static void apply_sgr(const char *params, int len)
{
    int value = 0;
    int have = 0;

    for (int i = 0; i <= len; i++) {
        char c = i < len ? params[i] : ';';

        if (c >= '0' && c <= '9') {
            value = value * 10 + (c - '0');
            have = 1;
            continue;
        }
        if (c == ';') {
            if (!have) {
                value = 0;
            }
            if (value == 0) {
                g_color = 0;
            } else if (value == 1) {
                /* bold is applied through the bright palette below */
            } else if (value == 22) {
                g_color = 0;
            } else if (value >= 30 && value <= 37) {
                g_color = (unsigned int)(value - 30 + 1);
            } else if (value >= 90 && value <= 97) {
                g_color = (unsigned int)(value - 90 + 9);
            } else if (value == 39) {
                g_color = 0;
            }
            value = 0;
            have = 0;
        }
    }
    if (g_count > 0) {
        current_line()->color = g_color;
    }
}

static void feed_char(char c)
{
    if (g_esc == 1) {
        if (c == '[') {
            g_esc = 2;
            g_esclen = 0;
        } else if (c == ']') {
            g_esc = 3;
        } else {
            g_esc = 0;
        }
        return;
    }
    if (g_esc == 2) {
        if (c >= 0x40 && c <= 0x7E) {
            if (c == 'm') {
                apply_sgr(g_escbuf, g_esclen);
            }
            g_esc = 0;
        } else if (g_esclen < (int)sizeof(g_escbuf) - 1) {
            g_escbuf[g_esclen++] = c;
        }
        return;
    }
    if (g_esc == 3) {
        if (c == 7) {
            g_esc = 0;
        }
        return;
    }

    if (c == 0x1B) {
        g_esc = 1;
        return;
    }
    if (c == '\n') {
        new_line();
        return;
    }
    if (c == '\r') {
        current_line()->len = 0;
        current_line()->text[0] = '\0';
        return;
    }
    if (c == '\b') {
        struct term_line *line = current_line();

        if (line->len > 0) {
            line->len--;
            line->text[line->len] = '\0';
        }
        return;
    }
    if (c == '\t') {
        struct term_line *line = current_line();
        int spaces = 4 - (line->len % 4);

        while (spaces-- > 0) {
            line_put(' ');
        }
        return;
    }
    if (c >= 32 && c <= 126) {
        line_put(c);
    }
}

static void feed(const char *data, int len)
{
    for (int i = 0; i < len; i++) {
        feed_char(data[i]);
    }
}

static void paint(struct gui_window *win)
{
    int cols = (win->width - TERM_PAD * 2) / 8;
    int rows = (win->height - TERM_PAD * 2) / 16;
    int total = 0;
    int first;
    int row = 0;
    unsigned int bg = term_bg();
    unsigned int dim = g_theme == GUI_THEME_LIGHT ? 0x5B6B7C : 0x78899A;

    if (cols < 8) {
        cols = 8;
    }
    if (rows < 2) {
        rows = 2;
    }

    for (int i = 0; i < g_count; i++) {
        int len = line_at(i)->len;
        int chunks = len == 0 ? 1 : (len + cols - 1) / cols;

        total += chunks;
    }
    first = total > rows ? total - rows : 0;

    gui_clear(win, bg);

    for (int i = 0; i < g_count; i++) {
        struct term_line *line = line_at(i);
        int chunks = line->len == 0 ? 1 : (line->len + cols - 1) / cols;

        for (int chunk = 0; chunk < chunks; chunk++) {
            int start = chunk * cols;
            int count = line->len - start;

            if (count > cols) {
                count = cols;
            }
            if (count < 0) {
                count = 0;
            }
            if (row >= first) {
                int y = TERM_PAD + (row - first) * 16;

                gui_text_n(win, TERM_PAD, y, line->text + start, count,
                           line_color(line->color));
            }
            row++;
        }
    }

    /* cursor underline below the end of the current line */
    if (g_count > 0) {
        struct term_line *line = line_at(g_count - 1);
        int cursor_row = total - 1 - first + (line->len / cols);
        int cursor_col = line->len % cols;

        if (cursor_row >= 0 && cursor_row < rows) {
            gui_fill(win, TERM_PAD + cursor_col * 8,
                     TERM_PAD + cursor_row * 16 + 14, 8, 2,
                     g_theme == GUI_THEME_LIGHT ? 0x2A6FDB : 0x4FC3F7);
        }
    }

    if (g_count == 0) {
        gui_text(win, TERM_PAD, TERM_PAD, "zenku terminal", dim);
    }
}

static void drain_master(int master, struct gui_window *win, bool *dirty)
{
    char buf[512];

    for (;;) {
        long n = sys_read(master, buf, sizeof(buf));

        if (n > 0) {
            feed(buf, (int)n);
            *dirty = true;
            continue;
        }
        if (n == 0) {
            *dirty = true;
            return;
        }
        break;
    }
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    int pty[2];
    long shell;
    int running = 1;
    bool dirty = true;

    (void)argc;
    (void)argv;

    g_color = 0;

    if (gui_connect(&win, TERM_BUF_W, TERM_BUF_H, TERM_WANT_W, TERM_WANT_H,
                    0, "Terminal") != 0) {
        return 1;
    }
    g_theme = win.theme;
    g_color = 0;

    if (sys_openpty(pty) != 0) {
        gui_clear(&win, term_bg());
        gui_text(&win, 12, 12, "term: cannot open a pseudo terminal",
                 palette_color(1));
        gui_commit(&win);
        sys_sleep_ms(2000);
        gui_destroy(&win);
        return 1;
    }

    shell = sys_fork();
    if (shell == 0) {
        sys_dup2(pty[1], 0);
        sys_dup2(pty[1], 1);
        sys_dup2(pty[1], 2);
        for (int fd = 3; fd < 16; fd++) {
            sys_close(fd);
        }
        {
            char *args[2];

            args[0] = "sh";
            args[1] = 0;
            sys_execve("/bin/sh", args, 0);
        }
        sys_exit(127);
    }
    sys_close(pty[1]);
    if (shell < 0) {
        gui_clear(&win, term_bg());
        gui_text(&win, 12, 12, "term: cannot start the shell",
                 palette_color(1));
        gui_commit(&win);
        sys_sleep_ms(2000);
        gui_destroy(&win);
        return 1;
    }

    while (running) {
        struct zenku_pollfd fds[2];
        long ready;

        fds[0].fd = win.evt_fd;
        fds[0].events = ZENKU_POLLIN;
        fds[0].revents = 0;
        fds[1].fd = pty[0];
        fds[1].events = ZENKU_POLLIN;
        fds[1].revents = 0;

        ready = sys_poll(fds, 2, 100);
        if (ready < 0) {
            break;
        }

        if (fds[0].revents & ZENKU_POLLIN) {
            while (gui_wait(&win, &ev, 0) == 0) {
                if (ev.type == ZENKU_WIN_EV_KEY && ev.value) {
                    char c = (char)ev.code;

                    if (c == '\n') {
                        c = '\r';
                    } else if (c == 8) {
                        c = 0x7F;
                    }
                    if (c) {
                        sys_write(pty[0], &c, 1);
                    }
                } else if (ev.type == ZENKU_WIN_EV_CONFIGURE) {
                    if ((int)ev.code > 0) {
                        win.width = (int)ev.code;
                    }
                    if (ev.value > 0) {
                        win.height = ev.value;
                    }
                    dirty = true;
                } else if (ev.type == ZENKU_WIN_EV_THEME) {
                    g_theme = ev.value;
                    g_color = 0;
                    win.theme = g_theme;
                    dirty = true;
                } else if (ev.type == ZENKU_WIN_EV_CLOSE) {
                    running = 0;
                    break;
                }
            }
        }

        if (fds[1].revents & (ZENKU_POLLIN | ZENKU_POLLHUP | ZENKU_POLLERR)) {
            drain_master(pty[0], &win, &dirty);
            if (fds[1].revents & ZENKU_POLLHUP) {
                running = 0;
            }
        }

        if (dirty) {
            paint(&win);
            gui_commit(&win);
            dirty = false;
        }
        if (!running) {
            break;
        }
    }

    if (shell > 0) {
        sys_kill((int)shell, 15);
        sys_wait4(shell, 0, 0);
    }
    sys_close(pty[0]);
    gui_destroy(&win);
    return 0;
}
