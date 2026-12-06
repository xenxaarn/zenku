#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "fetch.h"
#include "htmltext.h"

/*
 * A text browser. It fetches a URL (http or https), renders the HTML to plain
 * text wrapped to the terminal width, and lists the hyperlinks it found.
 *
 * Run it from the terminal:
 *
 *     browse https://example.com/
 *
 * It is the first step toward the graphical browser; the HTML renderer and
 * the fetcher are shared with the later NetSurf work.
 */

#define BROWSE_WIDTH 80

static void out_line(void *ctx, const char *line, int len, int style)
{
    (void)ctx;
    if (style == HTML_STYLE_HEADING) {
        sys_write(1, "\033[36m", 5); /* cyan */
    }
    if (len > 0) {
        sys_write(1, line, (size_t)len);
    }
    if (style == HTML_STYLE_HEADING) {
        sys_write(1, "\033[0m", 4);
    }
    sys_write(1, "\n", 1);
}

int main(long argc, char **argv)
{
    const char *url = argc > 1 ? argv[1] : "https://example.com/";
    struct fetch *f;
    struct htmltext *h;
    char buf[4096];
    long n;
    int status;

    f = fetch_open(url);
    if (!f) {
        printf("browse: cannot open %s\n", url);
        return 1;
    }
    status = fetch_status(f);
    printf("browse: %s  [HTTP %d]\n", fetch_url(f), status);
    if (status < 200 || status >= 300) {
        printf("browse: the server returned HTTP %d\n", status);
        fetch_close(f);
        return 1;
    }

    h = htmltext_new(BROWSE_WIDTH, out_line, NULL);
    if (!h) {
        fetch_close(f);
        return 1;
    }

    while ((n = fetch_read(f, buf, sizeof(buf))) > 0) {
        htmltext_feed(h, buf, (int)n);
    }
    htmltext_finish(h);

    if (htmltext_link_count(h) > 0) {
        sys_write(1, "\n--- links ---\n", 14);
        for (int i = 0; i < htmltext_link_count(h); i++) {
            printf("[%d] %s\n", i + 1, htmltext_link(h, i));
        }
    }

    fetch_close(f);
    return 0;
}
