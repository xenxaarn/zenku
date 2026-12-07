#include "tls.h"

#include <bearssl.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "trust_anchors.h"

/* The engine buffer must hold one full inbound record plus one full outbound
 * record, so BR_SSL_BUFSIZE_BIDI is the required size in full-duplex mode. */
#define TLS_IOBUF_SIZE BR_SSL_BUFSIZE_BIDI

static int g_last_error;

struct tls_conn {
    int fd;
    br_ssl_client_context cc;
    br_x509_minimal_context xc;
    br_sslio_context ioc;
    int last_error;
    unsigned char iobuf[TLS_IOBUF_SIZE];
};

/* ---- low-level transport over Zenku sockets ---------------------------- */

static int sock_read(void *ctx, unsigned char *buf, size_t len)
{
    int fd = *(int *)ctx;

    for (;;) {
        long r = sys_recv(fd, buf, len);

        if (r == -EAGAIN) {
            sys_yield();
            continue;
        }
        if (r < 0) {
            return -1;
        }
        return (int)r; /* 0 means the peer closed the connection */
    }
}

static int sock_write(void *ctx, const unsigned char *buf, size_t len)
{
    int fd = *(int *)ctx;
    size_t off = 0;

    while (off < len) {
        long r = sys_send(fd, buf + off, len - off);

        if (r == -EAGAIN) {
            sys_yield();
            continue;
        }
        if (r <= 0) {
            return -1;
        }
        off += (size_t)r;
    }
    return (int)len;
}

/* ---- host resolution --------------------------------------------------- */

static int parse_ipv4(const char *s, unsigned int *out)
{
    unsigned int parts[4] = {0, 0, 0, 0};
    int idx = 0;

    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + (unsigned int)(*s - '0');
            if (parts[idx] > 255) {
                return -1;
            }
            s++;
        } else if (*s == '.') {
            idx++;
            s++;
        } else {
            return -1;
        }
    }
    if (*s || idx != 3) {
        return -1;
    }
    *out = (parts[0] & 0xFF) | ((parts[1] & 0xFF) << 8) |
           ((parts[2] & 0xFF) << 16) | ((parts[3] & 0xFF) << 24);
    return 0;
}

static int resolve_host(const char *host, unsigned int *out)
{
    if (parse_ipv4(host, out) == 0) {
        return 0;
    }
    return (int)sys_resolve(host, out);
}

/* ---- public API -------------------------------------------------------- */

static void set_validator_time(struct tls_conn *conn)
{
    struct zenku_timespec ts;
    unsigned long days;
    unsigned long secs;

    if (sys_clock_gettime(ZENKU_CLOCK_REALTIME, &ts) != 0 ||
        ts.tv_sec <= 0) {
        return;
    }
    /* BearSSL counts days since January 1st, 0 AD; Unix counts from 1970. */
    days = (unsigned long)ts.tv_sec / 86400ul + 719528ul;
    secs = (unsigned long)ts.tv_sec % 86400ul;
    br_x509_minimal_set_time(&conn->xc, (uint32_t)days, (uint32_t)secs);
}

struct tls_conn *tls_connect(const char *host, unsigned short port)
{
    struct tls_conn *conn;
    struct zenku_sockaddr_in sa;
    unsigned int ip = 0;
    unsigned char seed[64];
    long rc;

    g_last_error = 0;
    if (!host) {
        return NULL;
    }
    conn = (struct tls_conn *)calloc(1, sizeof(*conn));
    if (!conn) {
        g_last_error = -ENOMEM;
        return NULL;
    }
    conn->fd = -1;

    {
        int rc = resolve_host(host, &ip);

        if (rc != 0) {
            conn->last_error = rc;
            g_last_error = conn->last_error;
            free(conn);
            return NULL;
        }
    }
    conn->fd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
    if (conn->fd < 0) {
        conn->last_error = (int)conn->fd;
        g_last_error = conn->last_error;
        free(conn);
        return NULL;
    }

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = (unsigned short)(((port & 0xFF) << 8) | ((port >> 8) & 0xFF));
    sa.sin_addr = ip;

    rc = sys_connect(conn->fd, &sa);
    if (rc < 0) {
        conn->last_error = (int)rc;
        g_last_error = conn->last_error;
        sys_close(conn->fd);
        free(conn);
        return NULL;
    }

    br_ssl_client_init_full(&conn->cc, &conn->xc, zenku_trust_anchors(),
                            zenku_trust_anchor_count());
    br_ssl_engine_set_buffer(&conn->cc.eng, conn->iobuf,
                             sizeof(conn->iobuf), 1);
    set_validator_time(conn);

    /* Seed BearSSL's HMAC-DRBG from the kernel CSPRNG. Without this the
     * engine refuses to start a handshake (BR_ERR_NO_RANDOM). */
    if (sys_getrandom(seed, sizeof(seed)) == (long)sizeof(seed)) {
        br_ssl_engine_inject_entropy(&conn->cc.eng, seed, sizeof(seed));
    }
    memset(seed, 0, sizeof(seed));

    br_ssl_client_reset(&conn->cc, host, 0);
    br_sslio_init(&conn->ioc, &conn->cc.eng, sock_read, &conn->fd,
                  sock_write, &conn->fd);
    return conn;
}

long tls_read(struct tls_conn *conn, void *buf, size_t len)
{
    int r;

    if (!conn) {
        return -1;
    }
    r = br_sslio_read(&conn->ioc, buf, len);
    if (r < 0) {
        int err = br_ssl_engine_last_error(&conn->cc.eng);

        /* Servers routinely close an HTTP/1.0 connection without a
         * close_notify alert. BearSSL reports that as an IO error, but for a
         * body stream it is an ordinary end of file. */
        if (tls_error_is_eof(err)) {
            return 0;
        }
        conn->last_error = err;
        return -1;
    }
    return r;
}

long tls_write(struct tls_conn *conn, const void *buf, size_t len)
{
    if (!conn) {
        return -1;
    }
    if (br_sslio_write_all(&conn->ioc, buf, len) < 0 ||
        br_sslio_flush(&conn->ioc) < 0) {
        conn->last_error = br_ssl_engine_last_error(&conn->cc.eng);
        return -1;
    }
    return (long)len;
}

void tls_close(struct tls_conn *conn)
{
    if (!conn) {
        return;
    }
    if (conn->fd >= 0) {
        br_sslio_close(&conn->ioc);
        sys_close(conn->fd);
    }
    if (conn->last_error) {
        g_last_error = conn->last_error;
    }
    free(conn);
}

int tls_error(struct tls_conn *conn)
{
    return conn ? conn->last_error : 0;
}

int tls_last_error(void)
{
    return g_last_error;
}

int tls_error_is_eof(int err)
{
    return err == BR_ERR_OK || err == BR_ERR_IO ||
           err == BR_ERR_RECV_FATAL_ALERT;
}

const char *tls_strerror(int err)
{
    if (err < 0) {
        switch (-err) {
        case EAGAIN:
            return "temporarily unavailable";
        case ECONNREFUSED:
            return "connection refused";
        case EHOSTUNREACH:
            return "host unreachable";
        case ETIMEDOUT:
            return "connection timed out";
        default:
            return "network error";
        }
    }
    switch (err) {
    case BR_ERR_OK:
        return "ok";
    case BR_ERR_BAD_PARAM:
        return "bad parameter";
    case BR_ERR_BAD_STATE:
        return "bad engine state";
    case BR_ERR_UNSUPPORTED_VERSION:
        return "unsupported protocol version";
    case BR_ERR_BAD_VERSION:
        return "bad protocol version";
    case BR_ERR_NO_RANDOM:
        return "no entropy available";
    case BR_ERR_BAD_HANDSHAKE:
        return "bad handshake";
    case BR_ERR_BAD_CIPHER_SUITE:
        return "no usable cipher suite";
    case BR_ERR_BAD_SIGNATURE:
        return "bad signature";
    case BR_ERR_IO:
        return "transport error";
    case BR_ERR_RECV_FATAL_ALERT:
        return "server sent a fatal alert";
    case BR_ERR_SEND_FATAL_ALERT:
        return "fatal alert sent";
    case BR_ERR_X509_EXPIRED:
        return "certificate expired";
    case BR_ERR_X509_BAD_SERVER_NAME:
        return "certificate does not match the host name";
    case BR_ERR_X509_NOT_TRUSTED:
        return "certificate is not trusted";
    case BR_ERR_X509_BAD_SIGNATURE:
        return "certificate signature is invalid";
    default:
        return "TLS error";
    }
}
