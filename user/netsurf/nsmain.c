/*
 * Zenku NetSurf frontend: entry point.
 *
 * Registers the GUI tables, initialises NetSurf core, navigates to a URL,
 * pumps the event loop until the page is laid out, then renders it into an
 * offscreen bitmap and writes a PPM so the result can be inspected.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zenku.h>

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "netsurf/netsurf.h"
#include "netsurf/misc.h"
#include "netsurf/window.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "netsurf/fetch.h"
#include "netsurf/plotters.h"
#include "netsurf/browser_window.h"
#include "content/fetch.h"
#include "ns.h"

#define NS_WIN_W 800
#define NS_WIN_H 600

static nserror ns_set_defaults(struct nsoption_s *defaults)
{
    (void)defaults;
    return NSERROR_OK;
}

static void write_ppm(const char *path, struct ns_bitmap *bm)
{
    FILE *f = fopen(path, "wb");
    unsigned char *row;

    if (!f) {
        printf("netsurf: cannot write %s\n", path);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", bm->width, bm->height);
    row = (unsigned char *)malloc((size_t)bm->width * 3);
    if (row) {
        for (int y = 0; y < bm->height; y++) {
            for (int x = 0; x < bm->width; x++) {
                unsigned int p = bm->pixels[(size_t)y * bm->width + x];

                row[x * 3 + 0] = (unsigned char)((p >> 16) & 0xff);
                row[x * 3 + 1] = (unsigned char)((p >> 8) & 0xff);
                row[x * 3 + 2] = (unsigned char)(p & 0xff);
            }
            fwrite(row, 1, (size_t)bm->width * 3, f);
        }
        free(row);
    }
    fclose(f);
    printf("netsurf: wrote %s (%dx%d)\n", path, bm->width, bm->height);
}

int main(int argc, char **argv)
{
    const char *urlstr = argc > 1 ? argv[1] : "https://example.com/";
    struct netsurf_table table;
    nsurl *url = NULL;
    struct browser_window *bw = NULL;
    struct ns_bitmap *surface;
    int w = NS_WIN_W;
    int h = NS_WIN_H;

    memset(&table, 0, sizeof(table));
    table.misc = ns_misc_table;
    table.window = ns_window_table;
    table.fetch = ns_fetch_table;
    table.bitmap = ns_bitmap_table;
    table.layout = ns_layout_table;

    nslog_init(NULL, &argc, argv);

    if (nsoption_init(ns_set_defaults, &nsoptions, &nsoptions_default) !=
        NSERROR_OK) {
        printf("netsurf: options init failed\n");
        return 1;
    }
    if (netsurf_register(&table) != NSERROR_OK) {
        printf("netsurf: register failed\n");
        return 1;
    }
    if (netsurf_init(NULL) != NSERROR_OK) {
        printf("netsurf: init failed\n");
        return 1;
    }
    ns_fetch_register();

    printf("netsurf: loading %s\n", urlstr);
    if (nsurl_create(urlstr, &url) != NSERROR_OK) {
        printf("netsurf: bad url\n");
        netsurf_exit();
        return 1;
    }
    if (browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, &bw) !=
        NSERROR_OK) {
        printf("netsurf: window create failed\n");
        nsurl_unref(url);
        netsurf_exit();
        return 1;
    }
    nsurl_unref(url);

    /* Pump the event loop: run scheduled callbacks and poll the fetchers
     * until the content has arrived and is ready to redraw. */
    for (int iter = 0; iter < 6000; iter++) {
        fd_set rf, wf, ef;
        int maxfd = -1;
        int t;

        if (iter < 5) {
;
        }
        if (browser_window_has_content(bw) && browser_window_redraw_ready(bw)) {
            break;
        }
        if (iter % 1000 == 0) {
;
        }
        t = ns_schedule_run();
        if (iter < 5) {
;
        }
        fetch_fdset(&rf, &wf, &ef, &maxfd);
        if (iter < 5) {
;
        }
        if (browser_window_has_content(bw) && browser_window_redraw_ready(bw)) {
            break;
        }
        if (t < 0) {
            t = 50;
        }
        if (t > 0) {
            sys_sleep_ms((unsigned long)(t > 200 ? 200 : t));
        }
    }
    printf("netsurf: content %s\n",
           browser_window_has_content(bw) ? "loaded" : "NOT loaded");

    if (browser_window_get_extents(bw, false, &w, &h) != NSERROR_OK) {
        w = NS_WIN_W;
        h = NS_WIN_H;
    }
    printf("netsurf: page extents %dx%d\n", w, h);
    if (w < 1) {
        w = 1;
    }
    if (h < 1) {
        h = 1;
    }

    surface = (struct ns_bitmap *)ns_bitmap_table->create(w, h, BITMAP_OPAQUE);
    if (surface) {
        struct redraw_context ctx;
        struct rect clip;

        memset(&ctx, 0, sizeof(ctx));
        ctx.interactive = false;
        ctx.background_images = true;
        ctx.plot = &ns_plotter;
        ctx.priv = surface;

        clip.x0 = 0;
        clip.y0 = 0;
        clip.x1 = w;
        clip.y1 = h;
        browser_window_redraw(bw, 0, 0, &clip, &ctx);
        write_ppm("/data/netsurf.ppm", surface);
        ns_bitmap_table->destroy(surface);
    } else {
        printf("netsurf: could not allocate surface\n");
    }

    browser_window_destroy(bw);
    netsurf_exit();
    return 0;
}
