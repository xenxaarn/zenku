#include "domcss.h"

#include <libwapcaplet/libwapcaplet.h>
#include <stdlib.h>
#include <string.h>

/*
 * libdom <-> libcss glue. Every function below answers one query from libcss's
 * selector matcher about a DOM node. Strings handed back to libcss are
 * interned with libwapcaplet and owned by libcss once returned.
 */

struct domcss {
    css_select_ctx *select;
    css_media media;
    css_unit_ctx unit;
    dom_string *key;
    css_stylesheet *sheets[32];
    int n_sheets;
};

static const char ua_css[] =
    "html, body, div, p, h1, h2, h3, h4, h5, h6, ul, ol, dl, dt, dd,"
    "table, thead, tbody, tfoot, tr, form, blockquote, pre, hr, section,"
    "article, header, footer, nav, main, figure, figcaption, fieldset,"
    "address, center { display: block; }\n"
    "li { display: list-item; }\n"
    "head, title, meta, link, style, script, base { display: none; }\n"
    "body { margin: 8px; }\n"
    "h1 { font-size: 2em; font-weight: bold; margin: 0.67em 0; }\n"
    "h2 { font-size: 1.5em; font-weight: bold; margin: 0.83em 0; }\n"
    "h3 { font-size: 1.17em; font-weight: bold; margin: 1em 0; }\n"
    "h4 { font-weight: bold; margin: 1.33em 0; }\n"
    "h5 { font-size: 0.83em; font-weight: bold; margin: 1.67em 0; }\n"
    "h6 { font-size: 0.67em; font-weight: bold; margin: 2.33em 0; }\n"
    "p, pre, blockquote { margin: 1em 0; }\n"
    "ul, ol { margin: 1em 0; padding-left: 40px; }\n"
    "b, strong { font-weight: bold; }\n"
    "i, em { font-style: italic; }\n"
    "a { color: #0000ee; text-decoration: underline; }\n"
    "pre { white-space: pre; }\n"
    "hr { border-top: 1px solid #888; margin: 0.5em 0; }\n";

/* ---- small helpers ----------------------------------------------------- */

static bool is_element(void *node)
{
    dom_node_type t = DOM_NODE_TYPE_COUNT;

    dom_node_get_node_type((dom_node *)node, &t);
    return t == DOM_ELEMENT_NODE;
}

static lwc_string *dom_to_lwc(dom_string *s)
{
    lwc_string *out = NULL;

    if (s && dom_string_length(s) > 0) {
        lwc_intern_string(dom_string_data(s), dom_string_length(s), &out);
    }
    return out;
}

/* Element names are matched case-insensitively; normalise to lower case. */
static lwc_string *name_to_lwc(dom_string *s)
{
    char buf[128];
    size_t len;
    lwc_string *out = NULL;

    if (!s) {
        return NULL;
    }
    len = dom_string_length(s);
    if (len >= sizeof(buf)) {
        len = sizeof(buf) - 1;
    }
    for (size_t i = 0; i < len; i++) {
        char c = dom_string_data(s)[i];

        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    if (len > 0) {
        lwc_intern_string(buf, len, &out);
    }
    return out;
}

static dom_string *get_attr_dom(void *node, const char *name)
{
    dom_string *n = NULL;
    dom_string *v = NULL;

    if (dom_string_create((const uint8_t *)name, strlen(name), &n) !=
        DOM_NO_ERR) {
        return NULL;
    }
    if (dom_element_get_attribute((dom_element *)node, n, &v) != DOM_NO_ERR) {
        v = NULL;
    }
    dom_string_unref(n);
    return v;
}

static dom_string *get_attr_lwc(void *node, lwc_string *name)
{
    dom_string *n = NULL;
    dom_string *v = NULL;

    if (dom_string_create((const uint8_t *)lwc_string_data(name),
                          lwc_string_length(name), &n) != DOM_NO_ERR) {
        return NULL;
    }
    if (dom_element_get_attribute((dom_element *)node, n, &v) != DOM_NO_ERR) {
        v = NULL;
    }
    dom_string_unref(n);
    return v;
}

static bool lwc_eq_dom(lwc_string *a, dom_string *b)
{
    bool match = false;

    if (b) {
        lwc_string *lb = dom_to_lwc(b);

        if (lb) {
            lwc_string_isequal(a, lb, &match);
            lwc_string_unref(lb);
        }
    }
    return match;
}

/* Next element sibling (skipping text/comment nodes). */
static dom_node *next_element(dom_node *node)
{
    dom_node *s = NULL;

    dom_node_get_next_sibling(node, &s);
    while (s && !is_element(s)) {
        dom_node *n = NULL;

        dom_node_get_next_sibling(s, &n);
        dom_node_unref(s);
        s = n;
    }
    return s;
}

static dom_node *prev_element(dom_node *node)
{
    dom_node *s = NULL;

    dom_node_get_previous_sibling(node, &s);
    while (s && !is_element(s)) {
        dom_node *n = NULL;

        dom_node_get_previous_sibling(s, &n);
        dom_node_unref(s);
        s = n;
    }
    return s;
}

static bool name_matches(void *node, const css_qname *qname, bool *match)
{
    dom_string *name = NULL;
    lwc_string *ln = NULL;

    *match = false;
    if (!is_element(node)) {
        return true;
    }
    dom_node_get_local_name((dom_node *)node, &name);
    if (!name) {
        dom_node_get_node_name((dom_node *)node, &name);
    }
    ln = name_to_lwc(name);
    if (name) {
        dom_string_unref(name);
    }
    if (ln) {
        bool eq = false;

        lwc_string_isequal(qname->name, ln, &eq);
        *match = eq;
        lwc_string_unref(ln);
    }
    return true;
}

/* ---- handler: names and attributes ------------------------------------- */

static css_error node_name(void *pw, void *node, css_qname *qname)
{
    dom_string *name = NULL;

    (void)pw;
    dom_node_get_local_name((dom_node *)node, &name);
    if (!name) {
        dom_node_get_node_name((dom_node *)node, &name);
    }
    qname->name = name_to_lwc(name);
    if (name) {
        dom_string_unref(name);
    }
    qname->ns = NULL;
    return CSS_OK;
}

static css_error node_classes(void *pw, void *node, lwc_string ***classes,
                              uint32_t *n_classes)
{
    dom_string *cl = get_attr_dom(node, "class");
    lwc_string **out = NULL;
    uint32_t count = 0;

    (void)pw;
    *classes = NULL;
    *n_classes = 0;
    if (!cl) {
        return CSS_OK;
    }
    out = (lwc_string **)malloc(sizeof(lwc_string *) * 32);
    if (!out) {
        dom_string_unref(cl);
        return CSS_NOMEM;
    }

    {
        const char *s = dom_string_data(cl);
        size_t len = dom_string_length(cl);
        size_t i = 0;

        while (i < len && count < 32) {
            size_t start;
            lwc_string *l;

            while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                               s[i] == '\r')) {
                i++;
            }
            start = i;
            while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\n' &&
                   s[i] != '\r') {
                i++;
            }
            if (i > start) {
                l = NULL;
                lwc_intern_string(s + start, i - start, &l);
                if (l) {
                    out[count++] = l;
                }
            }
        }
    }
    dom_string_unref(cl);
    *classes = out;
    *n_classes = count;
    return CSS_OK;
}

static css_error node_id(void *pw, void *node, lwc_string **id)
{
    dom_string *v = get_attr_dom(node, "id");

    (void)pw;
    *id = dom_to_lwc(v);
    if (v) {
        dom_string_unref(v);
    }
    return CSS_OK;
}

static css_error named_ancestor_node(void *pw, void *node,
                                     const css_qname *qname, void **ancestor)
{
    dom_node *p = NULL;

    (void)pw;
    *ancestor = NULL;
    dom_node_get_parent_node((dom_node *)node, &p);
    while (p) {
        bool match = false;

        if (is_element(p)) {
            name_matches(p, qname, &match);
            if (match) {
                *ancestor = p;
                return CSS_OK;
            }
        }
        {
            dom_node *n = NULL;

            dom_node_get_parent_node(p, &n);
            dom_node_unref(p);
            p = n;
        }
    }
    return CSS_OK;
}

static css_error named_parent_node(void *pw, void *node,
                                   const css_qname *qname, void **parent)
{
    dom_node *p = NULL;

    (void)pw;
    *parent = NULL;
    dom_node_get_parent_node((dom_node *)node, &p);
    if (p && is_element(p)) {
        bool match = false;

        name_matches(p, qname, &match);
        if (match) {
            *parent = p;
            return CSS_OK;
        }
    }
    if (p) {
        dom_node_unref(p);
    }
    return CSS_OK;
}

static css_error named_sibling_node(void *pw, void *node,
                                    const css_qname *qname, void **sibling)
{
    dom_node *s = prev_element((dom_node *)node);

    (void)pw;
    *sibling = NULL;
    if (s) {
        bool match = false;

        name_matches(s, qname, &match);
        if (match) {
            *sibling = s;
            return CSS_OK;
        }
        dom_node_unref(s);
    }
    return CSS_OK;
}

static css_error named_generic_sibling_node(void *pw, void *node,
                                            const css_qname *qname,
                                            void **sibling)
{
    dom_node *s = prev_element((dom_node *)node);

    (void)pw;
    *sibling = NULL;
    while (s) {
        bool match = false;

        name_matches(s, qname, &match);
        if (match) {
            *sibling = s;
            return CSS_OK;
        }
        {
            dom_node *n = prev_element(s);

            dom_node_unref(s);
            s = n;
        }
    }
    return CSS_OK;
}

static css_error parent_node(void *pw, void *node, void **parent)
{
    dom_node *p = NULL;

    (void)pw;
    *parent = NULL;
    dom_node_get_parent_node((dom_node *)node, &p);
    if (p && is_element(p)) {
        *parent = p;
    } else if (p) {
        dom_node_unref(p);
    }
    return CSS_OK;
}

static css_error sibling_node(void *pw, void *node, void **sibling)
{
    (void)pw;
    *sibling = prev_element((dom_node *)node);
    return CSS_OK;
}

static css_error node_has_name(void *pw, void *node, const css_qname *qname,
                               bool *match)
{
    (void)pw;
    return name_matches(node, qname, match);
}

static css_error node_has_class(void *pw, void *node, lwc_string *name,
                                bool *match)
{
    dom_string *cl = get_attr_dom(node, "class");

    (void)pw;
    *match = false;
    if (cl) {
        const char *s = dom_string_data(cl);
        size_t len = dom_string_length(cl);
        size_t i = 0;

        while (i < len) {
            size_t start;

            while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                               s[i] == '\r')) {
                i++;
            }
            start = i;
            while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\n' &&
                   s[i] != '\r') {
                i++;
            }
            if (i > start && (i - start) == lwc_string_length(name) &&
                memcmp(s + start, lwc_string_data(name), i - start) == 0) {
                *match = true;
                break;
            }
        }
        dom_string_unref(cl);
    }
    return CSS_OK;
}

static css_error node_has_id(void *pw, void *node, lwc_string *name,
                             bool *match)
{
    dom_string *v = get_attr_dom(node, "id");

    (void)pw;
    *match = lwc_eq_dom(name, v);
    if (v) {
        dom_string_unref(v);
    }
    return CSS_OK;
}

static css_error node_has_attribute(void *pw, void *node,
                                    const css_qname *qname, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);

    (void)pw;
    *match = v != NULL;
    if (v) {
        dom_string_unref(v);
    }
    return CSS_OK;
}

static css_error node_has_attribute_equal(void *pw, void *node,
                                          const css_qname *qname,
                                          lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);

    (void)pw;
    *match = lwc_eq_dom(value, v);
    if (v) {
        dom_string_unref(v);
    }
    return CSS_OK;
}

static css_error node_has_attribute_dashmatch(void *pw, void *node,
                                              const css_qname *qname,
                                              lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);
    bool m = false;

    (void)pw;
    if (v) {
        size_t vl = lwc_string_length(value);
        size_t dl = dom_string_length(v);

        if (dl >= vl && memcmp(dom_string_data(v), lwc_string_data(value),
                               vl) == 0 &&
            (dl == vl || dom_string_data(v)[vl] == '-')) {
            m = true;
        }
        dom_string_unref(v);
    }
    *match = m;
    return CSS_OK;
}

static css_error node_has_attribute_includes(void *pw, void *node,
                                             const css_qname *qname,
                                             lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);
    bool m = false;

    (void)pw;
    if (v) {
        const char *s = dom_string_data(v);
        size_t len = dom_string_length(v);
        size_t vl = lwc_string_length(value);
        size_t i = 0;

        while (i < len) {
            size_t start;

            while (i < len && s[i] == ' ') {
                i++;
            }
            start = i;
            while (i < len && s[i] != ' ') {
                i++;
            }
            if (i - start == vl &&
                memcmp(s + start, lwc_string_data(value), vl) == 0) {
                m = true;
                break;
            }
        }
        dom_string_unref(v);
    }
    *match = m;
    return CSS_OK;
}

static css_error node_has_attribute_prefix(void *pw, void *node,
                                           const css_qname *qname,
                                           lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);
    bool m = false;

    (void)pw;
    if (v) {
        size_t vl = lwc_string_length(value);

        if (dom_string_length(v) >= vl &&
            memcmp(dom_string_data(v), lwc_string_data(value), vl) == 0) {
            m = true;
        }
        dom_string_unref(v);
    }
    *match = m;
    return CSS_OK;
}

static css_error node_has_attribute_suffix(void *pw, void *node,
                                           const css_qname *qname,
                                           lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);
    bool m = false;

    (void)pw;
    if (v) {
        size_t vl = lwc_string_length(value);
        size_t dl = dom_string_length(v);

        if (dl >= vl &&
            memcmp(dom_string_data(v) + dl - vl, lwc_string_data(value),
                   vl) == 0) {
            m = true;
        }
        dom_string_unref(v);
    }
    *match = m;
    return CSS_OK;
}

static css_error node_has_attribute_substring(void *pw, void *node,
                                              const css_qname *qname,
                                              lwc_string *value, bool *match)
{
    dom_string *v = get_attr_lwc(node, qname->name);
    bool m = false;

    (void)pw;
    if (v) {
        const char *s = dom_string_data(v);
        size_t dl = dom_string_length(v);
        size_t vl = lwc_string_length(value);

        if (vl <= dl) {
            for (size_t i = 0; i + vl <= dl; i++) {
                if (memcmp(s + i, lwc_string_data(value), vl) == 0) {
                    m = true;
                    break;
                }
            }
        }
        dom_string_unref(v);
    }
    *match = m;
    return CSS_OK;
}

/* ---- handler: structure ------------------------------------------------ */

static css_error node_is_root(void *pw, void *node, bool *match)
{
    dom_node *p = NULL;

    (void)pw;
    dom_node_get_parent_node((dom_node *)node, &p);
    *match = (p == NULL);
    if (p) {
        dom_node_type t = DOM_NODE_TYPE_COUNT;

        dom_node_get_node_type(p, &t);
        if (t == DOM_DOCUMENT_NODE) {
            *match = true;
        }
        dom_node_unref(p);
    }
    return CSS_OK;
}

static css_error node_count_siblings(void *pw, void *node, bool same_name,
                                     bool after, int32_t *count)
{
    dom_node *s;
    int32_t n = 0;

    (void)pw;
    s = after ? next_element((dom_node *)node)
              : prev_element((dom_node *)node);
    while (s) {
        if (!same_name) {
            n++;
        } else {
            dom_string *a = NULL;
            dom_string *b = NULL;
            bool eq = false;

            dom_node_get_local_name((dom_node *)node, &a);
            dom_node_get_local_name(s, &b);
            if (a && b) {
                eq = dom_string_length(a) == dom_string_length(b) &&
                     memcmp(dom_string_data(a), dom_string_data(b),
                            dom_string_length(a)) == 0;
            }
            if (a) {
                dom_string_unref(a);
            }
            if (b) {
                dom_string_unref(b);
            }
            if (eq) {
                n++;
            }
        }
        {
            dom_node *nx = after ? next_element(s) : prev_element(s);

            dom_node_unref(s);
            s = nx;
        }
    }
    *count = n;
    return CSS_OK;
}

static css_error node_is_empty(void *pw, void *node, bool *match)
{
    dom_node *c = NULL;

    (void)pw;
    *match = true;
    dom_node_get_first_child((dom_node *)node, &c);
    while (c) {
        dom_node_type t = DOM_NODE_TYPE_COUNT;

        dom_node_get_node_type(c, &t);
        if (t == DOM_ELEMENT_NODE) {
            *match = false;
        } else if (t == DOM_TEXT_NODE || t == DOM_CDATA_SECTION_NODE) {
            dom_string *data = NULL;

            dom_node_get_node_value(c, &data);
            if (data) {
                for (size_t i = 0; i < dom_string_length(data); i++) {
                    char ch = dom_string_data(data)[i];

                    if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r') {
                        *match = false;
                        break;
                    }
                }
                dom_string_unref(data);
            }
        }
        if (!*match) {
            dom_node_unref(c);
            return CSS_OK;
        }
        {
            dom_node *n = NULL;

            dom_node_get_next_sibling(c, &n);
            dom_node_unref(c);
            c = n;
        }
    }
    return CSS_OK;
}

static css_error node_is_link(void *pw, void *node, bool *match)
{
    dom_string *name = NULL;
    dom_string *href;
    bool is_a = false;

    (void)pw;
    dom_node_get_local_name((dom_node *)node, &name);
    if (name) {
        is_a = (dom_string_length(name) == 1 &&
                dom_string_data(name)[0] == 'a');
        dom_string_unref(name);
    }
    href = get_attr_dom(node, "href");
    *match = is_a && href != NULL;
    if (href) {
        dom_string_unref(href);
    }
    return CSS_OK;
}

static css_error node_is_visited(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_hover(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_active(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_focus(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_enabled(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_disabled(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_checked(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_target(void *pw, void *node, bool *match)
{
    (void)pw;
    (void)node;
    *match = false;
    return CSS_OK;
}

static css_error node_is_lang(void *pw, void *node, lwc_string *lang,
                              bool *match)
{
    (void)pw;
    (void)node;
    (void)lang;
    *match = false;
    return CSS_OK;
}

static css_error node_presentational_hint(void *pw, void *node,
                                          uint32_t *nhints, css_hint **hints)
{
    (void)pw;
    (void)node;
    *nhints = 0;
    *hints = NULL;
    return CSS_OK;
}

static css_error ua_default_for_property(void *pw, uint32_t property,
                                         css_hint *hint)
{
    (void)pw;
    if (property == CSS_PROP_COLOR) {
        hint->data.color = 0xff000000u;
        hint->status = CSS_COLOR_COLOR;
    } else if (property == CSS_PROP_FONT_FAMILY) {
        hint->data.strings = NULL;
        hint->status = CSS_FONT_FAMILY_SANS_SERIF;
    } else if (property == CSS_PROP_QUOTES) {
        hint->data.strings = NULL;
        hint->status = CSS_QUOTES_NONE;
    } else if (property == CSS_PROP_VOICE_FAMILY) {
        hint->data.strings = NULL;
        hint->status = 0;
    } else {
        return CSS_INVALID;
    }
    return CSS_OK;
}

static css_error set_libcss_node_data(void *pw, void *node,
                                      void *libcss_node_data)
{
    dom_string *key = (dom_string *)pw;
    void *old = NULL;

    (void)old;
    if (dom_node_set_user_data((dom_node *)node, key, libcss_node_data,
                               NULL, &old) != DOM_NO_ERR) {
        return CSS_NOMEM;
    }
    return CSS_OK;
}

static css_error get_libcss_node_data(void *pw, void *node,
                                      void **libcss_node_data)
{
    dom_string *key = (dom_string *)pw;

    *libcss_node_data = NULL;
    if (dom_node_get_user_data((dom_node *)node, key, libcss_node_data) !=
        DOM_NO_ERR) {
        return CSS_NOMEM;
    }
    return CSS_OK;
}

static css_select_handler selection_handler = {
    CSS_SELECT_HANDLER_VERSION_1,
    node_name, node_classes, node_id,
    named_ancestor_node, named_parent_node, named_sibling_node,
    named_generic_sibling_node, parent_node, sibling_node,
    node_has_name, node_has_class, node_has_id,
    node_has_attribute, node_has_attribute_equal, node_has_attribute_dashmatch,
    node_has_attribute_includes, node_has_attribute_prefix,
    node_has_attribute_suffix, node_has_attribute_substring,
    node_is_root, node_count_siblings, node_is_empty,
    node_is_link, node_is_visited, node_is_hover, node_is_active, node_is_focus,
    node_is_enabled, node_is_disabled, node_is_checked, node_is_target,
    node_is_lang, node_presentational_hint, ua_default_for_property,
    set_libcss_node_data, get_libcss_node_data,
};

/* ---- public API -------------------------------------------------------- */

static css_error resolve_url(void *pw, const char *base, lwc_string *rel,
                             lwc_string **abs)
{
    (void)pw;
    (void)base;
    *abs = lwc_string_ref(rel);
    return CSS_OK;
}

static css_error import_sheet(void *pw, css_stylesheet *parent, lwc_string *url)
{
    (void)pw;
    (void)parent;
    (void)url;
    return CSS_OK;
}

static css_stylesheet *make_sheet(const char *data, size_t len, const char *url)
{
    css_stylesheet_params params;
    css_stylesheet *sheet = NULL;
    css_error err;

    memset(&params, 0, sizeof(params));
    params.params_version = CSS_STYLESHEET_PARAMS_VERSION_1;
    params.level = CSS_LEVEL_21;
    params.charset = "UTF-8";
    params.url = url;
    params.allow_quirks = false;
    params.inline_style = false;
    params.resolve = resolve_url;
    params.import = import_sheet;

    err = css_stylesheet_create(&params, &sheet);
    if (err != CSS_OK) {
        return NULL;
    }
    err = css_stylesheet_append_data(sheet, (const uint8_t *)data, len);
    if (err != CSS_OK && err != CSS_NEEDDATA) {
        css_stylesheet_destroy(sheet);
        return NULL;
    }
    err = css_stylesheet_data_done(sheet);
    if (err != CSS_OK && err != CSS_NEEDDATA && err != CSS_IMPORTS_PENDING) {
        css_stylesheet_destroy(sheet);
        return NULL;
    }
    return sheet;
}

domcss *domcss_create(int viewport_w, int viewport_h)
{
    domcss *d = (domcss *)calloc(1, sizeof(*d));
    css_stylesheet *ua;

    if (!d) {
        return NULL;
    }
    if (css_select_ctx_create(&d->select) != CSS_OK) {
        free(d);
        return NULL;
    }
    ua = make_sheet(ua_css, sizeof(ua_css) - 1, "zenku:ua.css");
    if (ua) {
        css_select_ctx_append_sheet(d->select, ua, CSS_ORIGIN_UA, NULL);
        d->sheets[d->n_sheets++] = ua;
    }

    memset(&d->media, 0, sizeof(d->media));
    d->media.type = CSS_MEDIA_SCREEN;
    d->media.width = (css_fixed)(viewport_w << 10);
    d->media.height = (css_fixed)(viewport_h << 10);
    d->media.color = (css_fixed)(24 << 10);
    d->media.prefers_color_scheme = NULL;

    memset(&d->unit, 0, sizeof(d->unit));
    d->unit.viewport_width = (css_fixed)(viewport_w << 10);
    d->unit.viewport_height = (css_fixed)(viewport_h << 10);
    d->unit.font_size_default = (css_fixed)(16 << 10);
    d->unit.font_size_minimum = 0;
    d->unit.device_dpi = (css_fixed)(96 << 10);

    dom_string_create((const uint8_t *)"zenku_libcss_data", 17, &d->key);
    return d;
}

void domcss_destroy(domcss *d)
{
    if (!d) {
        return;
    }
    if (d->select) {
        css_select_ctx_destroy(d->select);
    }
    for (int i = 0; i < d->n_sheets; i++) {
        css_stylesheet_destroy(d->sheets[i]);
    }
    if (d->key) {
        dom_string_unref(d->key);
    }
    free(d);
}

int domcss_add_sheet(domcss *d, const char *data, size_t len, const char *url)
{
    css_stylesheet *sheet = make_sheet(data, len, url);

    if (!sheet) {
        return -1;
    }
    if (css_select_ctx_append_sheet(d->select, sheet, CSS_ORIGIN_AUTHOR,
                                    NULL) != CSS_OK) {
        css_stylesheet_destroy(sheet);
        return -1;
    }
    if (d->n_sheets < 32) {
        d->sheets[d->n_sheets++] = sheet;
    }
    return 0;
}

css_computed_style *domcss_style(domcss *d, dom_element *element)
{
    css_select_results *results = NULL;
    css_computed_style *style = NULL;

    if (css_select_style(d->select, element, &d->unit, &d->media, NULL,
                         &selection_handler, d->key, &results) != CSS_OK) {
        return NULL;
    }
    style = results->styles[CSS_PSEUDO_ELEMENT_NONE];
    /* Detach from the results so it survives results_destroy. */
    results->styles[CSS_PSEUDO_ELEMENT_NONE] = NULL;
    css_select_results_destroy(results);
    return style;
}

const css_unit_ctx *domcss_unit_ctx(domcss *d)
{
    return &d->unit;
}
