/*
 * Zenku NetSurf frontend: the plotter.
 *
 * Renders NetSurf's layout into a struct ns_bitmap (32-bit 0x00RRGGBB). Text
 * is drawn with the shared 8x16 bitmap font. NetSurf colours are 0x00BBGGRR,
 * so every colour is byte-swapped on the way in.
 */

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "ns.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"
#include "font8x16.h"

static struct ns_bitmap *g_target;
static int g_cx0, g_cy0, g_cx1, g_cy1;
static int g_hx0, g_hy0, g_hx1 = 1 << 30, g_hy1 = 1 << 30;

void ns_plot_set_hard_clip(int x0, int y0, int x1, int y1)
{
    g_hx0 = x0;
    g_hy0 = y0;
    g_hx1 = x1;
    g_hy1 = y1;
}

#define CELL_W 8

static unsigned int to_pixel(colour c)
{
    return colour_rb_swap(c);
}

static void put(int x, int y, unsigned int px)
{
    if (!g_target || x < g_cx0 || x >= g_cx1 || y < g_cy0 || y >= g_cy1) {
        return;
    }
    if (x < 0 || y < 0 || x >= g_target->width || y >= g_target->height) {
        return;
    }
    g_target->pixels[(size_t)y * (size_t)bm_stride(g_target) + (size_t)x] = px;
}

static void fill_rect(int x0, int y0, int x1, int y1, unsigned int px)
{
    if (x0 < g_cx0) {
        x0 = g_cx0;
    }
    if (y0 < g_cy0) {
        y0 = g_cy0;
    }
    if (x1 > g_cx1) {
        x1 = g_cx1;
    }
    if (y1 > g_cy1) {
        y1 = g_cy1;
    }
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            if (x >= 0 && y >= 0 && x < g_target->width &&
                y < g_target->height) {
                g_target->pixels[(size_t)y * (size_t)bm_stride(g_target) +
                                 (size_t)x] = px;
            }
        }
    }
}

static nserror ns_plot_clip(const struct redraw_context *ctx, const struct rect *clip)
{
    (void)ctx;
    g_cx0 = clip->x0 > g_hx0 ? clip->x0 : g_hx0;
    g_cy0 = clip->y0 > g_hy0 ? clip->y0 : g_hy0;
    g_cx1 = clip->x1 < g_hx1 ? clip->x1 : g_hx1;
    g_cy1 = clip->y1 < g_hy1 ? clip->y1 : g_hy1;
    return NSERROR_OK;
}

static nserror ns_plot_rectangle(const struct redraw_context *ctx,
                                 const plot_style_t *style, const struct rect *r)
{
    g_target = (struct ns_bitmap *)ctx->priv;
    if (style->fill_type != PLOT_OP_TYPE_NONE &&
        style->fill_colour != NS_TRANSPARENT) {
        fill_rect(r->x0, r->y0, r->x1, r->y1, to_pixel(style->fill_colour));
    }
    if (style->stroke_type != PLOT_OP_TYPE_NONE &&
        style->stroke_colour != NS_TRANSPARENT) {
        unsigned int px = to_pixel(style->stroke_colour);
        fill_rect(r->x0, r->y0, r->x1, r->y0 + 1, px);
        fill_rect(r->x0, r->y1 - 1, r->x1, r->y1, px);
        fill_rect(r->x0, r->y0, r->x0 + 1, r->y1, px);
        fill_rect(r->x1 - 1, r->y0, r->x1, r->y1, px);
    }
    return NSERROR_OK;
}

static nserror ns_plot_line(const struct redraw_context *ctx,
                            const plot_style_t *style, const struct rect *line)
{
    int x0 = line->x0;
    int y0 = line->y0;
    int x1 = line->x1;
    int y1 = line->y1;
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;
    unsigned int px = to_pixel(style->stroke_colour);

    g_target = (struct ns_bitmap *)ctx->priv;
    for (;;) {
        put(x0, y0, px);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        {
            int e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
    return NSERROR_OK;
}

static nserror ns_plot_disc(const struct redraw_context *ctx,
                            const plot_style_t *style, int x, int y, int radius)
{
    unsigned int px = to_pixel(style->fill_colour);

    g_target = (struct ns_bitmap *)ctx->priv;
    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            if (dx * dx + dy * dy <= radius * radius) {
                put(x + dx, y + dy, px);
            }
        }
    }
    return NSERROR_OK;
}

static nserror ns_plot_arc(const struct redraw_context *ctx,
                           const plot_style_t *style, int x, int y, int radius,
                           int angle1, int angle2)
{
    (void)angle1;
    (void)angle2;
    return ns_plot_disc(ctx, style, x, y, radius);
}

static nserror ns_plot_polygon(const struct redraw_context *ctx,
                               const plot_style_t *style, const int *p,
                               unsigned int n)
{
    unsigned int px = to_pixel(style->fill_colour);

    g_target = (struct ns_bitmap *)ctx->priv;
    if (n < 3) {
        return NSERROR_OK;
    }
    {
        int miny = p[1], maxy = p[1];
        for (unsigned int i = 0; i < n; i++) {
            if (p[i * 2 + 1] < miny) {
                miny = p[i * 2 + 1];
            }
            if (p[i * 2 + 1] > maxy) {
                maxy = p[i * 2 + 1];
            }
        }
        for (int y = miny; y <= maxy; y++) {
            int minx = 1 << 30, maxx = -(1 << 30);
            for (unsigned int i = 0; i < n; i++) {
                int ax = p[i * 2], ay = p[i * 2 + 1];
                int bx = p[((i + 1) % n) * 2], by = p[((i + 1) % n) * 2 + 1];
                if ((ay <= y && by > y) || (by <= y && ay > y)) {
                    int x = ax + (y - ay) * (bx - ax) / (by - ay);
                    if (x < minx) {
                        minx = x;
                    }
                    if (x > maxx) {
                        maxx = x;
                    }
                }
            }
            for (int x = minx; x <= maxx; x++) {
                put(x, y, px);
            }
        }
    }
    return NSERROR_OK;
}

static nserror ns_plot_path(const struct redraw_context *ctx,
                            const plot_style_t *pstyle, const float *p,
                            unsigned int n, const float transform[6])
{
    unsigned int px = to_pixel(pstyle->stroke_colour);

    (void)n;
    g_target = (struct ns_bitmap *)ctx->priv;
    if (!p || n < 2) {
        return NSERROR_OK;
    }
    /* Draw the polyline: move/line/bezier commands, bezier approximated by
     * its endpoints. */
    {
        int have = 0;
        int px0 = 0, py0 = 0;
        unsigned int i = 0;
        while (i < n) {
            int cmd = (int)p[i++];
            if (cmd == PLOTTER_PATH_MOVE && i + 1 < n) {
                px0 = (int)(transform[0] * p[i] + transform[2] * p[i + 1] +
                            transform[4]);
                py0 = (int)(transform[1] * p[i] + transform[3] * p[i + 1] +
                            transform[5]);
                i += 2;
                have = 1;
            } else if (cmd == PLOTTER_PATH_LINE && i + 1 < n) {
                int x1 = (int)(transform[0] * p[i] + transform[2] * p[i + 1] +
                               transform[4]);
                int y1 = (int)(transform[1] * p[i] + transform[3] * p[i + 1] +
                               transform[5]);
                i += 2;
                if (have) {
                    int dx = x1 > px0 ? x1 - px0 : px0 - x1;
                    int dy = y1 > py0 ? y1 - py0 : py0 - y1;
                    int sx = px0 < x1 ? 1 : -1;
                    int sy = py0 < y1 ? 1 : -1;
                    int err = dx - dy;
                    for (;;) {
                        put(px0, py0, px);
                        if (px0 == x1 && py0 == y1) {
                            break;
                        }
                        int e2 = 2 * err;
                        if (e2 > -dy) {
                            err -= dy;
                            px0 += sx;
                        }
                        if (e2 < dx) {
                            err += dx;
                            py0 += sy;
                        }
                    }
                }
                px0 = x1;
                py0 = y1;
                have = 1;
            } else if (cmd == PLOTTER_PATH_BEZIER && i + 5 < n) {
                int x1 = (int)(transform[0] * p[i + 4] +
                               transform[2] * p[i + 5] + transform[4]);
                int y1 = (int)(transform[1] * p[i + 4] +
                               transform[3] * p[i + 5] + transform[5]);
                i += 6;
                if (have) {
                    ns_plot_line(ctx, pstyle,
                                 &(struct rect){ px0, py0, x1, y1 });
                }
                px0 = x1;
                py0 = y1;
            } else if (cmd == PLOTTER_PATH_CLOSE) {
                have = 0;
            } else {
                break;
            }
        }
    }
    return NSERROR_OK;
}

static nserror ns_plot_text(const struct redraw_context *ctx,
                            const struct plot_font_style *fstyle, int x, int y,
                            const char *text, size_t length)
{
    unsigned int px;
    int top = y - 12; /* 8x16 font, ~12px ascent */

    g_target = (struct ns_bitmap *)ctx->priv;
    px = to_pixel(fstyle->foreground);
    for (size_t i = 0; i < length; i++) {
        unsigned char ch = (unsigned char)text[i];
        const unsigned char *glyph;

        if (ch == '\n') {
            continue;
        }
        glyph = &zenku_font8x16[(size_t)ch * ZENKU_FONT_HEIGHT];
        for (int row = 0; row < ZENKU_FONT_HEIGHT; row++) {
            unsigned char bits = glyph[row];
            for (int col = 0; col < ZENKU_FONT_WIDTH; col++) {
                if (bits & (0x80 >> col)) {
                    put(x + col, top + row, px);
                }
            }
        }
        x += CELL_W;
    }
    return NSERROR_OK;
}

static nserror ns_plot_bitmap(const struct redraw_context *ctx,
                              struct bitmap *bitmap, int x, int y, int width,
                              int height, colour bg, bitmap_flags_t flags)
{
    struct ns_bitmap *src = (struct ns_bitmap *)bitmap;

    (void)bg;
    (void)flags;
    g_target = (struct ns_bitmap *)ctx->priv;
    if (!src || !src->pixels || width <= 0 || height <= 0) {
        return NSERROR_OK;
    }
    for (int dy = 0; dy < height; dy++) {
        int sy = dy * src->height / height;
        for (int dx = 0; dx < width; dx++) {
            int sx = dx * src->width / width;
            put(x + dx, y + dy, src->pixels[(size_t)sy * bm_stride(src) + sx]);
        }
    }
    return NSERROR_OK;
}

static nserror ns_plot_group_start(const struct redraw_context *ctx, const char *name)
{
    (void)ctx;
    (void)name;
    return NSERROR_OK;
}

static nserror ns_plot_group_end(const struct redraw_context *ctx)
{
    (void)ctx;
    return NSERROR_OK;
}

static nserror ns_plot_flush(const struct redraw_context *ctx)
{
    (void)ctx;
    return NSERROR_OK;
}

const struct plotter_table ns_plotter = {
    .clip = ns_plot_clip,
    .arc = ns_plot_arc,
    .disc = ns_plot_disc,
    .line = ns_plot_line,
    .rectangle = ns_plot_rectangle,
    .polygon = ns_plot_polygon,
    .path = ns_plot_path,
    .bitmap = ns_plot_bitmap,
    .text = ns_plot_text,
    .group_start = ns_plot_group_start,
    .group_end = ns_plot_group_end,
    .flush = ns_plot_flush,
    .option_knockout = true,
};
