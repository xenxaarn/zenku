#ifndef ZENKU_HTMLTEXT_H
#define ZENKU_HTMLTEXT_H

/*
 * A small streaming HTML-to-text renderer for the text browser.
 *
 * It strips tags, decodes the common entities, collapses whitespace, wraps
 * text to a fixed column width, and numbers hyperlinks. It is intentionally
 * forgiving: malformed markup degrades to visible text rather than failing.
 */

/* Emit one rendered line. `len` may be 0 for a blank line. `style` is
 * HTML_STYLE_* and lets the caller colorize headings. The line buffer is
 * only valid for the duration of the call. */
typedef void (*html_out_fn)(void *ctx, const char *line, int len, int style);

#define HTML_STYLE_NORMAL  0
#define HTML_STYLE_HEADING 1

struct htmltext;

struct htmltext *htmltext_new(int width, html_out_fn out, void *ctx);

/* Reset for a new document, keeping the same output callback. */
void htmltext_reset(struct htmltext *h, int width);

/* Feed a chunk of the document. */
void htmltext_feed(struct htmltext *h, const char *data, int len);

/* Flush any pending line. */
void htmltext_finish(struct htmltext *h);

/* The document title, or "" if none was seen. */
const char *htmltext_title(struct htmltext *h);

int htmltext_link_count(struct htmltext *h);

/* The URL of link `index` (0-based), or NULL. */
const char *htmltext_link(struct htmltext *h, int index);

#endif /* ZENKU_HTMLTEXT_H */
