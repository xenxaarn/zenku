/*
 * Zenku NetSurf frontend: bitmap table.
 *
 * Bitmaps are plain 32-bit 0x00RRGGBB surfaces; the same struct doubles as the
 * plotter's render target.
 */

#include <stdlib.h>
#include <string.h>

#include "ns.h"
#include "netsurf/bitmap.h"

static void *ns_bitmap_create(int width, int height, enum gui_bitmap_flags flags)
{
    struct ns_bitmap *bm;

    if (width <= 0 || height <= 0) {
        return NULL;
    }
    bm = (struct ns_bitmap *)calloc(1, sizeof(*bm));
    if (!bm) {
        return NULL;
    }
    bm->width = width;
    bm->height = height;
    bm->opaque = (flags & BITMAP_OPAQUE) != 0;
    bm->owner = true;
    bm->pixels = (unsigned int *)calloc((size_t)width * (size_t)height,
                                        sizeof(unsigned int));
    if (!bm->pixels) {
        free(bm);
        return NULL;
    }
    return bm;
}

static void ns_bitmap_destroy(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    if (!bm) {
        return;
    }
    if (bm->owner) {
        free(bm->pixels);
    }
    free(bm);
}

static void ns_bitmap_set_opaque(void *bitmap, bool opaque)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    if (bm) {
        bm->opaque = opaque;
    }
}

static bool ns_bitmap_get_opaque(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    return bm ? bm->opaque : false;
}

static unsigned char *ns_bitmap_get_buffer(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    return bm ? (unsigned char *)bm->pixels : NULL;
}

static size_t ns_bitmap_get_rowstride(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    return bm ? (size_t)bm_stride(bm) * 4 : 0;
}

static int ns_bitmap_get_width(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    return bm ? bm->width : 0;
}

static int ns_bitmap_get_height(void *bitmap)
{
    struct ns_bitmap *bm = (struct ns_bitmap *)bitmap;

    return bm ? bm->height : 0;
}

static void ns_bitmap_modified(void *bitmap)
{
    (void)bitmap;
}

static nserror ns_bitmap_render(struct bitmap *bitmap, struct hlcache_handle *content)
{
    (void)bitmap;
    (void)content;
    return NSERROR_OK;
}

static struct gui_bitmap_table bitmap_table = {
    .create = ns_bitmap_create,
    .destroy = ns_bitmap_destroy,
    .set_opaque = ns_bitmap_set_opaque,
    .get_opaque = ns_bitmap_get_opaque,
    .get_buffer = ns_bitmap_get_buffer,
    .get_rowstride = ns_bitmap_get_rowstride,
    .get_width = ns_bitmap_get_width,
    .get_height = ns_bitmap_get_height,
    .modified = ns_bitmap_modified,
    .render = ns_bitmap_render,
};

struct gui_bitmap_table *ns_bitmap_table = &bitmap_table;

void ns_surface_bind(struct ns_bitmap *bm, unsigned int *pixels, int width,
                     int height, int stride)
{
    bm->width = width;
    bm->height = height;
    bm->pixels = pixels;
    bm->stride = stride;
    bm->opaque = true;
    bm->owner = false;
}
