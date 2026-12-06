#ifndef ZENKU_DOMCSS_H
#define ZENKU_DOMCSS_H

#include <dom/dom.h>
#include <libcss/libcss.h>
#include <zenku.h>

/*
 * A bridge between libdom and libcss: it implements the css_select_handler
 * over libdom nodes so the browser can compute a real CSS cascade (selector
 * matching, specificity, inheritance) for any element.
 */

typedef struct domcss domcss;

/* Create a selection context with a built-in user-agent stylesheet for the
 * given viewport (in CSS pixels). */
domcss *domcss_create(int viewport_w, int viewport_h);
void domcss_destroy(domcss *d);

/* Add an author stylesheet. `url` is used to resolve relative URLs. */
int domcss_add_sheet(domcss *d, const char *data, size_t len, const char *url);

/* Compute the style for `element`. The result is owned by the caller and must
 * be released with css_computed_style_destroy(). */
css_computed_style *domcss_style(domcss *d, dom_element *element);

/* Media / unit context for the current viewport, for length resolution. */
const css_unit_ctx *domcss_unit_ctx(domcss *d);

#endif /* ZENKU_DOMCSS_H */
