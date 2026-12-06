/*
 * Zenku NetSurf frontend: desktop application.
 *
 * Opens a compositor window, drives NetSurf's event loop, and renders the page
 * straight into the window's shared pixel buffer. Supports a URL bar, page
 * scrolling, link clicks, and re-layout on resize.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zenku.h>
#include <gui.h>

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "utils/nsoption.h"
#include "utils/log.h"
#include "netsurf/netsurf.h"
#include "netsurf/misc.h"
#include "netsurf/window.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "netsurf/fetch.h"
#include "netsurf/mouse.h"
#include "netsurf/plotters.h"
#include "netsurf/browser_window.h"
#include "content/fetch.h"
#include "desktop/browser_history.h"
#include "ns.h"

#define WIN_W        820
#define WIN_H        620
#define TOOLBAR_H    30
#define STATUS_H     20
#define CONTENT_W    (WIN_W - 8)      /* leave room for the scrollbar */
#define CONTENT_H    (WIN_H - TOOLBAR_H - STATUS_H - 4)
#define BUTTON_W     28
#define BUTTON_X(i)  (8 + (i) * BUTTON_W)
#define URL_X        (8 + 4 * BUTTON_W + 6)

/* The page is rendered into the window's shared buffer with this stride. The
 * compositor's buffers are created at WIN_W; we ask for more so there is room
 * for a scrollbar. */
#define SURF_W       WIN_W
#define SURF_H       WIN_H

static struct gui_window g_win;
static struct ns_bitmap g_surface;
static struct browser_window *g_bw;
static int g_dirty = 1;
static int g_scroll;
static int g_page_h = CONTENT_H;

static char g_url[512] = "https://example.com/";
static char g_input[512];
static int g_input_len;
static int g_editing;
static char g_status[160];
static nsurl *g_url_obj;


/* ---- exported to nsgui.c ---------------------------------------------- */

void ns_window_size(int *w, int *h)
{
    *w = CONTENT_W;
    *h = CONTENT_H;
}

void ns_window_dirty(void)
{
    g_dirty = 1;
}

/* ---- painting ---------------------------------------------------------- */

static void set_status(const char *s)
{
    strncpy(g_status, s, sizeof(g_status) - 1);
    g_status[sizeof(g_status) - 1] = '\0';
}

static void paint(void)
{
    struct gui_palette p;
    struct redraw_context ctx;
    struct rect clip;
    int max_scroll;

    gui_palette(g_win.theme, &p);
    gui_clear(&g_win, p.bg);

    /* toolbar */
    gui_fill(&g_win, 0, 0, g_win.width, TOOLBAR_H, p.panel);
    gui_fill(&g_win, 0, TOOLBAR_H - 1, g_win.width, 1, p.edge);

    /* navigation buttons: back, forward, reload, home */
    {
        static const char *const glyph[4] = { "<", ">", "R", "H" };
        int ty = (TOOLBAR_H - 16) / 2;

        for (int i = 0; i < 4; i++) {
            gui_fill(&g_win, BUTTON_X(i), 4, BUTTON_W - 4, TOOLBAR_H - 9,
                     p.panel_alt);
            gui_frame(&g_win, BUTTON_X(i), 4, BUTTON_W - 4, TOOLBAR_H - 9,
                      p.edge);
            gui_text(&g_win, BUTTON_X(i) + 8, ty, glyph[i], p.text);
        }
    }

    /* URL field: always an inset white box */
    gui_fill(&g_win, URL_X, 4, g_win.width - URL_X - 8, TOOLBAR_H - 9,
             0xffffff);
    gui_frame(&g_win, URL_X, 4, g_win.width - URL_X - 8, TOOLBAR_H - 9,
              p.edge);
    if (g_editing) {
        char shown[560];

        snprintf(shown, sizeof(shown), "%s_", g_input);
        gui_text(&g_win, URL_X + 4, (TOOLBAR_H - 16) / 2, shown, 0x000000);
    } else {
        gui_text(&g_win, URL_X + 4, (TOOLBAR_H - 16) / 2, g_url, 0x000000);
    }

    /* page area: white paper */
    gui_fill(&g_win, 0, TOOLBAR_H, g_win.width, g_win.height - TOOLBAR_H -
             STATUS_H, 0xffffff);

    /* render the page into the window buffer at the scroll offset */
    if (g_bw) {
        ns_plot_set_hard_clip(0, TOOLBAR_H, g_win.width,
                              g_win.height - STATUS_H);
        ns_surface_bind(&g_surface, g_win.pixels, SURF_W, SURF_H,
                        g_win.stride);
        memset(&ctx, 0, sizeof(ctx));
        ctx.interactive = true;
        ctx.background_images = true;
        ctx.plot = &ns_plotter;
        ctx.priv = &g_surface;
        clip.x0 = 0;
        clip.y0 = 0;
        clip.x1 = SURF_W;
        clip.y1 = SURF_H;
        browser_window_redraw(g_bw, 0, TOOLBAR_H - g_scroll, &clip, &ctx);
        g_surface.pixels = NULL;
    }

    /* scrollbar */
    max_scroll = g_page_h - CONTENT_H;
    if (max_scroll > 0) {
        int track_h = g_win.height - TOOLBAR_H - STATUS_H;
        int thumb_h = track_h * CONTENT_H / g_page_h;
        int thumb_y = track_h * g_scroll / g_page_h;
        int x = g_win.width - 6;

        if (thumb_h < 16) {
            thumb_h = 16;
        }
        if (thumb_y + thumb_h > track_h) {
            thumb_y = track_h - thumb_h;
        }
        gui_fill(&g_win, x, TOOLBAR_H, 4, track_h, p.panel_alt);
        gui_fill(&g_win, x, TOOLBAR_H + thumb_y, 4, thumb_h, p.dim);
    }

    /* status bar */
    gui_fill(&g_win, 0, g_win.height - STATUS_H, g_win.width, STATUS_H,
             p.panel_alt);
    gui_text(&g_win, 8, g_win.height - STATUS_H + 2, g_status, p.dim);

    gui_commit(&g_win);
    g_dirty = 0;
}

/* ---- window callbacks from NetSurf (nsgui.c) -------------------------- */

void ns_window_set_title_text(const char *title)
{
    if (title && title[0]) {
        struct zenku_win_req req;

        memset(&req, 0, sizeof(req));
        req.type = ZENKU_WIN_SET_TITLE;
        strncpy(req.title, title, sizeof(req.title) - 1);
        gui_request(&g_win, &req);
        strncpy(g_status, title, sizeof(g_status) - 1);
        g_status[sizeof(g_status) - 1] = '\0';
        g_dirty = 1;
    }
}

void ns_window_set_url_text(const char *url)
{
    if (url && url[0]) {
        strncpy(g_url, url, sizeof(g_url) - 1);
        g_url[sizeof(g_url) - 1] = '\0';
        g_dirty = 1;
    }
}

void ns_window_set_status_text(const char *text)
{
    if (text && text[0]) {
        strncpy(g_status, text, sizeof(g_status) - 1);
        g_status[sizeof(g_status) - 1] = '\0';
        g_dirty = 1;
    }
}

/* ---- navigation -------------------------------------------------------- */

static void navigate(const char *urlstr)
{
    nsurl *url = NULL;

    if (!urlstr || !urlstr[0]) {
        urlstr = "about:blank";
    }
    if (nsurl_create(urlstr, &url) != NSERROR_OK) {
        set_status("Bad URL");
        return;
    }
    if (g_bw == NULL) {
        if (browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, &g_bw)
            != NSERROR_OK) {
            nsurl_unref(url);
            set_status("Window create failed");
            return;
        }
    } else {
        browser_window_navigate(g_bw, url, NULL,
                                BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
    }
    nsurl_unref(url);

    if (g_url_obj) {
        nsurl_unref(g_url_obj);
    }
    g_url_obj = NULL;
    nsurl_create(urlstr, &g_url_obj);
    strncpy(g_url, urlstr, sizeof(g_url) - 1);
    g_url[sizeof(g_url) - 1] = '\0';
    g_scroll = 0;
    set_status("Loading...");
    g_dirty = 1;
}

/* ---- input ------------------------------------------------------------- */

static void adjust_scroll(int dy)
{
    int max = g_page_h - CONTENT_H;

    if (max < 0) {
        max = 0;
    }
    g_scroll += dy;
    if (g_scroll < 0) {
        g_scroll = 0;
    }
    if (g_scroll > max) {
        g_scroll = max;
    }
    g_dirty = 1;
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
                g_dirty = 1;
            }
        } else if (c == 8 || c == 0x7f) {
            if (g_input_len > 0) {
                g_input[--g_input_len] = '\0';
            }
            g_dirty = 1;
        } else if (c == 27) {
            g_editing = 0;
            g_dirty = 1;
        } else if (c >= 32 && c <= 126 &&
                   g_input_len < (int)sizeof(g_input) - 1) {
            g_input[g_input_len++] = c;
            g_input[g_input_len] = '\0';
            g_dirty = 1;
        }
        return;
    }

    if (c == 'q') {
        return; /* window close handled by the close button */
    } else if (c == 'o') {
        g_editing = 1;
        strncpy(g_input, g_url, sizeof(g_input) - 1);
        g_input[sizeof(g_input) - 1] = '\0';
        g_input_len = (int)strlen(g_input);
        g_dirty = 1;
    } else if (c == 'r') {
        if (g_bw) {
            browser_window_reload(g_bw, true);
            set_status("Reloading...");
            g_dirty = 1;
        }
    } else if (c == 'j' || c == 2) {
        adjust_scroll(CONTENT_H / 2);
    } else if (c == 'k' || c == 6) {
        adjust_scroll(-CONTENT_H / 2);
    }
}

static void go_back(void)
{
    if (g_bw && browser_window_history_back(g_bw, false) == NSERROR_OK) {
        set_status("Back");
        g_scroll = 0;
        g_dirty = 1;
    }
}

static void go_forward(void)
{
    if (g_bw && browser_window_history_forward(g_bw, false) == NSERROR_OK) {
        set_status("Forward");
        g_scroll = 0;
        g_dirty = 1;
    }
}

static void go_home(void)
{
    navigate("https://example.com/");
}

static void start_edit(void)
{
    g_editing = 1;
    strncpy(g_input, g_url, sizeof(g_input) - 1);
    g_input[sizeof(g_input) - 1] = '\0';
    g_input_len = (int)strlen(g_input);
    g_dirty = 1;
}

static void on_button(int x, int y, int down)
{
    if (!down) {
        return;
    }
    if (g_editing) {
        if (y < TOOLBAR_H) {
            return;
        }
        g_editing = 0;
        g_dirty = 1;
    }
    if (y < TOOLBAR_H) {
        if (x >= BUTTON_X(0) && x < BUTTON_X(0) + BUTTON_W) {
            go_back();
        } else if (x >= BUTTON_X(1) && x < BUTTON_X(1) + BUTTON_W) {
            go_forward();
        } else if (x >= BUTTON_X(2) && x < BUTTON_X(2) + BUTTON_W) {
            if (g_bw) {
                browser_window_reload(g_bw, true);
                set_status("Reloading...");
                g_dirty = 1;
            }
        } else if (x >= BUTTON_X(3) && x < BUTTON_X(3) + BUTTON_W) {
            go_home();
        } else if (x >= URL_X) {
            start_edit();
        }
        return;
    }
    if (g_bw) {
        browser_window_mouse_click(g_bw, BROWSER_MOUSE_PRESS_1 |
                                   BROWSER_MOUSE_CLICK_1,
                                   x, y - TOOLBAR_H + g_scroll);
        g_dirty = 1;
    }
}

/* ---- main loop --------------------------------------------------------- */

static nserror ns_set_defaults(struct nsoption_s *defaults)
{
    (void)defaults;
    return NSERROR_OK;
}

static int pending_callbacks(void)
{
    return ns_schedule_run();
}



/* ---- headless fallback -------------------------------------------------- */

/* Used when no compositor is available (e.g. run from the console): load the
 * page, then render it into an offscreen surface and write a PPM. */
static int run_headless(struct netsurf_table *table, const char *start)
{
    nsurl *url = NULL;
    struct browser_window *bw = NULL;
    struct ns_bitmap *surface;
    int w = CONTENT_W;
    int h = CONTENT_H;
    FILE *f;

    if (netsurf_register(table) != NSERROR_OK) {
        printf("netsurf: register failed\n");
        return 1;
    }
    if (netsurf_init(NULL) != NSERROR_OK) {
        printf("netsurf: init failed\n");
        return 1;
    }
    ns_fetch_register();

    printf("netsurf: loading %s\n", start);
    if (nsurl_create(start, &url) != NSERROR_OK) {
        netsurf_exit();
        return 1;
    }
    if (browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, &bw) !=
        NSERROR_OK) {
        nsurl_unref(url);
        netsurf_exit();
        return 1;
    }
    nsurl_unref(url);

    for (int iter = 0; iter < 4000; iter++) {
        if (browser_window_has_content(bw) && browser_window_redraw_ready(bw)) {
            break;
        }
        {
            int t = ns_schedule_run();
            fd_set rf, wf, ef;
            int maxfd = -1;

            fetch_fdset(&rf, &wf, &ef, &maxfd);
            if (t < 0) {
                t = 50;
            }
            if (t > 0) {
                sys_sleep_ms((unsigned long)(t > 200 ? 200 : t));
            }
        }
    }
    printf("netsurf: content %s\n",
           browser_window_has_content(bw) ? "loaded" : "NOT loaded");

    if (browser_window_get_extents(bw, false, &w, &h) != NSERROR_OK ||
        w < 1 || h < 1) {
        w = CONTENT_W;
        h = CONTENT_H;
    }
    printf("netsurf: page extents %dx%d\n", w, h);

    surface = (struct ns_bitmap *)ns_bitmap_table->create(w, h, BITMAP_OPAQUE);
    if (surface) {
        struct redraw_context ctx;
        struct rect clip;

        memset(&ctx, 0, sizeof(ctx));
        ctx.interactive = false;
        ctx.background_images = true;
        ctx.plot = &ns_plotter;
        ctx.priv = surface;
        ns_plot_set_hard_clip(0, 0, w, h);
        clip.x0 = 0;
        clip.y0 = 0;
        clip.x1 = w;
        clip.y1 = h;
        browser_window_redraw(bw, 0, 0, &clip, &ctx);

        f = fopen("/data/netsurf.ppm", "wb");
        if (f) {
            unsigned char *row = (unsigned char *)malloc((size_t)w * 3);

            fprintf(f, "P6\n%d %d\n255\n", w, h);
            if (row) {
                for (int y = 0; y < h; y++) {
                    for (int x = 0; x < w; x++) {
                        unsigned int p = surface->pixels[
                            (size_t)y * bm_stride(surface) + x];

                        row[x * 3 + 0] = (unsigned char)((p >> 16) & 0xff);
                        row[x * 3 + 1] = (unsigned char)((p >> 8) & 0xff);
                        row[x * 3 + 2] = (unsigned char)(p & 0xff);
                    }
                    fwrite(row, 1, (size_t)w * 3, f);
                }
                free(row);
            }
            fclose(f);
            printf("netsurf: wrote /data/netsurf.ppm (%dx%d)\n", w, h);
        }
        ns_bitmap_table->destroy(surface);
    }

    browser_window_destroy(bw);
    netsurf_exit();
    return 0;
}

int main(long argc, char **argv)
{
    struct netsurf_table table;
    const char *start = argc > 1 ? argv[1] : g_url;

    memset(&table, 0, sizeof(table));
    table.misc = ns_misc_table;
    table.window = ns_window_table;
    table.fetch = ns_fetch_table;
    table.bitmap = ns_bitmap_table;
    table.layout = ns_layout_table;

    nslog_init(NULL, (int *)&argc, argv);
    if (nsoption_init(ns_set_defaults, &nsoptions, &nsoptions_default)
        != NSERROR_OK) {
        return 1;
    }

    if (gui_connect(&g_win, WIN_W, WIN_H + 2, WIN_W, WIN_H, 0, "Browser")
        != 0) {
        /* No compositor: render the page offscreen instead. */
        return run_headless(&table, start);
    }

    if (netsurf_register(&table) != NSERROR_OK) {
        return 1;
    }
    if (netsurf_init(NULL) != NSERROR_OK) {
        return 1;
    }
    ns_fetch_register();

    set_status("Starting...");
    navigate(start);
    paint();

    for (;;) {
        struct zenku_win_event ev;
        int waited = 0;
        int timeout;
        long t;

        /* Run due callbacks; repaint if the page changed. */
        t = pending_callbacks();
        if (g_dirty) {
            paint();
        }

        /* If NetSurf has more work queued, poll quickly; otherwise wait on
         * input for up to the time to the next callback. */
        timeout = 50;
        if (t > 0) {
            timeout = t < timeout ? t : timeout;
        }

        if (gui_wait(&g_win, &ev, timeout) != 0) {
            continue;
        }
        waited = 1;
        if (ev.type == ZENKU_WIN_EV_KEY && ev.value) {
            on_key(ev.code);
        } else if (ev.type == ZENKU_WIN_EV_BUTTON) {
            on_button(ev.x, ev.y, (int)ev.value);
        } else if (ev.type == ZENKU_WIN_EV_POINTER) {
            if (g_bw) {
                browser_window_mouse_track(g_bw, BROWSER_MOUSE_HOVER, ev.x,
                                           ev.y - TOOLBAR_H + g_scroll);
            }
        } else if (ev.type == ZENKU_WIN_EV_CONFIGURE) {
            if ((int)ev.code > 0) {
                g_win.width = (int)ev.code;
            }
            if (ev.value > 0) {
                g_win.height = ev.value;
            }
            g_dirty = 1;
        } else if (ev.type == ZENKU_WIN_EV_THEME) {
            g_win.theme = ev.value;
            g_dirty = 1;
        } else if (ev.type == ZENKU_WIN_EV_CLOSE) {
            break;
        }
        (void)waited;

        /* Keep the page extent current so scrolling has a bound. */
        if (g_bw) {
            int pw = CONTENT_W;
            int ph = CONTENT_H;

            if (browser_window_get_extents(g_bw, false, &pw, &ph) ==
                NSERROR_OK && ph > 0) {
                if (ph != g_page_h) {
                    g_page_h = ph;
                    g_dirty = 1;
                }
            }
        }
    }

    if (g_bw) {
        browser_window_destroy(g_bw);
    }
    netsurf_exit();
    gui_destroy(&g_win);
    return 0;
}
