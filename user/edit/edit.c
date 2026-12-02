#include <gui.h>
#include <string.h>
#include <zenku.h>

/*
 * Text Editor: a small append-at-end editor. Ctrl+S saves the buffer through
 * the VFS; the root image is read-only, so documents normally live in /data.
 */

#define EDIT_BUF_W   760
#define EDIT_BUF_H   560
#define EDIT_WANT_W  720
#define EDIT_WANT_H  500
#define EDIT_TEXT_W  8192
#define TOOLBAR_H    44
#define STATUS_H     24
#define CHAR_W       8
#define LINE_H       16
#define PAD          10

static char g_text[EDIT_TEXT_W];
static int g_len;
static char g_path[ZENKU_NAME_MAX];
static int g_has_path;
static int g_dirty;
static int g_theme;
static char g_status[48];
static unsigned long g_status_until;

static void set_status(const char *s)
{
    strncpy(g_status, s, sizeof(g_status) - 1);
    g_status[sizeof(g_status) - 1] = '\0';
    g_status_until = sys_getticks() + 300;
}

static void load_file(const char *path)
{
    long fd;
    long n;

    if (!path || !path[0]) {
        return;
    }
    strncpy(g_path, path, sizeof(g_path) - 1);
    g_has_path = 1;

    fd = sys_open(g_path, O_RDONLY);
    if (fd < 0) {
        set_status("New file");
        return;
    }
    while (g_len < EDIT_TEXT_W - 1) {
        n = sys_read((int)fd, g_text + g_len, (size_t)(EDIT_TEXT_W - 1 - g_len));
        if (n <= 0) {
            break;
        }
        g_len += (int)n;
    }
    sys_close((int)fd);
    g_text[g_len] = '\0';
}

static int save_file(struct gui_window *win)
{
    long fd;
    int written = 0;

    if (!g_has_path) {
        strcpy(g_path, "/data/untitled.txt");
        g_has_path = 1;
    }
    fd = sys_open(g_path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        set_status("Cannot write (read-only?)");
        return -1;
    }
    while (written < g_len) {
        long n = sys_write((int)fd, g_text + written,
                           (size_t)(g_len - written));

        if (n <= 0) {
            sys_close((int)fd);
            set_status("Write failed");
            return -1;
        }
        written += (int)n;
    }
    sys_close((int)fd);
    g_dirty = 0;
    set_status("Saved");
    {
        struct zenku_win_req req;
        const char *base = g_path;

        for (const char *p = g_path; *p; p++) {
            if (*p == '/') {
                base = p + 1;
            }
        }
        memset(&req, 0, sizeof(req));
        req.type = ZENKU_WIN_SET_TITLE;
        strncpy(req.title, base, sizeof(req.title) - 1);
        gui_request(win, &req);
    }
    return 0;
}

static void paint(struct gui_window *win)
{
    struct gui_palette p;
    int cols;
    int rows;
    int line = 0;
    int x = PAD;
    int y;
    int total = 0;
    int first;

    gui_palette(g_theme, &p);
    gui_clear(win, p.bg);

    gui_fill(win, 0, 0, win->width, TOOLBAR_H, p.panel);
    gui_fill(win, 0, TOOLBAR_H - 1, win->width, 1, p.edge);
    gui_text(win, PAD, 14, g_has_path ? g_path : "untitled", p.text);
    gui_text(win, win->width - PAD - 96, 14, "Ctrl+S  Save", p.dim);

    cols = (win->width - PAD * 2) / CHAR_W;
    rows = (win->height - TOOLBAR_H - STATUS_H - 8) / LINE_H;
    if (cols < 8) {
        cols = 8;
    }
    if (rows < 1) {
        rows = 1;
    }

    for (int i = 0; i < g_len; ) {
        int chunk = 0;

        while (i < g_len && g_text[i] != '\n' && chunk < cols) {
            i++;
            chunk++;
        }
        if (i < g_len && g_text[i] == '\n') {
            i++;
        }
        total++;
    }
    if (total < 1) {
        total = 1;
    }
    first = total > rows ? total - rows : 0;

    y = TOOLBAR_H + 8;
    line = 0;
    for (int i = 0; i < g_len; ) {
        int start = i;
        int chunk = 0;

        while (i < g_len && g_text[i] != '\n' && chunk < cols) {
            i++;
            chunk++;
        }
        if (line >= first) {
            gui_text_n(win, x, y + (line - first) * LINE_H, g_text + start,
                       i - start, p.text);
        }
        if (i < g_len && g_text[i] == '\n') {
            i++;
        }
        line++;
    }

    /* cursor at the end of the buffer */
    {
        int cursor_line = total - 1 - first;
        int cursor_col;

        if (g_len == 0) {
            cursor_col = 0;
        } else {
            int start = g_len;

            while (start > 0 && g_text[start - 1] != '\n') {
                start--;
            }
            cursor_col = g_len - start;
            if (cursor_col > cols) {
                cursor_col = cols;
            }
        }
        if (cursor_line >= 0 && cursor_line < rows) {
            gui_fill(win, x + cursor_col * CHAR_W,
                     y + cursor_line * LINE_H + LINE_H - 3, CHAR_W, 2,
                     p.accent_soft);
        }
    }

    gui_fill(win, 0, win->height - STATUS_H, win->width, STATUS_H, p.panel);
    gui_fill(win, 0, win->height - STATUS_H, win->width, 1, p.edge);
    {
        char count[32];
        int n = gui_uint(count, (unsigned long)g_len);

        strcpy(count + n, " chars");
        gui_text(win, PAD, win->height - STATUS_H + 5, count, p.dim);
    }
    if (g_status[0] && sys_getticks() < g_status_until) {
        gui_text(win, win->width - PAD - gui_text_width(g_status),
                 win->height - STATUS_H + 5, g_status, p.dim);
    } else {
        gui_text(win, win->width - PAD - gui_text_width(
                     g_dirty ? "modified" : "saved"),
                 win->height - STATUS_H + 5,
                 g_dirty ? "modified" : "saved", p.dim);
    }
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    int running = 1;
    int dirty = 1;

    if (!argv || argc < 2 || !argv[1] || !argv[1][0]) {
        set_status("No file");
    } else {
        load_file(argv[1]);
    }

    if (gui_connect(&win, EDIT_BUF_W, EDIT_BUF_H, EDIT_WANT_W, EDIT_WANT_H,
                    0, g_has_path ? "Text Editor" : "Text Editor") != 0) {
        return 1;
    }
    g_theme = win.theme;

    while (running) {
        if (dirty) {
            paint(&win);
            gui_commit(&win);
            dirty = 0;
        }
        if (gui_wait(&win, &ev, 100) != 0) {
            if (g_status[0] && sys_getticks() >= g_status_until) {
                dirty = 1;
            }
            continue;
        }
        switch (ev.type) {
        case ZENKU_WIN_EV_KEY:
            if (ev.value == 0) {
                break;
            }
            if (ev.code == 19) { /* Ctrl+S */
                save_file(&win);
                dirty = 1;
            } else if (ev.code == 27) {
                running = 0;
            } else if (ev.code == '\b' || ev.code == 0x7F) {
                if (g_len > 0) {
                    g_len--;
                    g_text[g_len] = '\0';
                    g_dirty = 1;
                    dirty = 1;
                }
            } else if (ev.code == '\n' || ev.code == '\t' ||
                       (ev.code >= 32 && ev.code <= 126)) {
                int want = ev.code == '\t' ? 4 : 1;

                if (g_len + want < EDIT_TEXT_W - 1) {
                    for (int i = 0; i < want; i++) {
                        g_text[g_len++] = ev.code == '\t' ? ' ' : (char)ev.code;
                    }
                    g_text[g_len] = '\0';
                    g_dirty = 1;
                    dirty = 1;
                }
            }
            break;
        case ZENKU_WIN_EV_CONFIGURE:
            if ((int)ev.code > 0 && (int)ev.code <= EDIT_BUF_W) {
                win.width = (int)ev.code;
            }
            if (ev.value > 0 && ev.value <= EDIT_BUF_H) {
                win.height = ev.value;
            }
            dirty = 1;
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
