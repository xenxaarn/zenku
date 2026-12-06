/*
 * Zenku NetSurf frontend: window and misc GUI tables.
 *
 * The window is a headless surface: NetSurf drives layout and asks us to
 * invalidate regions; the frontend's event loop performs the redraw into an
 * offscreen bitmap. This is enough to render a page and capture it.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "netsurf/mouse.h"
#include "netsurf/window.h"
#include "netsurf/misc.h"
#include "netsurf/browser_window.h"
#include "ns.h"

struct gui_window {
    struct browser_window *bw;
    int width;
    int height;
    int scrollx;
    int scrolly;
    int refs;
};

/* Client area the page lays out into (excludes the toolbar/status chrome). */
extern void ns_window_size(int *w, int *h);
/* Ask the main loop to repaint (an invalidate arrived). */
extern void ns_window_dirty(void);

#define NS_WIN_W 800
#define NS_WIN_H 600

static struct gui_window *ns_window_create(struct browser_window *bw,
                                           struct gui_window *existing,
                                           gui_window_create_flags flags)
{
    struct gui_window *g;

    (void)existing;
    (void)flags;
    g = (struct gui_window *)calloc(1, sizeof(*g));
    if (!g) {
        return NULL;
    }
    g->bw = bw;
    ns_window_size(&g->width, &g->height);
    g->refs = 1;
    return g;
}

static void ns_window_destroy(struct gui_window *g)
{
    free(g);
}

static nserror ns_window_invalidate(struct gui_window *g, const struct rect *rect)
{
    (void)g;
    (void)rect;
    ns_window_dirty();
    return NSERROR_OK;
}

static bool ns_window_get_scroll(struct gui_window *g, int *sx, int *sy)
{
    *sx = g->scrollx;
    *sy = g->scrolly;
    return true;
}

static nserror ns_window_set_scroll(struct gui_window *g, const struct rect *rect)
{
    g->scrollx = rect->x0;
    g->scrolly = rect->y0;
    return NSERROR_OK;
}

static nserror ns_window_get_dimensions(struct gui_window *g, int *width, int *height)
{
    *width = g->width;
    *height = g->height;
    return NSERROR_OK;
}

static nserror ns_window_event(struct gui_window *g, enum gui_window_event event)
{
    (void)g;
    (void)event;
    return NSERROR_OK;
}

extern void ns_window_set_title_text(const char *title);

static void ns_window_set_title(struct gui_window *g, const char *title)
{
    (void)g;
    ns_window_set_title_text(title);
}

extern void ns_window_set_url_text(const char *url);

static nserror ns_window_set_url(struct gui_window *g, struct nsurl *url)
{
    (void)g;
    if (url) {
        ns_window_set_url_text(nsurl_access(url));
    }
    return NSERROR_OK;
}

static void ns_window_set_icon(struct gui_window *g, struct hlcache_handle *icon)
{
    (void)g;
    (void)icon;
}

extern void ns_window_set_status_text(const char *text);

static void ns_window_set_status(struct gui_window *g, const char *text)
{
    (void)g;
    ns_window_set_status_text(text);
}

static void ns_window_set_pointer(struct gui_window *g, enum gui_pointer_shape shape)
{
    (void)g;
    (void)shape;
}

static void ns_window_place_caret(struct gui_window *g, int x, int y, int height,
                                  const struct rect *clip)
{
    (void)g;
    (void)x;
    (void)y;
    (void)height;
    (void)clip;
}

static bool ns_window_drag_start(struct gui_window *g, gui_drag_type type,
                                 const struct rect *rect)
{
    (void)g;
    (void)type;
    (void)rect;
    return true;
}

static nserror ns_window_save_link(struct gui_window *g, struct nsurl *url,
                                   const char *title)
{
    (void)g;
    (void)url;
    (void)title;
    return NSERROR_OK;
}

static void ns_window_create_form_select_menu(struct gui_window *g,
                                              struct form_control *control)
{
    (void)g;
    (void)control;
}

static void ns_window_file_gadget_open(struct gui_window *g,
                                       struct hlcache_handle *hl,
                                       struct form_control *gadget)
{
    (void)g;
    (void)hl;
    (void)gadget;
}

static void ns_window_drag_save_object(struct gui_window *g,
                                       struct hlcache_handle *c, gui_save_type type)
{
    (void)g;
    (void)c;
    (void)type;
}

static void ns_window_drag_save_selection(struct gui_window *g, const char *selection)
{
    (void)g;
    (void)selection;
}

static void ns_window_console_log(struct gui_window *g,
                                  browser_window_console_source src,
                                  const char *msg, size_t msglen,
                                  browser_window_console_flags flags)
{
    (void)g;
    (void)src;
    (void)msg;
    (void)msglen;
    (void)flags;
}

static struct gui_window_table window_table = {
    .create = ns_window_create,
    .destroy = ns_window_destroy,
    .invalidate = ns_window_invalidate,
    .get_scroll = ns_window_get_scroll,
    .set_scroll = ns_window_set_scroll,
    .get_dimensions = ns_window_get_dimensions,
    .event = ns_window_event,
    .set_title = ns_window_set_title,
    .set_url = ns_window_set_url,
    .set_icon = ns_window_set_icon,
    .set_status = ns_window_set_status,
    .set_pointer = ns_window_set_pointer,
    .place_caret = ns_window_place_caret,
    .drag_start = ns_window_drag_start,
    .save_link = ns_window_save_link,
    .create_form_select_menu = ns_window_create_form_select_menu,
    .file_gadget_open = ns_window_file_gadget_open,
    .drag_save_object = ns_window_drag_save_object,
    .drag_save_selection = ns_window_drag_save_selection,
    .console_log = ns_window_console_log,
};

struct gui_window_table *ns_window_table = &window_table;

static struct gui_misc_table misc_table = {
    .schedule = ns_schedule,
};

struct gui_misc_table *ns_misc_table = &misc_table;
