/*
 * Zenku NetSurf: the http/https fetcher and the synchronous request helper.
 *
 * Kept separate from the front-end's fetch table so both frontends (the
 * minimal one and NetSurf's own fbtk GUI) can link the same fetcher.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zenku.h>
#include <libwapcaplet/libwapcaplet.h>

#include "utils/errors.h"
#include "utils/nsurl.h"
#include "utils/log.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "netsurf/fetch.h"
#include "fetch.h"
#include "ns.h"


/* ---- synchronous HTTP(S) helper ---------------------------------------- */

int nsnet_fetch(const char *url, unsigned char **data, size_t *len, int *status,
                char *ctype, size_t ctcap)
{
    struct fetch *f;
    unsigned char *buf;
    size_t cap = 16384;
    size_t n = 0;

    *data = NULL;
    *len = 0;
    *status = 0;
    if (ctype && ctcap) {
        ctype[0] = '\0';
    }

    f = fetch_open(url);
    if (!f) {
        return -1;
    }
    *status = fetch_status(f);
    if (ctype && ctcap) {
        const char *ct = fetch_content_type(f);
        if (ct) {
            strncpy(ctype, ct, ctcap - 1);
            ctype[ctcap - 1] = '\0';
        }
    }

    buf = (unsigned char *)malloc(cap);
    if (!buf) {
        fetch_close(f);
        return -1;
    }
    for (;;) {
        long r;
        if (n == cap) {
            unsigned char *nb;
            cap *= 2;
            nb = (unsigned char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                fetch_close(f);
                return -1;
            }
            buf = nb;
        }
        r = fetch_read(f, buf + n, cap - n);
        if (r < 0) {
            /* A read error after some data usually means the peer closed the
             * TLS stream at the end of the body; keep what we have. */
            if (n == 0) {
                free(buf);
                fetch_close(f);
                return -1;
            }
            break;
        }
        if (r == 0) {
            break;
        }
        n += (size_t)r;
    }
    fetch_close(f);

    *data = buf;
    *len = n;
    return 0;
}


/* ---- fetcher ----------------------------------------------------------- */

struct ns_http_fetch {
    struct fetch *parent;
    struct nsurl *url;
    bool done;
    struct ns_http_fetch *next;
};

static struct ns_http_fetch *g_http;

static bool ns_http_initialise(lwc_string *scheme)
{
    (void)scheme;
    return true;
}

static bool ns_http_acceptable(const struct nsurl *url)
{
    const char *s = nsurl_access(url);

    return s && (strncmp(s, "http://", 7) == 0 ||
                 strncmp(s, "https://", 8) == 0);
}

static void *ns_http_setup(struct fetch *parent_fetch, struct nsurl *url,
                           bool only_2xx, bool downgrade_tls,
                           const char *post_urlenc,
                           const struct fetch_multipart_data *post_multipart,
                           const char **headers)
{
    struct ns_http_fetch *h;

    (void)only_2xx;
    (void)downgrade_tls;
    (void)post_urlenc;
    (void)post_multipart;
    (void)headers;

    h = (struct ns_http_fetch *)calloc(1, sizeof(*h));
    if (!h) {
        return NULL;
    }
    h->parent = parent_fetch;
    h->url = nsurl_ref(url);
    h->next = g_http;
    g_http = h;
    return h;
}

static bool ns_http_start(void *ctx)
{
    (void)ctx;
    return true;
}

static void ns_http_abort(void *ctx)
{
    struct ns_http_fetch *h = (struct ns_http_fetch *)ctx;

    if (h) {
        h->done = true;
    }
}

static void ns_http_free(void *ctx)
{
    struct ns_http_fetch *h = (struct ns_http_fetch *)ctx;

    if (h) {
        struct ns_http_fetch **pp = &g_http;

        while (*pp && *pp != h) {
            pp = &(*pp)->next;
        }
        if (*pp == h) {
            *pp = h->next;
        }
        if (h->url) {
            nsurl_unref(h->url);
        }
        free(h);
    }
}

static void ns_http_send_header(struct ns_http_fetch *h, const char *line)
{
    fetch_msg msg;

    msg.type = FETCH_HEADER;
    msg.data.header_or_data.buf = (const uint8_t *)line;
    msg.data.header_or_data.len = strlen(line);
    fetch_send_callback(&msg, h->parent);
}

static void ns_http_do(struct ns_http_fetch *h)
{
    unsigned char *data = NULL;
    size_t len = 0;
    int status = 0;
    char ctype[128];
    fetch_msg msg;
    const char *u = nsurl_access(h->url);

    if (nsnet_fetch(u, &data, &len, &status, ctype, sizeof(ctype)) != 0) {
        msg.type = FETCH_ERROR;
        msg.data.error = "unable to fetch URL";
        fetch_send_callback(&msg, h->parent);
        printf("netsurf: fetch failed %s\n", u);
        return;
    }
;

    fetch_set_http_code(h->parent, (http_response_code)status);

    {
        char line[160];
        snprintf(line, sizeof(line), "HTTP/1.1 %d\r\n", status);
        ns_http_send_header(h, line);
    }
    {
        char line[200];
        snprintf(line, sizeof(line), "Content-Type: %s\r\n",
                 ctype[0] ? ctype : "text/html");
        ns_http_send_header(h, line);
    }
    ns_http_send_header(h, "\r\n");

    {
        size_t off = 0;
;
        while (off < len) {
            size_t chunk = len - off;
            if (chunk > 16384) {
                chunk = 16384;
            }
            msg.type = FETCH_DATA;
            msg.data.header_or_data.buf = data + off;
            msg.data.header_or_data.len = chunk;
;
            fetch_send_callback(&msg, h->parent);
;
            off += chunk;
        }
    }
    free(data);
;

    msg.type = FETCH_FINISHED;
    fetch_send_callback(&msg, h->parent);
;
}

static void ns_http_poll(lwc_string *scheme)
{
    struct ns_http_fetch *pending = NULL;

    (void)scheme;

    /* Detach every request first: fetch_send_callback() can free the context
     * from inside ns_http_do(), and a completed context must never be left on
     * this list (malloc reuses the block, which turned the list into a loop). */
    while (g_http) {
        struct ns_http_fetch *h = g_http;

        g_http = h->next;
        h->next = NULL;
        if (!h->done) {
            h->done = true;
            h->next = pending;
            pending = h;
        }
    }

    while (pending) {
        struct ns_http_fetch *h = pending;

        pending = h->next;
        h->next = NULL;
        ns_http_do(h);
    }
}

static void ns_http_finalise(lwc_string *scheme)
{
    (void)scheme;
}

static const struct fetcher_operation_table ns_http_ops = {
    .initialise = ns_http_initialise,
    .acceptable = ns_http_acceptable,
    .setup = ns_http_setup,
    .start = ns_http_start,
    .abort = ns_http_abort,
    .free = ns_http_free,
    .poll = ns_http_poll,
    .finalise = ns_http_finalise,
};

nserror ns_fetch_register(void)
{
    lwc_string *scheme = NULL;
    nserror err;

    lwc_intern_string("http", 4, &scheme);
    err = fetcher_add(scheme, &ns_http_ops);
    if (err != NSERROR_OK) {
        return err;
    }
    lwc_intern_string("https", 5, &scheme);
    return fetcher_add(scheme, &ns_http_ops);
}

