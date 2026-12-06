#include <gui.h>
#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"
#include "htmltext.h"

/*
 * A graphical browser window for the Zenku desktop.
 *
 * It fetches a page over HTTP/HTTPS, renders it to wrapped text, and shows it
 * in a compositor window with a toolbar and a scrollbar. Keys:
 *
 *   o          edit the URL (Enter loads, Esc cancels)
 *   r          reload
 *   1..9       follow that numbered link
 *   space / b  scroll down / up a page
 *   j / k      scroll down / up a line
 *   g / G      top / bottom
 *   q / Esc    close
 *
 * Rendering and fetching are shared with the terminal `browse` command; this
 * is the desktop face of the same engine.
 */

#define WIN_W        820
#define WIN_H        600
#define BUF_W        1000
#define BUF_H        780
#define PAD          8
#define LINE_H       16
#define CHAR_W       8
#define TOOLBAR_H    30
#define STATUS_H     20

#define RAW_MAX      (256 * 1024)
#define ARENA_MAX    (384 * 1024)
#define MAX_LINES    8192

struct render_line {
    unsigned int off;
    unsigned short len;
    unsigned char style;
};

static struct gui_window g_win;
static struct htmltext *g_html;

static char g_raw[RAW_MAX];
static int g_raw_len;

static char g_arena[ARENA_MAX];
static int g_arena_len;
static struct render_line g_lines[MAX_LINES];
static int g_line_count;
static int g_scroll;

static char g_url[512];
static char g_input[512];
static int g_input_len;
static int g_editing;
static char g_status[128];

static void store_line(void *ctx, const char *line, int len, int style)
{
    int off;

    (void)ctx;
    if (g_line_count >= MAX_LINES) {
        return;
    }
    if (len < 0) {
        len = 0;
    }
    if (g_arena_len + len + 1 > ARENA_MAX) {
        return;
    }
    off = g_arena_len;
    memcpy(g_arena + off, line, (size_t)len);
    g_arena[off + len] = '\0';
    g_arena_len += len + 1;

    g_lines[g_line_count].off = (unsigned int)off;
    g_lines[g_line_count].len = (unsigned short)len;
    g_lines[g_line_count].style = (unsigned char)style;
    g_line_count++;
}

static int body_cols(void)
{
    int w = g_win.width - PAD * 2 - 8;

    if (w < 16 * CHAR_W) {
        w = 16 * CHAR_W;
    }
    return w / CHAR_W;
}

static int body_rows(void)
{
    int h = g_win.height - TOOLBAR_H - STATUS_H - PAD;

    if (h < LINE_H) {
        h = LINE_H;
    }
    return h / LINE_H;
}

static int max_scroll(void)
{
    int m = g_line_count - body_rows();

    return m > 0 ? m : 0;
}

static void rerender(void)
{
    g_arena_len = 0;
    g_line_count = 0;
    htmltext_reset(g_html, body_cols());
    if (g_raw_len > 0) {
        htmltext_feed(g_html, g_raw, g_raw_len);
    }
    htmltext_finish(g_html);
    if (g_scroll > max_scroll()) {
        g_scroll = max_scroll();
    }
}

static void paint(void)
{
    struct gui_palette p;
    int rows = body_rows();
    int i;

    gui_palette(g_win.theme, &p);
    gui_clear(&g_win, p.bg);

    /* toolbar */
    gui_fill(&g_win, 0, 0, g_win.width, TOOLBAR_H, p.panel);
    gui_fill(&g_win, 0, TOOLBAR_H - 1, g_win.width, 1, p.edge);
    if (g_editing) {
        char shown[560];

        snprintf(shown, sizeof(shown), "> %s_", g_input);
        gui_text(&g_win, PAD, (TOOLBAR_H - 16) / 2, shown, p.accent);
    } else {
        gui_text(&g_win, PAD, (TOOLBAR_H - 16) / 2, g_url, p.text);
    }

    /* body */
    for (i = 0; i < rows; i++) {
        int li = g_scroll + i;
        struct render_line *rl;
        unsigned int color;

        if (li >= g_line_count) {
            break;
        }
        rl = &g_lines[li];
        color = rl->style == HTML_STYLE_HEADING ? p.accent : p.text;
        gui_text_n(&g_win, PAD, TOOLBAR_H + PAD + i * LINE_H,
                   g_arena + rl->off, rl->len, color);
    }

    /* scrollbar */
    if (g_line_count > rows) {
        int track_h = rows * LINE_H;
        int thumb_h = track_h * rows / g_line_count;
        int thumb_y = max_scroll() > 0
                          ? track_h * g_scroll / g_line_count
                          : 0;
        int x = g_win.width - 6;

        if (thumb_h < 16) {
            thumb_h = 16;
        }
        gui_fill(&g_win, x, TOOLBAR_H + PAD, 4, track_h, p.panel_alt);
        gui_fill(&g_win, x, TOOLBAR_H + PAD + thumb_y, 4, thumb_h, p.dim);
    }

    /* status bar */
    gui_fill(&g_win, 0, g_win.height - STATUS_H, g_win.width, STATUS_H,
             p.panel_alt);
    gui_text(&g_win, PAD, g_win.height - STATUS_H + 2, g_status, p.dim);

    gui_commit(&g_win);
}

static void set_status(const char *s)
{
    strncpy(g_status, s, sizeof(g_status) - 1);
    g_status[sizeof(g_status) - 1] = '\0';
}

static void navigate(const char *url)
{
    struct fetch *f;
    char buf[4096];
    long n;
    int status;

    strncpy(g_url, url, sizeof(g_url) - 1);
    g_url[sizeof(g_url) - 1] = '\0';

    set_status("Loading...");
    paint();

    g_raw_len = 0;
    g_scroll = 0;

    f = fetch_open(g_url);
    if (!f) {
        set_status("Could not open the URL");
        rerender();
        paint();
        return;
    }
    strncpy(g_url, fetch_url(f), sizeof(g_url) - 1);
    g_url[sizeof(g_url) - 1] = '\0';

    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        if (g_raw_len + n > RAW_MAX - 1) {
            n = RAW_MAX - 1 - g_raw_len;
        }
        if (n <= 0) {
            break;
        }
        memcpy(g_raw + g_raw_len, buf, (size_t)n);
        g_raw_len += (int)n;
    }
    status = fetch_status(f);
    fetch_close(f);

    rerender();
    {
        char st[128];

        snprintf(st, sizeof(st), "HTTP %d  -  %d lines  -  o: open  r: reload",
                 status, g_line_count);
        set_status(st);
    }
    paint();
}

static void follow_link(int index)
{
    const char *href;
    char abs[1024];

    if (index < 1 || index > htmltext_link_count(g_html)) {
        set_status("No such link");
        paint();
        return;
    }
    href = htmltext_link(g_html, index - 1);
    fetch_resolve(g_url, href, abs, sizeof(abs));
    navigate(abs);
}

static void on_key(unsigned int code)
{
    char c = (char)code;

    if (g_editing) {
        if (c == '\n') {
            g_editing = 0;
            if (g_input_len > 0) {
                navigate(g_input);
            } else {
                paint();
            }
        } else if (c == 8 || c == 0x7F) {
            if (g_input_len > 0) {
                g_input[--g_input_len] = '\0';
            }
            paint();
        } else if (c == 27) {
            g_editing = 0;
            paint();
        } else if (c >= 32 && c <= 126 &&
                   g_input_len < (int)sizeof(g_input) - 1) {
            g_input[g_input_len++] = c;
            g_input[g_input_len] = '\0';
            paint();
        }
        return;
    }

    if (c == 'q' || c == 27) {
        gui_destroy(&g_win);
        sys_exit(0);
    }
    if (c == 'o') {
        g_editing = 1;
        strncpy(g_input, g_url, sizeof(g_input) - 1);
        g_input[sizeof(g_input) - 1] = '\0';
        g_input_len = (int)strlen(g_input);
        paint();
        return;
    }
    if (c == 'r') {
        navigate(g_url);
        return;
    }
    if (c >= '1' && c <= '9') {
        follow_link(c - '0');
        return;
    }
    if (c == ' ' || c == 'b' || c == 'j' || c == 'k' || c == 'g' || c == 'G') {
        int rows = body_rows();

        if (c == ' ') {
            g_scroll += rows - 1;
        } else if (c == 'b') {
            g_scroll -= rows - 1;
        } else if (c == 'j') {
            g_scroll += 1;
        } else if (c == 'k') {
            g_scroll -= 1;
        } else if (c == 'g') {
            g_scroll = 0;
        } else {
            g_scroll = max_scroll();
        }
        if (g_scroll < 0) {
            g_scroll = 0;
        }
        if (g_scroll > max_scroll()) {
            g_scroll = max_scroll();
        }
        paint();
        return;
    }
}

int main(long argc, char **argv)
{
    const char *start = argc > 1 ? argv[1] : "https://example.com/";
    int last_cols = 0;

    if (gui_connect(&g_win, BUF_W, BUF_H, WIN_W, WIN_H, 0, "Browser") != 0) {
        return 1;
    }
    g_html = htmltext_new(body_cols(), store_line, NULL);
    if (!g_html) {
        gui_destroy(&g_win);
        return 1;
    }

    set_status("Starting...");
    navigate(start);
    last_cols = body_cols();

    for (;;) {
        struct zenku_win_event ev;

        if (gui_wait(&g_win, &ev, 200) != 0) {
            continue;
        }
        if (ev.type == ZENKU_WIN_EV_KEY && ev.value) {
            on_key(ev.code);
        } else if (ev.type == ZENKU_WIN_EV_CONFIGURE) {
            if ((int)ev.code > 0) {
                g_win.width = (int)ev.code;
            }
            if (ev.value > 0) {
                g_win.height = ev.value;
            }
            if (body_cols() != last_cols) {
                last_cols = body_cols();
                rerender();
            }
            paint();
        } else if (ev.type == ZENKU_WIN_EV_THEME) {
            g_win.theme = ev.value;
            paint();
        } else if (ev.type == ZENKU_WIN_EV_CLOSE) {
            break;
        }
    }

    gui_destroy(&g_win);
    return 0;
}
