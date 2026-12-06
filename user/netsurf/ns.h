/*
 * Zenku NetSurf frontend: shared declarations.
 */

#ifndef ZENKU_NETSURF_NS_H
#define ZENKU_NETSURF_NS_H

#include <stdbool.h>
#include <stddef.h>

#include "utils/errors.h"
#include "netsurf/plotters.h"

/* A 32-bit 0x00RRGGBB surface, used both as a NetSurf bitmap and as the
 * plotter's target. When `pixels` points at a GUI window buffer the surface is
 * the on-screen framebuffer (owner = false). */
struct ns_bitmap {
    int width;
    int height;
    unsigned int *pixels;
    int stride; /* pixels per row; 0 means width */
    bool opaque;
    bool owner; /* free pixels on destroy */
};

static inline int bm_stride(const struct ns_bitmap *bm)
{
    return bm->stride > 0 ? bm->stride : bm->width;
}

extern struct gui_bitmap_table *ns_bitmap_table;
extern struct gui_layout_table *ns_layout_table;
extern struct gui_fetch_table *ns_fetch_table;
extern struct gui_misc_table *ns_misc_table;
extern struct gui_window_table *ns_window_table;
extern struct gui_utf8_table *ns_utf8_table;
extern struct gui_clipboard_table *ns_clipboard_table;
extern struct gui_download_table *ns_download_table;
extern struct gui_search_table *ns_search_table;

/* Scheduler (nsschedule.c) */
nserror ns_schedule(int t, void (*callback)(void *p), void *p);
int ns_schedule_run(void);

/* Synchronous HTTP(S) helper (nsnet.c). Returns 0 on success and hands back a
 * malloc'd body plus the status code and Content-Type. */
int nsnet_fetch(const char *url, unsigned char **data, size_t *len, int *status,
                char *ctype, size_t ctcap);

/* Register the http/https fetchers with NetSurf core (nsfetch.c). */
nserror ns_fetch_register(void);

/* Bind a surface to a GUI window's shared pixels so the plotter draws
 * directly on screen. The surface is strided (width may differ from stride). */
void ns_surface_bind(struct ns_bitmap *bm, unsigned int *pixels, int width,
                     int height, int stride);

/* The plotter used to render a page into a struct ns_bitmap. */
extern const struct plotter_table ns_plotter;

/* Hard clip rectangle (content area) that page redraws cannot escape. */
void ns_plot_set_hard_clip(int x0, int y0, int x1, int y1);
#endif /* ZENKU_NETSURF_NS_H */
