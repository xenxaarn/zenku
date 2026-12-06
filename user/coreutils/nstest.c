#include <dom/dom.h>
#include <dom/bindings/hubbub/parser.h>
#include <stdio.h>
#include <string.h>

#include "domcss.h"
#include "layout.h"

/*
 * Smoke test for the vendored NetSurf support libraries. It feeds a small
 * HTML document through the real Hubbub HTML5 parser into a libdom document,
 * then runs the libcss cascade over it (via the domcss bridge) and reads back
 * the root element and a computed colour.
 */

static const char page[] =
    "<!DOCTYPE html><html><head><title>Hi</title></head>"
    "<body><h1>Title</h1><p id=\"x\">hello</p><div>world</div>"
    "<ul><li>one</li><li>two</li></ul></body></html>";

int main(long argc, char **argv)
{
    dom_hubbub_parser_params params;
    dom_hubbub_parser *parser = NULL;
    dom_document *doc = NULL;
    dom_hubbub_error err;
    dom_exception exc;
    dom_node *root = NULL;
    dom_string *name = NULL;

    (void)argc;
    (void)argv;

    memset(&params, 0, sizeof(params));
    params.enc = "UTF-8";
    params.fix_enc = true;

    err = dom_hubbub_parser_create(&params, &parser, &doc);
    if (err != DOM_HUBBUB_OK) {
        printf("nstest: create failed (%d)\n", (int)err);
        return 1;
    }

    err = dom_hubbub_parser_parse_chunk(parser, (const uint8_t *)page,
                                        strlen(page));
    if (err != DOM_HUBBUB_OK) {
        printf("nstest: parse failed (%d)\n", (int)err);
        return 1;
    }

    err = dom_hubbub_parser_completed(parser);
    if (err != DOM_HUBBUB_OK) {
        printf("nstest: complete failed (%d)\n", (int)err);
        return 1;
    }

    exc = dom_document_get_document_element(doc, &root);
    if (exc != DOM_NO_ERR || root == NULL) {
        printf("nstest: no document element\n");
        return 1;
    }

    exc = dom_node_get_node_name(root, &name);
    if (exc == DOM_NO_ERR && name != NULL) {
        printf("nstest: root element <%s>\n", dom_string_data(name));
    }

    /* CSS cascade: give the paragraph a red colour and read it back. */
    {
        dom_string *id = NULL;
        dom_element *el = NULL;

        dom_string_create((const uint8_t *)"x", 1, &id);
        if (dom_document_get_element_by_id(doc, id, &el) == DOM_NO_ERR &&
            el != NULL) {
            domcss *dc = domcss_create(800, 600);

            if (dc) {
                const char *sheet = "*{color:#00ff00} p{color:#ff0000}";
                css_computed_style *st;

                domcss_add_sheet(dc, sheet, strlen(sheet), "zenku:test.css");
                st = domcss_style(dc, el);
                if (st) {
                    css_color col = 0;
                    uint8_t disp = css_computed_display(st, false);

                    css_computed_color(st, &col);
                    printf("nstest: p display=%s color=#%06x\n",
                           disp == CSS_DISPLAY_BLOCK ? "block" : "other",
                           (unsigned)(col & 0xffffffu));
                    css_computed_style_destroy(st);
                } else {
                    printf("nstest: style selection failed\n");
                }
                domcss_destroy(dc);
            }
            dom_node_unref(el);
        }
        if (id) {
            dom_string_unref(id);
        }
    }

    /* Layout: a block-level paragraph and div should stack vertically. */
    {
        domcss *lc = domcss_create(800, 600);
        struct layout *lay = layout_new(800, 600);

        if (lc && lay) {
            const char *css = "p{color:#ff0000} div{margin:10px}";

            domcss_add_sheet(lc, css, strlen(css), "t.css");
            layout_document(lay, doc, lc);
            printf("nstest: layout %d x %d, %d ops\n", layout_width(lay),
                   layout_height(lay), layout_count(lay));
        }
        if (lay) {
            layout_free(lay);
        }
        if (lc) {
            domcss_destroy(lc);
        }
    }

    printf("nstest: ok, parsed %u bytes of HTML\n", (unsigned)strlen(page));
    return 0;
}