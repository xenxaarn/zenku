#ifndef ZENKU_TLS_H
#define ZENKU_TLS_H

#include <zenku.h>

/*
 * A blocking TLS client connection built on BearSSL over Zenku sockets.
 *
 * The certificate chain presented by the server is validated against the
 * built-in CA trust anchors; a connection that fails validation is refused.
 * This is the transport the browser and the package downloader use for
 * https:// URLs.
 */

struct tls_conn;

/* Open a TLS connection to `host` (a name or dotted-quad) on `port`.
 * Returns a handle, or NULL on failure. `tls_error` describes the failure. */
struct tls_conn *tls_connect(const char *host, unsigned short port);

/* Read up to `len` bytes of plaintext. Returns the count, 0 at end of stream,
 * or -1 on error. */
long tls_read(struct tls_conn *conn, void *buf, size_t len);

/* Write exactly `len` bytes. Returns `len`, or -1 on error. */
long tls_write(struct tls_conn *conn, const void *buf, size_t len);

/* Send close_notify and release the connection. */
void tls_close(struct tls_conn *conn);

/* The last failure seen on this connection (a BearSSL error code), or 0. */
int tls_error(struct tls_conn *conn);

/* The error behind the most recent failed tls_connect(). */
int tls_last_error(void);

/* A short human-readable description of a BearSSL error code. */
const char *tls_strerror(int err);

/* True when `err` represents an ordinary end of stream (the peer closed the
 * TCP connection without a close_notify alert), not a protocol failure. */
int tls_error_is_eof(int err);

#endif /* ZENKU_TLS_H */
