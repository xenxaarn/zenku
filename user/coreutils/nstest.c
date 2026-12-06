#include <dom/dom.h>
#include <dom/bindings/hubbub/parser.h>
#include <stdio.h>
#include <string.h>

/*
 * Smoke test for the vendored NetSurf support libraries. It feeds a small
 * HTML document through the real Hubbub HTML5 parser into a libdom document
 * and reads the root element back, exercising libhubbub, libparserutils,
 * libwapcaplet, and libdom on Zenku.
 */

static const char page[] =
    "<!DOCTYPE html><html><head><title>Hi</title></head>"
    "<body><p id=\"x\">hello</p><div>world</div></body></html>";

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

    printf("nstest: ok, parsed %u bytes of HTML\n", (unsigned)strlen(page));
    return 0;
}
