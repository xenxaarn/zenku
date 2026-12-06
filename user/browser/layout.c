#include "layout.h"

#include <libcss/libcss.h>
#include <stdlib.h>
#include <string.h>

#define CHAR_W 8
#define LINE_H 16

struct layout {
    int vw;
    int vh;
    domcss *css;
    const css_unit_ctx *unit;

    struct drawop *ops;
    int n_ops;
    int cap;

    int width;
    int height;
};

/* ---- display list ------------------------------------------------------ */

static int add_op(struct layout *l, int kind)
{
    if (l->n_ops == l->cap) {
        int ncap = l->cap ? l->cap * 2 : 256;
        struct drawop *n = (struct drawop *)realloc(l->ops,
                                                    (size_t)ncap *
                                                        sizeof(*n));

        if (!n) {
            return -1;
        }
        l->ops = n;
        l->cap = ncap;
    }
    memset(&l->ops[l->n_ops], 0, sizeof(l->ops[0]));
    l->ops[l->n_ops].kind = kind;
    return l->n_ops++;
}

static int add_rect(struct layout *l, int x, int y, int w, int h,
                    unsigned int color)
{
    int i;

    if (w <= 0 || h <= 0) {
        return -1;
    }
    i = add_op(l, DRAW_RECT);
    if (i < 0) {
        return -1;
    }
    l->ops[i].x = x;
    l->ops[i].y = y;
    l->ops[i].w = w;
    l->ops[i].h = h;
    l->ops[i].color = color;
    return i;
}

static void add_text(struct layout *l, int x, int y, int w, int h,
                     unsigned int color, int bold, int underline,
                     const char *text, int len)
{
    int i = add_op(l, DRAW_TEXT);
    char *copy;

    if (i < 0) {
        return;
    }
    copy = (char *)malloc((size_t)len + 1);
    if (!copy) {
        l->n_ops--;
        return;
    }
    memcpy(copy, text, (size_t)len);
    copy[len] = '\0';
    l->ops[i].x = x;
    l->ops[i].y = y;
    l->ops[i].w = w;
    l->ops[i].h = h;
    l->ops[i].color = color;
    l->ops[i].bold = bold;
    l->ops[i].underline = underline;
    l->ops[i].text = copy;
}

/* ---- style helpers ----------------------------------------------------- */

static int len_px(struct layout *l, css_computed_style *style,
                  css_fixed length, css_unit unit)
{
    css_fixed px;

    if (unit == CSS_UNIT_PX) {
        px = length;
    } else {
        px = css_unit_len2device_px(style, l->unit, length, unit);
    }
    {
        int v = FIXTOINT(px);

        return v < 0 ? 0 : v;
    }
}

static unsigned int rgb(css_color c)
{
    return (unsigned int)(c & 0xffffffu);
}

static int visible(css_color c)
{
    return (c >> 24) != 0;
}

static int is_bold(css_computed_style *style)
{
    uint8_t w = css_computed_font_weight(style);

    return w == CSS_FONT_WEIGHT_BOLD || w == CSS_FONT_WEIGHT_600 ||
           w == CSS_FONT_WEIGHT_700 || w == CSS_FONT_WEIGHT_800 ||
           w == CSS_FONT_WEIGHT_900;
}

static int font_h(struct layout *l, css_computed_style *style)
{
    css_fixed len = 0;
    css_unit unit = CSS_UNIT_PX;
    int h;

    css_computed_font_size(style, &len, &unit);
    h = len_px(l, style, len, unit);
    if (h < LINE_H) {
        h = LINE_H;
    }
    if (h > 64) {
        h = 64;
    }
    return h;
}

/* ---- inline flow ------------------------------------------------------- */

struct inline_ctx {
    struct layout *l;
    int left;
    int right;
    int cur_x;
    int cur_y;
    int line_h;
    int any;
    int pending_space;
};

static void flush_line(struct inline_ctx *ic)
{
    if (ic->any) {
        ic->cur_y += ic->line_h;
        ic->cur_x = ic->left;
        ic->line_h = LINE_H;
        ic->any = 0;
        ic->pending_space = 0;
    }
}

static void add_word(struct inline_ctx *ic, const char *word, int len,
                     unsigned int color, int bold, int underline, int fh)
{
    int w = len * CHAR_W;

    if (ic->any && ic->pending_space) {
        ic->cur_x += CHAR_W;
    }
    if (ic->any && ic->cur_x + w > ic->right) {
        flush_line(ic);
    }
    if (w > ic->right - ic->left) {
        /* too wide to ever fit; let it overflow */
    }
    add_text(ic->l, ic->cur_x, ic->cur_y, w, fh, color, bold, underline,
             word, len);
    ic->cur_x += w;
    ic->any = 1;
    ic->pending_space = 0;
    if (fh > ic->line_h) {
        ic->line_h = fh;
    }
}

static void add_text_node(struct layout *l, struct inline_ctx *ic,
                          dom_node *node, css_computed_style *style)
{
    dom_string *data = NULL;
    css_color col = 0xff000000u;
    unsigned int color;
    int bold;
    int underline;
    int fh;

    if (dom_node_get_node_value(node, &data) != DOM_NO_ERR || !data) {
        return;
    }
    css_computed_color(style, &col);
    color = rgb(col);
    bold = is_bold(style);
    underline = css_computed_text_decoration(style) ==
                CSS_TEXT_DECORATION_UNDERLINE;
    fh = font_h(l, style);

    {
        const char *s = dom_string_data(data);
        size_t len = dom_string_length(data);
        size_t i = 0;

        while (i < len) {
            size_t start;

            while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                               s[i] == '\r')) {
                if (ic->any) {
                    ic->pending_space = 1;
                }
                i++;
            }
            start = i;
            while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\n' &&
                   s[i] != '\r') {
                i++;
            }
            if (i > start) {
                add_word(ic, s + start, (int)(i - start), color, bold,
                         underline, fh);
            }
        }
    }
    dom_string_unref(data);
}

static int layout_block(struct layout *l, dom_node *node,
                        css_computed_style *style, int x, int y, int avail_w);

static void add_inline_element(struct layout *l, struct inline_ctx *ic,
                               dom_node *node, css_computed_style *style)
{
    dom_node *child = NULL;

    dom_node_get_first_child(node, &child);
    while (child) {
        dom_node_type t = DOM_NODE_TYPE_COUNT;
        dom_node *next = NULL;

        dom_node_get_node_type(child, &t);
        if (t == DOM_TEXT_NODE || t == DOM_CDATA_SECTION_NODE) {
            add_text_node(l, ic, child, style);
        } else if (t == DOM_ELEMENT_NODE) {
            dom_string *name = NULL;
            bool is_br = false;

            dom_node_get_local_name(child, &name);
            if (name) {
                is_br = dom_string_length(name) == 2 &&
                        dom_string_data(name)[0] == 'b' &&
                        dom_string_data(name)[1] == 'r';
                dom_string_unref(name);
            }
            if (is_br) {
                flush_line(ic);
            } else {
                css_computed_style *cs = domcss_style(l->css,
                                                      (dom_element *)child);

                if (cs) {
                    uint8_t disp = css_computed_display(cs, false);

                    if (disp != CSS_DISPLAY_NONE) {
                        if (disp == CSS_DISPLAY_INLINE) {
                            add_inline_element(l, ic, child, cs);
                        } else {
                            /* inline-block / block nested in inline: flush
                             * and lay it out as a block at the margin edge */
                            flush_line(ic);
                            ic->cur_y += layout_block(l, child, cs, ic->left,
                                                      ic->cur_y,
                                                      ic->right - ic->left);
                        }
                    }
                    css_computed_style_destroy(cs);
                }
            }
        }
        dom_node_get_next_sibling(child, &next);
        dom_node_unref(child);
        child = next;
    }
}

/* ---- block layout ------------------------------------------------------ */

static void get_edges(struct layout *l, css_computed_style *style, int *m,
                      int *b, int *p)
{
    css_fixed len;
    css_unit unit;

    css_computed_margin_top(style, &len, &unit);
    m[0] = len_px(l, style, len, unit);
    css_computed_margin_right(style, &len, &unit);
    m[1] = len_px(l, style, len, unit);
    css_computed_margin_bottom(style, &len, &unit);
    m[2] = len_px(l, style, len, unit);
    css_computed_margin_left(style, &len, &unit);
    m[3] = len_px(l, style, len, unit);

    css_computed_border_top_width(style, &len, &unit);
    b[0] = css_computed_border_top_style(style) == CSS_BORDER_STYLE_NONE
               ? 0
               : len_px(l, style, len, unit);
    css_computed_border_right_width(style, &len, &unit);
    b[1] = css_computed_border_right_style(style) == CSS_BORDER_STYLE_NONE
               ? 0
               : len_px(l, style, len, unit);
    css_computed_border_bottom_width(style, &len, &unit);
    b[2] = css_computed_border_bottom_style(style) == CSS_BORDER_STYLE_NONE
               ? 0
               : len_px(l, style, len, unit);
    css_computed_border_left_width(style, &len, &unit);
    b[3] = css_computed_border_left_style(style) == CSS_BORDER_STYLE_NONE
               ? 0
               : len_px(l, style, len, unit);

    css_computed_padding_top(style, &len, &unit);
    p[0] = len_px(l, style, len, unit);
    css_computed_padding_right(style, &len, &unit);
    p[1] = len_px(l, style, len, unit);
    css_computed_padding_bottom(style, &len, &unit);
    p[2] = len_px(l, style, len, unit);
    css_computed_padding_left(style, &len, &unit);
    p[3] = len_px(l, style, len, unit);
}

static int layout_block(struct layout *l, dom_node *node,
                        css_computed_style *style, int x, int y, int avail_w)
{
    int m[4];
    int b[4];
    int p[4];
    int border_x;
    int border_w;
    int content_x;
    int content_w;
    int bg_index = -1;
    int bt_index = -1;
    int bb_index = -1;
    int bl_index = -1;
    int br_index = -1;
    css_color bg = 0;
    css_color bc = 0;
    int start_y;
    int cur_y;
    int border_h;
    int total_h;
    struct inline_ctx ic;
    dom_node *child = NULL;

    get_edges(l, style, m, b, p);

    border_x = x + m[3];
    border_w = avail_w - m[3] - m[1];
    if (border_w < 0) {
        border_w = 0;
    }
    content_x = border_x + b[3] + p[3];
    content_w = border_w - b[3] - b[1] - p[3] - p[1];
    if (content_w < 0) {
        content_w = 0;
    }
    start_y = y + m[0];

    /* Background and borders are emitted now with a provisional height and
     * patched once the content height is known. */
    css_computed_background_color(style, &bg);
    css_computed_border_top_color(style, &bc);
    if (visible(bg)) {
        bg_index = add_rect(l, border_x, start_y, border_w, 1, rgb(bg));
    }
    if (b[0]) {
        bt_index = add_rect(l, border_x, start_y, border_w, b[0], rgb(bc));
    }
    if (b[1]) {
        br_index = add_rect(l, border_x + border_w - b[1], start_y, b[1], 1,
                            rgb(bc));
    }
    if (b[2]) {
        bb_index = add_rect(l, border_x, start_y, border_w, b[2], rgb(bc));
    }
    if (b[3]) {
        bl_index = add_rect(l, border_x, start_y, b[3], 1, rgb(bc));
    }

    cur_y = start_y + b[0] + p[0];
    ic.l = l;
    ic.left = content_x;
    ic.right = content_x + content_w;
    ic.cur_x = content_x;
    ic.cur_y = cur_y;
    ic.line_h = LINE_H;
    ic.any = 0;
    ic.pending_space = 0;

    dom_node_get_first_child(node, &child);
    while (child) {
        dom_node_type t = DOM_NODE_TYPE_COUNT;
        dom_node *next = NULL;

        dom_node_get_node_type(child, &t);
        if (t == DOM_TEXT_NODE || t == DOM_CDATA_SECTION_NODE) {
            add_text_node(l, &ic, child, style);
        } else if (t == DOM_ELEMENT_NODE) {
            css_computed_style *cs = domcss_style(l->css,
                                                  (dom_element *)child);

            if (cs) {
                uint8_t disp = css_computed_display(cs, false);

                if (disp != CSS_DISPLAY_NONE) {
                    if (disp == CSS_DISPLAY_INLINE) {
                        add_inline_element(l, &ic, child, cs);
                    } else {
                        int child_h;

                        flush_line(&ic);
                        child_h = layout_block(l, child, cs, content_x,
                                               ic.cur_y, content_w);
                        ic.cur_y += child_h;
                        cur_y = ic.cur_y;
                    }
                }
                css_computed_style_destroy(cs);
            }
        }
        dom_node_get_next_sibling(child, &next);
        dom_node_unref(child);
        child = next;
    }
    flush_line(&ic);

    {
        int content_h = ic.cur_y - (start_y + b[0] + p[0]);

        if (content_h < 0) {
            content_h = 0;
        }
        border_h = b[0] + p[0] + content_h + p[2] + b[2];
        total_h = m[0] + border_h + m[2];
    }

    /* Patch the provisional background / border rectangles. */
    if (bg_index >= 0) {
        l->ops[bg_index].h = border_h;
    }
    if (bt_index >= 0) {
        l->ops[bt_index].y = start_y;
    }
    if (bb_index >= 0) {
        l->ops[bb_index].y = start_y + border_h - b[2];
    }
    if (br_index >= 0) {
        l->ops[br_index].y = start_y;
        l->ops[br_index].h = border_h;
    }
    if (bl_index >= 0) {
        l->ops[bl_index].y = start_y;
        l->ops[bl_index].h = border_h;
    }

    return total_h;
}

/* ---- public API -------------------------------------------------------- */

struct layout *layout_new(int viewport_w, int viewport_h)
{
    struct layout *l = (struct layout *)calloc(1, sizeof(*l));

    if (!l) {
        return NULL;
    }
    l->vw = viewport_w;
    l->vh = viewport_h;
    l->width = viewport_w;
    return l;
}

void layout_free(struct layout *l)
{
    if (!l) {
        return;
    }
    for (int i = 0; i < l->n_ops; i++) {
        if (l->ops[i].kind == DRAW_TEXT && l->ops[i].text) {
            free((void *)l->ops[i].text);
        }
    }
    free(l->ops);
    free(l);
}

int layout_document(struct layout *l, dom_document *doc, domcss *css)
{
    dom_node *root = NULL;
    css_computed_style *style;
    int h;

    l->css = css;
    l->unit = domcss_unit_ctx(css);
    l->n_ops = 0;

    if (dom_document_get_document_element(doc, &root) != DOM_NO_ERR ||
        !root) {
        return -1;
    }
    style = domcss_style(css, (dom_element *)root);
    if (!style) {
        dom_node_unref(root);
        return -1;
    }
    h = layout_block(l, root, style, 0, 0, l->vw);
    css_computed_style_destroy(style);
    dom_node_unref(root);
    l->height = h;
    return 0;
}

int layout_width(struct layout *l)
{
    return l->width;
}

int layout_height(struct layout *l)
{
    return l->height;
}

int layout_count(struct layout *l)
{
    return l->n_ops;
}

const struct drawop *layout_op(struct layout *l, int index)
{
    if (index < 0 || index >= l->n_ops) {
        return NULL;
    }
    return &l->ops[index];
}
