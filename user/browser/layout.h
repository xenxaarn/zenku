#ifndef ZENKU_LAYOUT_H
#define ZENKU_LAYOUT_H

#include <dom/dom.h>
#include <zenku.h>

#include "domcss.h"

/*
 * A small block/inline layout engine on top of libdom + libcss. It walks the
 * document, computes each element's style, and produces a flat display list of
 * rectangles and text runs to paint.
 *
 * It is deliberately simple: block boxes stack vertically, inline content
 * flows and wraps, and floats/positioning/tables are approximated. That is
 * enough to render ordinary pages readably.
 */

enum drawop_kind {
    DRAW_RECT,
    DRAW_TEXT
};

struct drawop {
    int kind;
    int x;
    int y;
    int w;
    int h;
    unsigned int color;
    int bold;
    int underline;
    const char *text; /* owned by the layout, DRAW_TEXT only */
};

struct layout;

struct layout *layout_new(int viewport_w, int viewport_h);
void layout_free(struct layout *l);

/* Lay out a document. Returns 0 on success. */
int layout_document(struct layout *l, dom_document *doc, domcss *css);

int layout_width(struct layout *l);
int layout_height(struct layout *l);
int layout_count(struct layout *l);
const struct drawop *layout_op(struct layout *l, int index);

#endif /* ZENKU_LAYOUT_H */
