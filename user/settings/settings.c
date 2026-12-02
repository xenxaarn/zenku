#include <gui.h>
#include <string.h>
#include <zenku.h>

/*
 * Settings: appearance + a short system summary. Theme changes are sent to the
 * compositor, which broadcasts them to every open window.
 */

#define SET_BUF_W  600
#define SET_BUF_H  470
#define SET_WANT_W 560
#define SET_WANT_H 440

#define PAD       16
#define CARD_W    236
#define CARD_H    88

static int g_theme;

struct info_row {
    const char *label;
    const char *value;
};

static void section(struct gui_window *win, int y, const char *title,
                    const struct gui_palette *p)
{
    gui_text(win, PAD, y, title, p->dim);
    gui_fill(win, PAD, y + 20, win->width - PAD * 2, 1, p->edge);
}

static void theme_card(struct gui_window *win, int x, int y, int light,
                       const struct gui_palette *p)
{
    int selected = (g_theme == (light ? GUI_THEME_LIGHT : GUI_THEME_DARK));
    unsigned int bg = light ? 0xFCFCFA : 0x121315;
    unsigned int fg = light ? 0x1B1C1D : 0xE8E9EA;
    unsigned int edge = light ? 0xD7D5D0 : 0x2B2D30;

    gui_fill(win, x, y, CARD_W, CARD_H, selected ? p->accent : p->edge);
    gui_fill(win, x + 2, y + 2, CARD_W - 4, CARD_H - 4, p->panel);

    /* preview */
    gui_fill(win, x + 12, y + 12, CARD_W - 24, 44, bg);
    gui_fill(win, x + 12, y + 12, CARD_W - 24, 12, edge);
    gui_fill(win, x + 18, y + 17, 22, 3, fg);
    gui_fill(win, x + 18, y + 30, CARD_W - 48, 3, edge);
    gui_fill(win, x + 18, y + 38, CARD_W - 80, 3, edge);

    gui_text(win, x + 12, y + 64, light ? "Light" : "Dark", p->text);
    if (selected) {
        gui_fill(win, x + CARD_W - 24, y + 64, 10, 10, p->accent);
    }
}

static void info_line(struct gui_window *win, int x, int y,
                      const struct info_row *row,
                      const struct gui_palette *p)
{
    gui_text(win, x, y, row->label, p->dim);
    gui_text(win, x + 130, y, row->value, p->text);
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    struct zenku_fb_info fb;
    long fb_fd;
    char res[32];
    char uptime[32];
    int running = 1;
    int dirty = 1;

    (void)argc;
    (void)argv;

    fb_fd = sys_open("/dev/fb0", O_RDONLY);
    memset(&fb, 0, sizeof(fb));
    if (fb_fd < 0 || sys_ioctl((int)fb_fd, ZENKU_FBIO_GET_INFO, &fb) != 0) {
        fb.width = 0;
        fb.height = 0;
    }
    if (fb_fd >= 0) {
        sys_close((int)fb_fd);
    }

    if (gui_connect(&win, SET_BUF_W, SET_BUF_H, SET_WANT_W, SET_WANT_H,
                    ZENKU_WIN_FIXED, "Settings") != 0) {
        return 1;
    }
    g_theme = win.theme;

    while (running) {
        if (dirty) {
            struct gui_palette p;
            struct info_row rows[4];

            gui_palette(g_theme, &p);
            gui_clear(&win, p.bg);

            section(&win, 18, "Appearance", &p);
            theme_card(&win, PAD, 52, 0, &p);
            theme_card(&win, PAD + CARD_W + 12, 52, 1, &p);

            section(&win, 168, "System", &p);
            rows[0].label = "Kernel";
            rows[0].value = "Zenku Thunder";
            rows[1].label = "Compositor";
            rows[1].value = "userland wm";
            rows[2].label = "Display";
            if (fb.width) {
                int n = gui_uint(res, fb.width);
                res[n++] = ' ';
                res[n++] = 'x';
                res[n++] = ' ';
                gui_uint(res + n, fb.height);
            } else {
                strcpy(res, "unknown");
            }
            rows[2].value = res;
            rows[3].label = "Uptime";
            {
                unsigned long secs = sys_getticks() / 100;
                int n = gui_uint(uptime, secs);

                strcpy(uptime + n, " s");
            }
            rows[3].value = uptime;

            for (int i = 0; i < 4; i++) {
                info_line(&win, PAD, 200 + i * 28, &rows[i], &p);
            }

            gui_text(&win, PAD, win.height - 44,
                     "Theme changes apply to every open window.", p.dim);
            gui_text(&win, PAD, win.height - 26,
                     "Documents save to /data when it is writable.", p.dim);

            gui_commit(&win);
            dirty = 0;
        }
        if (gui_wait(&win, &ev, 100) != 0) {
            dirty = 1;
            continue;
        }
        switch (ev.type) {
        case ZENKU_WIN_EV_BUTTON:
            if (ev.value) {
                int dark_x = PAD;
                int light_x = PAD + CARD_W + 12;

                if (ev.y >= 52 && ev.y < 52 + CARD_H) {
                    int want = -1;

                    if (ev.x >= dark_x && ev.x < dark_x + CARD_W) {
                        want = GUI_THEME_DARK;
                    } else if (ev.x >= light_x && ev.x < light_x + CARD_W) {
                        want = GUI_THEME_LIGHT;
                    }
                    if (want >= 0 && want != g_theme) {
                        struct zenku_win_req req;

                        memset(&req, 0, sizeof(req));
                        req.type = ZENKU_WIN_SET_THEME;
                        req.x = want;
                        gui_request(&win, &req);
                    }
                }
            }
            break;
        case ZENKU_WIN_EV_THEME:
            g_theme = ev.value;
            win.theme = ev.value;
            dirty = 1;
            break;
        case ZENKU_WIN_EV_CLOSE:
            running = 0;
            break;
        default:
            break;
        }
    }

    gui_destroy(&win);
    return 0;
}
