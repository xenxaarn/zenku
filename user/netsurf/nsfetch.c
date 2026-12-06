/*
 * Zenku NetSurf frontend: http/https fetcher and the gui fetch table.
 *
 * NetSurf core dispatches fetches by scheme to registered fetchers. This one
 * performs the request synchronously through nsnet_fetch() and replays the
 * result as the HEADER/DATA/FINISHED messages the cache expects.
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
#include "ns.h"
#include "nsresources.h"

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
    struct ns_http_fetch **pp = &g_http;

    (void)scheme;
    while (*pp) {
        struct ns_http_fetch *h = *pp;
        if (!h->done) {
            h->done = true;
            ns_http_do(h);
        }
        pp = &h->next;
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

/* ---- gui fetch table --------------------------------------------------- */

static const char *ns_filetype(const char *path)
{
    const char *dot = strrchr(path, '.');

    if (dot) {
        if (strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0) {
            return "text/html";
        }
        if (strcasecmp(dot, ".txt") == 0) {
            return "text/plain";
        }
        if (strcasecmp(dot, ".css") == 0) {
            return "text/css";
        }
        if (strcasecmp(dot, ".png") == 0) {
            return "image/png";
        }
        if (strcasecmp(dot, ".gif") == 0) {
            return "image/gif";
        }
        if (strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0) {
            return "image/jpeg";
        }
    }
    return "text/plain";
}

static nserror ns_get_resource_data(const char *path, const uint8_t **data,
                                    size_t *data_len)
{
    for (const struct ns_resource *r = ns_resources; r->path; r++) {
        if (strcmp(r->path, path) == 0) {
            *data = (const uint8_t *)r->data;
            *data_len = r->len;
            return NSERROR_OK;
        }
    }
    return NSERROR_NOT_FOUND;
}

static nserror ns_release_resource_data(const uint8_t *data)
{
    (void)data; /* resources are static */
    return NSERROR_OK;
}

static struct gui_fetch_table fetch_table = {
    .filetype = ns_filetype,
    .get_resource_data = ns_get_resource_data,
    .release_resource_data = ns_release_resource_data,
};

struct gui_fetch_table *ns_fetch_table = &fetch_table;
