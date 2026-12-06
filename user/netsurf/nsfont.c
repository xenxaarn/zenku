/*
 * Zenku NetSurf frontend: font/layout metrics.
 *
 * The port has a single fixed 8x16 bitmap font, so text is measured as a
 * monospaced grid. UTF-8 input is counted by code point.
 */

#include <stddef.h>

#include "ns.h"
#include "netsurf/layout.h"
#include "netsurf/plot_style.h"

#define CELL_W 8
#define CELL_H 16

static size_t utf8_len(const char *s, size_t len)
{
    size_t n = 0;

    for (size_t i = 0; i < len; i++) {
        if ((s[i] & 0xc0) != 0x80) {
            n++;
        }
    }
    return n;
}

static nserror nsfont_width(const plot_font_style_t *fstyle, const char *string,
                            size_t length, int *width)
{
    (void)fstyle;
    *width = (int)utf8_len(string, length) * CELL_W;
    return NSERROR_OK;
}

static nserror nsfont_position_in_string(const plot_font_style_t *fstyle,
                                         const char *string, size_t length,
                                         int x, size_t *char_offset,
                                         int *actual_x)
{
    size_t nchars = utf8_len(string, length);
    size_t off = (size_t)(x / CELL_W);

    (void)fstyle;
    if (off > nchars) {
        off = nchars;
    }
    *char_offset = off;
    *actual_x = (int)off * CELL_W;
    return NSERROR_OK;
}

static nserror nsfont_split(const plot_font_style_t *fstyle, const char *string,
                            size_t length, int x, size_t *char_offset,
                            int *actual_x)
{
    size_t nchars = utf8_len(string, length);
    size_t off = (size_t)(x / CELL_W);
    size_t orig = off;

    (void)fstyle;
    if (off > nchars) {
        off = nchars;
    } else {
        while (off > 0 && string[off - 1] != ' ' && string[off] != ' ') {
            off--;
        }
        if (off == 0) {
            off = orig;
            while (off < nchars && string[off] != ' ') {
                off++;
            }
        }
    }
    *char_offset = off;
    *actual_x = (int)off * CELL_W;
    return NSERROR_OK;
}

static struct gui_layout_table layout_table = {
    .width = nsfont_width,
    .position = nsfont_position_in_string,
    .split = nsfont_split,
};

struct gui_layout_table *ns_layout_table = &layout_table;
