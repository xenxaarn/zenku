#ifndef ZENKU_FETCH_H
#define ZENKU_FETCH_H

#include <zenku.h>

/*
 * A small HTTP/HTTPS client used by wget and the browser. It parses a URL,
 * connects (TLS for https://), sends a GET request, follows redirects, and
 * exposes the response body as a byte stream.
 *
 * The body is decoded far enough to be readable: Content-Length is honoured
 * and Transfer-Encoding: chunked is de-chunked. Compression is disabled by
 * asking for identity encoding.
 */

struct fetch;

/* Open a URL and read its response headers. Follows up to 5 redirects.
 * Returns a handle, or NULL on failure. */
struct fetch *fetch_open(const char *url);

/* Read up to `len` body bytes. Returns the count, 0 at end of body, or -1 on
 * error. */
long fetch_read(struct fetch *f, void *buf, size_t len);

/* The effective URL after redirects. */
const char *fetch_url(struct fetch *f);
const char *fetch_content_type(struct fetch *f);

/* The HTTP status code of the final response (0 if unknown). */
int fetch_status(struct fetch *f);

/* The last error (a negative errno or a fetch error code), or 0. */
int fetch_error(struct fetch *f);

/* The error behind the most recent failure of fetch_open(), which returns no
 * handle to interrogate. */
int fetch_last_error(void);

/* A human-readable description of a fetch error. */
const char *fetch_strerror(int err);

/* Resolve a possibly-relative reference (for example a redirect Location or
 * a link href) against a base URL. */
void fetch_resolve(const char *base, const char *ref, char *out, size_t cap);

/* Release the connection. */
void fetch_close(struct fetch *f);

/* Error codes returned by fetch_error beyond plain negative errno. */
#define FETCH_ERR_BAD_URL   (-1000)
#define FETCH_ERR_NO_MEM    (-1001)
#define FETCH_ERR_PROTOCOL  (-1002)
#define FETCH_ERR_REDIRECT  (-1003)
#define FETCH_ERR_HTTP      (-1004)

#endif /* ZENKU_FETCH_H */
