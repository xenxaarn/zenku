/*
 * Zenku NetSurf frontend: synchronous HTTP(S) bridge.
 *
 * Wraps the existing user/net client (which speaks http and https via BearSSL)
 * behind a single blocking call. This is the one place that includes the
 * user/net header, keeping its `struct fetch` out of the NetSurf translation
 * units.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "fetch.h"

int nsnet_fetch(const char *url, unsigned char **data, size_t *len, int *status,
                char *ctype, size_t ctcap);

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
