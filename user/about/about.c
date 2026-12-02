#include <font8x16.h>
#include <gui.h>
#include <string.h>
#include <types.h>
#include <zenku.h>

#define ABOUT_BUF_W 560
#define ABOUT_BUF_H 380

static void big_text(struct gui_window *win, int x, int y, const char *s,
                     int scale, unsigned int rgb)
{
    while (*s) {
        const unsigned char *bitmap =
            zenku_font8x16 + (unsigned char)*s * 16;

        for (int row = 0; row < 16; row++) {
            unsigned char bits = bitmap[row];

            if (!bits) {
                continue;
            }
            for (int col = 0; col < 8; col++) {
                if (bits & (0x80u >> col)) {
                    gui_fill(win, x + col * scale, y + row * scale,
                             scale, scale, rgb);
                }
            }
        }
        x += 8 * scale;
        s++;
    }
}

static void info_row(struct gui_window *win, int x, int y, int label_w,
                     const char *label, const char *value,
                     const struct gui_palette *pal)
{
    gui_text(win, x, y, label, pal->dim);
    gui_text(win, x + label_w, y, value, pal->text);
    gui_fill(win, x, y + 20, win->width - x * 2, 1, pal->edge);
}

static void paint(struct gui_window *win, const struct gui_palette *pal)
{
    char uptime[32];
    int n = gui_uint(uptime, sys_getticks() / 100);

    uptime[n++] = 's';
    uptime[n] = '\0';

    gui_clear(win, pal->bg);
    gui_gradient(win, 0, 0, win->width, 96, pal->accent, pal->panel_alt);
    gui_fill(win, 0, 96, win->width, 2, pal->accent_soft);

    big_text(win, 26, 24, "Zenku", 3, 0xFFFFFF);
    gui_text(win, 30, 64, "Desktop Foundation", 0xE8F1FF);
    gui_text(win, win->width - 82, 26, "0.3.0", 0xFFFFFF);

    info_row(win, 28, 118, 150, "Version", "0.3.0", pal);
    info_row(win, 28, 150, 150, "Kernel", "Thunder 0.3.0", pal);
    info_row(win, 28, 182, 150, "Compositor", "userland wm", pal);
    info_row(win, 28, 214, 150, "Clients", "terminal, about", pal);
    info_row(win, 28, 246, 150, "Uptime", uptime, pal);

    gui_text(win, 28, win->height - 40,
             "Window protocol: pipes + shared memory", pal->dim);
    gui_text(win, 28, win->height - 22,
             "Close from the title bar, or use the close button.", pal->dim);
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    struct gui_palette pal;
    int running = 1;
    int dirty = 1;
    unsigned long last_second = (unsigned long)-1;

    (void)argc;
    (void)argv;

    if (gui_connect(&win, ABOUT_BUF_W, ABOUT_BUF_H, ABOUT_BUF_W,
                    ABOUT_BUF_H, ZENKU_WIN_FIXED, "About Zenku") != 0) {
        return 1;
    }
    gui_palette(win.theme, &pal);

    while (running) {
        if (dirty || sys_getticks() / 100 != last_second) {
            last_second = sys_getticks() / 100;
            paint(&win, &pal);
            gui_commit(&win);
            dirty = 0;
        }

        if (gui_wait(&win, &ev, 200) != 0) {
            continue;
        }
        if (ev.type == ZENKU_WIN_EV_CLOSE) {
            running = 0;
        } else if (ev.type == ZENKU_WIN_EV_THEME) {
            win.theme = ev.value;
            gui_palette(win.theme, &pal);
            dirty = 1;
        } else if (ev.type == ZENKU_WIN_EV_CONFIGURE) {
            if ((int)ev.code > 0) {
                win.width = (int)ev.code;
            }
            if (ev.value > 0) {
                win.height = ev.value;
            }
            if (win.width > ABOUT_BUF_W) {
                win.width = ABOUT_BUF_W;
            }
            if (win.height > ABOUT_BUF_H) {
                win.height = ABOUT_BUF_H;
            }
            dirty = 1;
        }
    }

    gui_destroy(&win);
    return 0;
}
