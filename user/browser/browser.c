#include <dom/dom.h>
#include <dom/bindings/hubbub/parser.h>
#include <gui.h>
#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "domcss.h"
#include "fetch.h"
#include "layout.h"

/*
 * The Zenku graphical browser.
 *
 * Pipeline: fetch the URL (HTTP/HTTPS), parse it with the Hubbub HTML5 parser
 * into a libdom tree, gather the document's CSS, run the libcss cascade and
 * block/inline layout, then paint the resulting display list into a
 * compositor window.
 *
 * Keys: o open a URL, r reload, space/b and j/k scroll, g/G top/bottom,
 * q/Esc close.
 */

#define WIN_W      820
#define WIN_H      600
#define BUF_W      1000
#define BUF_H      780
#define PAD        8
#define LINE_H     16
#define TOOLBAR_H  28
#define STATUS_H   20

#define RAW_MAX    (512 * 1024)

static struct gui_window g_win;
static char g_url[512];
static char g_input[512];
static int g_input_len;
static int g_editing;
static char g_status[160];
static int g_scroll;

static dom_hubbub_parser *g_parser;
static dom_document *g_doc;
static domcss *g_css;
static struct layout *g_layout;

static char g_raw[RAW_MAX];
static int g_raw_len;

static int body_cols(void)
{
    int w = g_win.width - PAD * 2 - 8;

    if (w < 16 * 8) {
        w = 16 * 8;
    }
    return w;
}

static void set_status(const char *s)
{
    strncpy(g_status, s, sizeof(g_status) - 1);
    g_status[sizeof(g_status) - 1] = '\0';
}

static int content_h(void)
{
    return g_win.height - TOOLBAR_H - STATUS_H;
}

static int max_scroll(void)
{
    int m;

    if (!g_layout) {
        return 0;
    }
    m = layout_height(g_layout) - content_h();
    return m > 0 ? m : 0;
}

/* ---- paint ------------------------------------------------------------- */

static void paint(void)
{
    struct gui_palette p;
    int i;
    int top = TOOLBAR_H;
    int rows_h = content_h();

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

    /* page background */
    gui_fill(&g_win, 0, top, g_win.width, rows_h, 0xffffff);

    /* display list, scrolled and clipped to the content area */
    if (g_layout) {
        for (i = 0; i < layout_count(g_layout); i++) {
            const struct drawop *op = layout_op(g_layout, i);
            int y = op->y - g_scroll + top;

            if (op->kind == DRAW_RECT) {
                int y0 = y;
                int y1 = y + op->h;
                int cy0 = y0 < top ? top : y0;
                int cy1 = y1 > top + rows_h ? top + rows_h : y1;

                if (cy1 > cy0 && op->w > 0) {
                    gui_fill(&g_win, op->x, cy0, op->w, cy1 - cy0, op->color);
                }
            } else {
                if (y + LINE_H < top || y > top + rows_h) {
                    continue;
                }
                if (op->underline) {
                    gui_fill(&g_win, op->x, y + LINE_H - 3, op->w, 1,
                             op->color);
                }
                gui_text_n(&g_win, op->x, y, op->text, (int)strlen(op->text),
                           op->color);
                if (op->bold) {
                    gui_text_n(&g_win, op->x + 1, y, op->text,
                               (int)strlen(op->text), op->color);
                }
            }
        }
    }

    /* scrollbar */
    if (g_layout && layout_height(g_layout) > rows_h) {
        int thumb_h = rows_h * rows_h / layout_height(g_layout);
        int thumb_y = max_scroll() > 0
                          ? rows_h * g_scroll / layout_height(g_layout)
                          : 0;
        int x = g_win.width - 6;

        if (thumb_h < 16) {
            thumb_h = 16;
        }
        gui_fill(&g_win, x, top, 4, rows_h, p.panel_alt);
        gui_fill(&g_win, x, top + thumb_y, 4, thumb_h, p.dim);
    }

    /* status bar */
    gui_fill(&g_win, 0, g_win.height - STATUS_H, g_win.width, STATUS_H,
             p.panel_alt);
    gui_text(&g_win, PAD, g_win.height - STATUS_H + 2, g_status, p.dim);

    gui_commit(&g_win);
}

/* ---- document ---------------------------------------------------------- */

static void collect_styles(dom_node *node, domcss *css)
{
    dom_node *child = NULL;

    dom_node_get_first_child(node, &child);
    while (child) {
        dom_node_type t = DOM_NODE_TYPE_COUNT;
        dom_node *next = NULL;

        dom_node_get_node_type(child, &t);
        if (t == DOM_ELEMENT_NODE) {
            dom_string *name = NULL;

            dom_node_get_local_name(child, &name);
            if (name && dom_string_length(name) == 5 &&
                memcmp(dom_string_data(name), "style", 5) == 0) {
                dom_string *text = NULL;

                dom_node_get_text_content(child, &text);
                if (text) {
                    domcss_add_sheet(css, dom_string_data(text),
                                     dom_string_length(text), g_url);
                    dom_string_unref(text);
                }
            }
            if (name) {
                dom_string_unref(name);
            }
            collect_styles(child, css);
        }
        dom_node_get_next_sibling(child, &next);
        dom_node_unref(child);
        child = next;
    }
}

static void free_page(void)
{
    if (g_layout) {
        layout_free(g_layout);
        g_layout = NULL;
    }
    if (g_css) {
        domcss_destroy(g_css);
        g_css = NULL;
    }
    if (g_parser) {
        dom_hubbub_parser_destroy(g_parser);
        g_parser = NULL;
        g_doc = NULL;
    }
}

static void navigate(const char *url)
{
    struct fetch *f;
    char buf[4096];
    long n;
    int status = 0;
    char st[200];

    strncpy(g_url, url, sizeof(g_url) - 1);
    g_url[sizeof(g_url) - 1] = '\0';

    set_status("Loading...");
    paint();

    g_raw_len = 0;
    g_scroll = 0;
    free_page();

    f = fetch_open(g_url);
    if (!f) {
        set_status("Could not open the URL");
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
    printf("browser: fetched %d bytes, HTTP %d\n", g_raw_len, status);

    /* Parse HTML. */
    {
        dom_hubbub_parser_params params;

        memset(&params, 0, sizeof(params));
        params.enc = "UTF-8";
        params.fix_enc = true;
        if (dom_hubbub_parser_create(&params, &g_parser, &g_doc) !=
            DOM_HUBBUB_OK) {
            set_status("Could not parse the page");
            paint();
            return;
        }
        dom_hubbub_parser_parse_chunk(g_parser, (const uint8_t *)g_raw,
                                      (size_t)g_raw_len);
        dom_hubbub_parser_completed(g_parser);
    }

    /* Cascade + layout. */
    g_css = domcss_create(body_cols(), g_win.height);
    if (!g_css) {
        set_status("Out of memory");
        paint();
        return;
    }
    collect_styles((dom_node *)g_doc, g_css);

    g_layout = layout_new(body_cols(), g_win.height);
    if (!g_layout) {
        set_status("Out of memory");
        paint();
        return;
    }
    layout_document(g_layout, g_doc, g_css);
    printf("browser: laid out %d x %d, %d ops\n", layout_width(g_layout),
           layout_height(g_layout), layout_count(g_layout));

    snprintf(st, sizeof(st), "HTTP %d  -  %d x %d  -  o: open  r: reload",
             status, layout_width(g_layout), layout_height(g_layout));
    set_status(st);
    paint();
}

static void scroll_by(int dy)
{
    g_scroll += dy;
    if (g_scroll < 0) {
        g_scroll = 0;
    }
    if (g_scroll > max_scroll()) {
        g_scroll = max_scroll();
    }
    paint();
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
        free_page();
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
    if (c == ' ') {
        scroll_by(content_h() - LINE_H);
    } else if (c == 'b') {
        scroll_by(-(content_h() - LINE_H));
    } else if (c == 'j') {
        scroll_by(LINE_H);
    } else if (c == 'k') {
        scroll_by(-LINE_H);
    } else if (c == 'g') {
        g_scroll = 0;
        paint();
    } else if (c == 'G') {
        g_scroll = max_scroll();
        paint();
    }
}

int main(long argc, char **argv)
{
    const char *start = argc > 1 ? argv[1] : "https://example.com/";

    if (gui_connect(&g_win, BUF_W, BUF_H, WIN_W, WIN_H, 0, "Browser") != 0) {
        printf("browser: gui_connect failed\n");
        return 1;
    }

    set_status("Starting...");
    navigate(start);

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
            paint();
        } else if (ev.type == ZENKU_WIN_EV_THEME) {
            g_win.theme = ev.value;
            paint();
        } else if (ev.type == ZENKU_WIN_EV_CLOSE) {
            break;
        }
    }

    free_page();
    gui_destroy(&g_win);
    return 0;
}
