#include <gui.h>
#include <string.h>
#include <zenku.h>

/*
 * Files: a small directory browser. Clicking a folder descends into it,
 * clicking a file asks the compositor to open it in the text editor.
 */

#define FILES_BUF_W  760
#define FILES_BUF_H  560
#define FILES_WANT_W 660
#define FILES_WANT_H 470

#define TOOLBAR_H 44
#define LIST_Y    52
#define ROW_H     24
#define PAD       10
#define MAX_ENTRIES 128

struct entry {
    char name[ZENKU_NAME_MAX];
    unsigned char type;
};

static struct entry g_entries[MAX_ENTRIES];
static int g_count;
static int g_sel;
static int g_top;
static char g_path[ZENKU_NAME_MAX];
static int g_theme;

static void join_path(char *out, size_t cap, const char *dir, const char *name)
{
    size_t len = strlen(dir);

    if (len == 0 || (len == 1 && dir[0] == '/')) {
        strcpy(out, "/");
        len = 1;
    } else {
        strcpy(out, dir);
    }
    if (len + 1 < cap) {
        if (out[len - 1] != '/') {
            out[len++] = '/';
            out[len] = '\0';
        }
        strncat(out, name, cap - len - 1);
    }
}

static void parent_path(char *out, size_t cap)
{
    size_t len = strlen(g_path);
    size_t i;

    if (len <= 1) {
        strcpy(out, "/");
        return;
    }
    for (i = len - 1; i > 0; i--) {
        if (g_path[i] == '/') {
            break;
        }
    }
    if (i == 0) {
        strcpy(out, "/");
        return;
    }
    if (i >= cap) {
        i = cap - 1;
    }
    memcpy(out, g_path, i);
    out[i] = '\0';
}

static int entry_cmp(const struct entry *a, const struct entry *b)
{
    int adir = a->type == 2;
    int bdir = b->type == 2;

    if (adir != bdir) {
        return adir ? -1 : 1;
    }
    return strcmp(a->name, b->name);
}

static void sort_entries(void)
{
    for (int i = 1; i < g_count; i++) {
        struct entry key = g_entries[i];
        int j = i - 1;

        while (j >= 0 && entry_cmp(&g_entries[j], &key) > 0) {
            g_entries[j + 1] = g_entries[j];
            j--;
        }
        g_entries[j + 1] = key;
    }
}

static void load_dir(const char *path)
{
    struct zenku_dirent de;

    g_count = 0;
    g_sel = 0;
    g_top = 0;
    if (strlen(path) >= sizeof(g_path)) {
        return;
    }
    strcpy(g_path, path);

    for (unsigned int index = 0; index < 512; index++) {
        if (sys_readdir(g_path, index, &de) != 0) {
            break;
        }
        if (de.name_len == 0) {
            continue;
        }
        if (strcmp(de.name, ".") == 0 || strcmp(de.name, "..") == 0) {
            continue;
        }
        if (g_count >= MAX_ENTRIES) {
            break;
        }
        {
            struct entry *e = &g_entries[g_count++];

            memset(e, 0, sizeof(*e));
            strncpy(e->name, de.name, sizeof(e->name) - 1);
            e->type = de.type;
        }
    }
    sort_entries();
}

static void open_with_window(struct gui_window *win, int index)
{
    char next[ZENKU_NAME_MAX];

    if (index < 0 || index >= g_count) {
        return;
    }
    join_path(next, sizeof(next), g_path, g_entries[index].name);
    if (g_entries[index].type == 2) {
        load_dir(next);
        return;
    }
    {
        struct zenku_win_req req;
        char line[ZENKU_WIN_TITLE];

        memset(&req, 0, sizeof(req));
        req.type = ZENKU_WIN_LAUNCH;
        strcpy(line, "/bin/edit ");
        strncat(line, next, sizeof(line) - strlen(line) - 1);
        memcpy(req.title, line, sizeof(req.title) - 1);
        gui_request(win, &req);
    }
}

static void paint(struct gui_window *win)
{
    struct gui_palette p;
    int visible;
    int rows;
    int max_top;

    gui_palette(g_theme, &p);
    gui_clear(win, p.bg);

    /* toolbar */
    gui_fill(win, 0, 0, win->width, TOOLBAR_H, p.panel);
    gui_fill(win, 0, TOOLBAR_H - 1, win->width, 1, p.edge);

    gui_fill(win, PAD, 8, 64, 28, p.panel_alt);
    gui_frame(win, PAD, 8, 64, 28, p.edge);
    gui_text(win, PAD + 18, 14, "Up", p.text);

    gui_text_n(win, PAD + 80, 14, g_path, (win->width - PAD * 2 - 80) / 8,
               p.dim);

    rows = (win->height - LIST_Y - 26) / ROW_H;
    if (rows < 1) {
        rows = 1;
    }
    visible = rows;
    max_top = g_count > visible ? g_count - visible : 0;
    if (g_top > max_top) {
        g_top = max_top;
    }
    if (g_top < 0) {
        g_top = 0;
    }

    for (int i = 0; i < visible; i++) {
        int index = g_top + i;
        int y = LIST_Y + i * ROW_H;

        if (index >= g_count) {
            break;
        }
        if (index == g_sel) {
            gui_fill(win, 6, y, win->width - 12, ROW_H, p.selection);
        }
        if (g_entries[index].type == 2) {
            gui_fill(win, PAD + 2, y + 7, 10, 8, p.accent);
            gui_fill(win, PAD + 4, y + 5, 8, 8, p.accent);
        } else {
            gui_fill(win, PAD + 3, y + 5, 8, 12, p.dim);
            gui_fill(win, PAD + 5, y + 7, 4, 2, p.bg);
        }
        gui_text_n(win, PAD + 24, y + 4, g_entries[index].name,
                   (win->width - PAD * 2 - 28) / 8, p.text);
    }

    /* status line */
    {
        char count[24];
        int n = 0;

        n = gui_uint(count, (unsigned long)g_count);
        strcpy(count + n, " items");
        gui_fill(win, 0, win->height - 22, win->width, 22, p.panel);
        gui_text(win, PAD, win->height - 18, count, p.dim);
        gui_text(win, win->width - PAD - 200, win->height - 18,
                 "Enter open   Ctrl+D delete   Ctrl+N new", p.dim);
    }
}

static void ensure_visible(struct gui_window *win)
{
    int rows = (win->height - LIST_Y - 26) / ROW_H;

    if (rows < 1) {
        rows = 1;
    }
    if (g_sel < g_top) {
        g_top = g_sel;
    } else if (g_sel >= g_top + rows) {
        g_top = g_sel - rows + 1;
    }
}

static void delete_selected(void)
{
    char path[ZENKU_NAME_MAX];

    if (g_sel < 0 || g_sel >= g_count) {
        return;
    }
    join_path(path, sizeof(path), g_path, g_entries[g_sel].name);
    if (g_entries[g_sel].type == 2) {
        sys_rmdir(path);
    } else {
        sys_unlink(path);
    }
    load_dir(g_path);
}

static void new_folder(void)
{
    char path[ZENKU_NAME_MAX];

    join_path(path, sizeof(path), g_path, "newfolder");
    sys_mkdir(path, 0755);
    load_dir(g_path);
}

int main(long argc, char **argv)
{
    struct gui_window win;
    struct zenku_win_event ev;
    int running = 1;
    int dirty = 1;

    (void)argc;
    (void)argv;

    if (gui_connect(&win, FILES_BUF_W, FILES_BUF_H, FILES_WANT_W, FILES_WANT_H,
                    0, "Files") != 0) {
        return 1;
    }
    g_theme = win.theme;
    load_dir("/");

    while (running) {
        if (dirty) {
            paint(&win);
            gui_commit(&win);
            dirty = 0;
        }
        if (gui_wait(&win, &ev, 100) != 0) {
            continue;
        }
        switch (ev.type) {
        case ZENKU_WIN_EV_BUTTON:
            if (ev.value) {
                if (ev.y >= 8 && ev.y < 36 && ev.x >= PAD && ev.x < PAD + 64) {
                    char up[ZENKU_NAME_MAX];

                    parent_path(up, sizeof(up));
                    load_dir(up);
                    dirty = 1;
                } else if (ev.y >= LIST_Y) {
                    int index = g_top + (ev.y - LIST_Y) / ROW_H;

                    if (index >= 0 && index < g_count) {
                        g_sel = index;
                        dirty = 1;
                        open_with_window(&win, index);
                    }
                }
            }
            break;
        case ZENKU_WIN_EV_KEY:
            if (ev.value == 0) {
                break;
            }
            if (ev.code == 0x04) {          /* Ctrl+D: delete */
                delete_selected();
                dirty = 1;
            } else if (ev.code == 0x0E) {   /* Ctrl+N: new folder */
                new_folder();
                dirty = 1;
            } else if (ev.code == 27) {
                running = 0;
            } else if (ev.code == '\n') {
                open_with_window(&win, g_sel);
            } else if (ev.code == 0x7F || ev.code == '\b') {
                char up[ZENKU_NAME_MAX];

                parent_path(up, sizeof(up));
                load_dir(up);
            } else if (ev.code >= 'a' && ev.code <= 'z') {
                int next = g_sel;

                for (int i = 0; i < g_count; i++) {
                    int at = (g_sel + 1 + i) % g_count;
                    char c = g_entries[at].name[0];

                    if (c >= 'A' && c <= 'Z') {
                        c = (char)(c - 'A' + 'a');
                    }
                    if (c == (char)ev.code) {
                        next = at;
                        break;
                    }
                }
                g_sel = next;
                ensure_visible(&win);
                dirty = 1;
            } else if (ev.code >= 'A' && ev.code <= 'Z') {
                int next = g_sel;

                for (int i = 0; i < g_count; i++) {
                    int at = (g_sel + 1 + i) % g_count;
                    char c = g_entries[at].name[0];

                    if (c >= 'A' && c <= 'Z') {
                        c = (char)(c - 'A' + 'a');
                    }
                    if (c == (char)(ev.code - 'A' + 'a')) {
                        next = at;
                        break;
                    }
                }
                g_sel = next;
                ensure_visible(&win);
                dirty = 1;
            }
            break;
        case ZENKU_WIN_EV_CONFIGURE:
            if ((int)ev.code > 0 && (int)ev.code <= FILES_BUF_W) {
                win.width = (int)ev.code;
            }
            if (ev.value > 0 && ev.value <= FILES_BUF_H) {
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
