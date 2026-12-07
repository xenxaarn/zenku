#include "fetch.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tls.h"

#define FETCH_URL_MAX 1024
#define FETCH_HOST_MAX 128
#define FETCH_PATH_MAX 768
#define FETCH_LOC_MAX 768
#define FETCH_BUF 4096
#define FETCH_MAX_REDIRECTS 5

/* Set by the most recent fetch_open() failure so callers can report why. */
static int g_last_error;

enum body_mode {
    BODY_EOF,
    BODY_LENGTH,
    BODY_CHUNKED
};

struct fetch {
    int tls;
    int fd;
    struct tls_conn *conn;

    unsigned char buf[FETCH_BUF];
    int buf_pos;
    int buf_len;

    enum body_mode mode;
    unsigned long remaining; /* Content-Length bytes left */
    unsigned long chunk_left; /* bytes left in the current chunk */
    int chunk_done;

    int status;
    int err;
    char url[FETCH_URL_MAX];
    char location[FETCH_LOC_MAX];
    char ctype[128];
};

/* ---- small string helpers (libc has no case-insensitive compares) ------ */

static int ci_eq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ca = a[i];
        char cb = b[i];

        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
    }
    return 1;
}

static const char *ci_find(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);

    for (const char *p = hay; *p; p++) {
        if (ci_eq(p, needle, nl)) {
            return p;
        }
    }
    return NULL;
}

/* ---- URL parsing ------------------------------------------------------- */

struct url {
    int tls;
    int port;
    char host[FETCH_HOST_MAX];
    char path[FETCH_PATH_MAX];
};

static int parse_url(const char *s, struct url *u)
{
    const char *p = s;
    int hn = 0;

    memset(u, 0, sizeof(*u));
    if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    } else if (strncmp(p, "https://", 8) == 0) {
        u->tls = 1;
        p += 8;
    } else if (strstr(p, "://") != NULL) {
        return -1; /* unsupported scheme */
    }

    while (*p && *p != ':' && *p != '/' && *p != '?' && hn < FETCH_HOST_MAX - 1) {
        u->host[hn++] = *p++;
    }
    u->host[hn] = '\0';
    if (hn == 0) {
        return -1;
    }
    if (*p == ':') {
        p++;
        while (*p >= '0' && *p <= '9') {
            u->port = u->port * 10 + (*p - '0');
            p++;
        }
    }
    if (u->port == 0) {
        u->port = u->tls ? 443 : 80;
    }
    if (*p == '/') {
        size_t n = strlen(p);

        if (n >= sizeof(u->path)) {
            return -1;
        }
        memcpy(u->path, p, n + 1);
    } else if (*p == '?') {
        u->path[0] = '/';
        strncpy(u->path + 1, p, sizeof(u->path) - 2);
        u->path[sizeof(u->path) - 1] = '\0';
    } else {
        u->path[0] = '/';
        u->path[1] = '\0';
    }
    return 0;
}

/* Resolve a Location header (absolute or path-relative) against `base`. */
void fetch_resolve(const char *base, const char *loc, char *out, size_t cap)
{
    struct url bu;

    if (strncmp(loc, "http://", 7) == 0 || strncmp(loc, "https://", 8) == 0) {
        strncpy(out, loc, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    if (parse_url(base, &bu) != 0) {
        strncpy(out, loc, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    if (loc[0] == '/') {
        snprintf(out, cap, "%s://%s:%d%s", bu.tls ? "https" : "http", bu.host,
                 bu.port, loc);
    } else {
        /* relative to the directory of the base path */
        char dir[FETCH_PATH_MAX];
        const char *slash;

        strncpy(dir, bu.path, sizeof(dir) - 1);
        dir[sizeof(dir) - 1] = '\0';
        slash = strrchr(dir, '/');
        if (slash) {
            dir[slash - dir + 1] = '\0';
        } else {
            strcpy(dir, "/");
        }
        snprintf(out, cap, "%s://%s:%d%s%s", bu.tls ? "https" : "http",
                 bu.host, bu.port, dir, loc);
    }
}

/* ---- transport --------------------------------------------------------- */

static long raw_read(struct fetch *f, void *buf, size_t len)
{
    for (;;) {
        long r = f->tls ? tls_read(f->conn, buf, len)
                        : sys_recv(f->fd, buf, len);

        if (r == -EAGAIN) {
            sys_yield();
            continue;
        }
        if (r < 0) {
            printf("fetch: read error after body\n");
            if (f->tls) {
                int te = tls_error(f->conn);

                if (te) {
                    g_last_error = te;
                }
            }
            return -1;
        }
        return r; /* 0 means end of stream */
    }
}

static int raw_write(struct fetch *f, const void *buf, size_t len)
{
    if (f->tls) {
        return tls_write(f->conn, buf, len) == (long)len ? 0 : -1;
    }
    size_t off = 0;

    while (off < len) {
        long r = sys_send(f->fd, (const char *)buf + off, len - off);

        if (r == -EAGAIN) {
            sys_yield();
            continue;
        }
        if (r <= 0) {
            return -1;
        }
        off += (size_t)r;
    }
    return 0;
}

static int buf_getc(struct fetch *f)
{
    if (f->buf_pos >= f->buf_len) {
        long n = raw_read(f, f->buf, sizeof(f->buf));

        if (n <= 0) {
            return -1;
        }
        f->buf_pos = 0;
        f->buf_len = (int)n;
    }
    return f->buf[f->buf_pos++];
}

static int read_line(struct fetch *f, char *out, int cap)
{
    int n = 0;

    for (;;) {
        int c = buf_getc(f);

        if (c < 0) {
            return -1;
        }
        if (c == '\n') {
            break;
        }
        if (c == '\r') {
            continue;
        }
        if (n < cap - 1) {
            out[n++] = (char)c;
        }
    }
    out[n] = '\0';
    return n;
}

/* ---- connection + request --------------------------------------------- */

static int resolve_host(const char *host, unsigned int *out)
{
    unsigned int parts[4] = {0, 0, 0, 0};
    int idx = 0;
    const char *s = host;

    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + (unsigned int)(*s - '0');
            if (parts[idx] > 255) {
                break;
            }
            s++;
        } else if (*s == '.') {
            idx++;
            s++;
        } else {
            break;
        }
    }
    if (*s == '\0' && idx == 3) {
        *out = (parts[0] & 0xFF) | ((parts[1] & 0xFF) << 8) |
               ((parts[2] & 0xFF) << 16) | ((parts[3] & 0xFF) << 24);
        return 0;
    }
    return (int)sys_resolve(host, out);
}

static int read_response(struct fetch *f)
{
    char line[1024];
    long clen = -1;
    int chunked = 0;
    const char *sp;
    int code = 0;

    if (read_line(f, line, sizeof(line)) < 0) {
        return -1;
    }
    if (strncmp(line, "HTTP/", 5) != 0) {
        return -1;
    }
    sp = strchr(line, ' ');
    if (sp) {
        code = (int)atol(sp + 1);
    }
    f->status = code;
    f->location[0] = '\0';

    for (;;) {
        const char *colon;
        const char *val;

        if (read_line(f, line, sizeof(line)) < 0) {
            return -1;
        }
        if (line[0] == '\0') {
            break;
        }
        colon = strchr(line, ':');
        if (!colon) {
            continue;
        }
        val = colon + 1;
        while (*val == ' ' || *val == '\t') {
            val++;
        }
        if (ci_eq(line, "Content-Length", 14)) {
            clen = atol(val);
        } else if (ci_eq(line, "Transfer-Encoding", 17)) {
            if (ci_find(val, "chunked")) {
                chunked = 1;
            }
        } else if (ci_eq(line, "Location", 8)) {
            strncpy(f->location, val, sizeof(f->location) - 1);
            f->location[sizeof(f->location) - 1] = '\0';
        } else if (ci_eq(line, "Content-Type", 12)) {
            strncpy(f->ctype, val, sizeof(f->ctype) - 1);
            f->ctype[sizeof(f->ctype) - 1] = '\0';
        }
    }

    if (chunked) {
        f->mode = BODY_CHUNKED;
    } else if (clen >= 0) {
        f->mode = BODY_LENGTH;
        f->remaining = (unsigned long)clen;
    } else {
        f->mode = BODY_EOF;
    }
    return 0;
}

static struct fetch *connect_one(const struct url *u, const char *url_text)
{
    struct fetch *f = (struct fetch *)calloc(1, sizeof(*f));

    if (!f) {
        return NULL;
    }
    f->fd = -1;
    f->tls = u->tls;
    strncpy(f->url, url_text, sizeof(f->url) - 1);

    if (u->tls) {
        f->conn = tls_connect(u->host, (unsigned short)u->port);
        if (!f->conn) {
            f->err = tls_last_error();
            g_last_error = f->err ? f->err : FETCH_ERR_PROTOCOL;
            fetch_close(f);
            return NULL;
        }
    } else {
        struct zenku_sockaddr_in sa;
        unsigned int ip = 0;

        if (resolve_host(u->host, &ip) != 0) {
            f->err = -EHOSTUNREACH;
            g_last_error = f->err;
            fetch_close(f);
            return NULL;
        }
        f->fd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
        if (f->fd < 0) {
            f->err = (int)f->fd;
            g_last_error = f->err;
            fetch_close(f);
            return NULL;
        }
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = (unsigned short)(((u->port & 0xFF) << 8) |
                                       ((u->port >> 8) & 0xFF));
        sa.sin_addr = ip;
        {
            long cr = sys_connect(f->fd, &sa);

            if (cr < 0) {
                f->err = (int)cr;
                g_last_error = f->err;
                fetch_close(f);
                return NULL;
            }
        }
    }

    {
        char req[FETCH_PATH_MAX + 256];
        int n = snprintf(req, sizeof(req),
                         "GET %s HTTP/1.0\r\n"
                         "Host: %s\r\n"
                         "User-Agent: zenku/0.1\r\n"
                         "Accept: text/html,text/plain,*/*\r\n"
                         "Accept-Encoding: identity\r\n"
                         "Connection: close\r\n\r\n",
                         u->path, u->host);

        if (raw_write(f, req, (size_t)n) != 0) {
            if (!g_last_error) {
                g_last_error = f->conn ? tls_error(f->conn) : FETCH_ERR_PROTOCOL;
            }
            if (!g_last_error) {
                g_last_error = FETCH_ERR_PROTOCOL;
            }
            f->err = g_last_error;
            fetch_close(f);
            return NULL;
        }
    }
    if (read_response(f) != 0) {
        if (!g_last_error) {
            g_last_error = f->conn ? tls_error(f->conn) : FETCH_ERR_PROTOCOL;
        }
        if (!g_last_error) {
            g_last_error = FETCH_ERR_PROTOCOL;
        }
        f->err = g_last_error;
        fetch_close(f);
        return NULL;
    }
    return f;
}

struct fetch *fetch_open(const char *url)
{
    char current[FETCH_URL_MAX];
    struct fetch *f = NULL;
    int last_err = FETCH_ERR_BAD_URL;

    if (!url) {
        return NULL;
    }
    strncpy(current, url, sizeof(current) - 1);
    current[sizeof(current) - 1] = '\0';
    g_last_error = 0;

    for (int hop = 0; hop <= FETCH_MAX_REDIRECTS; hop++) {
        struct url u;

        if (parse_url(current, &u) != 0) {
            last_err = FETCH_ERR_BAD_URL;
            break;
        }
        f = connect_one(&u, current);
        if (!f) {
            last_err = FETCH_ERR_PROTOCOL;
            break;
        }
        if (f->status / 100 == 3 && f->location[0]) {
            char next[FETCH_URL_MAX];

            fetch_resolve(current, f->location, next, sizeof(next));            fetch_close(f);
            f = NULL;
            strncpy(current, next, sizeof(current) - 1);
            current[sizeof(current) - 1] = '\0';
            continue;
        }
        return f;
    }

    if (f) {
        return f;
    }
    /* Nothing open: report through a fresh handle is impossible, so callers
     * see NULL and can query fetch_last_error(). */
    if (!g_last_error) {
        g_last_error = last_err;
    }
    return NULL;
}

/* ---- body -------------------------------------------------------------- */

static long chunked_read(struct fetch *f, void *dst, size_t len)
{
    if (f->chunk_done) {
        return 0;
    }
    if (f->chunk_left == 0) {
        char line[64];
        unsigned long sz = 0;

        if (read_line(f, line, sizeof(line)) < 0) {
            f->err = FETCH_ERR_PROTOCOL;
            return -1;
        }
        for (int i = 0; line[i] && line[i] != ';'; i++) {
            int c = line[i];
            int d = (c >= '0' && c <= '9') ? c - '0'
                    : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                    : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                             : -1;

            if (d < 0) {
                break;
            }
            sz = sz * 16 + (unsigned long)d;
        }
        if (sz == 0) {
            char trailer[256];

            do {
                if (read_line(f, trailer, sizeof(trailer)) < 0) {
                    break;
                }
            } while (trailer[0]);
            f->chunk_done = 1;
            return 0;
        }
        f->chunk_left = sz;
    }

    if (f->buf_pos < f->buf_len) {
        size_t avail = (size_t)(f->buf_len - f->buf_pos);
        size_t n = avail < len ? avail : len;

        if (n > f->chunk_left) {
            n = f->chunk_left;
        }
        memcpy(dst, f->buf + f->buf_pos, n);
        f->buf_pos += (int)n;
        f->chunk_left -= n;
        if (f->chunk_left == 0) {
            buf_getc(f);
            buf_getc(f);
        }
        return (long)n;
    }

    {
        size_t want = len < f->chunk_left ? len : (size_t)f->chunk_left;
        long r = raw_read(f, dst, want);

        if (r < 0) {
            f->err = FETCH_ERR_PROTOCOL;
            return -1;
        }
        if (r == 0) {
            f->chunk_done = 1;
            return 0;
        }
        f->chunk_left -= (unsigned long)r;
        if (f->chunk_left == 0) {
            buf_getc(f);
            buf_getc(f);
        }
        return r;
    }
}

long fetch_read(struct fetch *f, void *dst, size_t len)
{
    if (!f || len == 0) {
        return 0;
    }
    if (f->err) {
        return -1;
    }
    if (f->mode == BODY_CHUNKED) {
        /* Chunked framing lives in f->buf too, so it must parse the buffer
         * itself rather than take the raw shortcut below. */
        return chunked_read(f, dst, len);
    }
    if (f->buf_pos < f->buf_len) {
        size_t avail = (size_t)(f->buf_len - f->buf_pos);
        size_t n = avail < len ? avail : len;

        /* Bytes left over from header parsing are part of the body; they
         * must count against Content-Length or the stream looks truncated
         * at the end (even though every byte arrived). */
        if (f->mode == BODY_LENGTH) {
            if (f->remaining == 0) {
                return 0;
            }
            if (n > f->remaining) {
                n = (size_t)f->remaining;
            }
            f->remaining -= (unsigned long)n;
        }
        memcpy(dst, f->buf + f->buf_pos, n);
        f->buf_pos += (int)n;
        return (long)n;
    }
    if (f->mode == BODY_LENGTH) {
        size_t want;
        long r;

        if (f->remaining == 0) {
            return 0;
        }
        want = len < f->remaining ? len : (size_t)f->remaining;
        r = raw_read(f, dst, want);
        if (r < 0) {
            f->err = FETCH_ERR_PROTOCOL;
            return -1;
        }
        if (r == 0) {
            if (f->remaining > 0) {
                /* The peer closed before sending the promised body. */
                f->err = FETCH_ERR_PROTOCOL;
                g_last_error = f->err;
                return -1;
            }
            return 0;
        }
        f->remaining -= (unsigned long)r;
        return r;
    }
    {
        long r = raw_read(f, dst, len);

        if (r < 0) {
            f->err = FETCH_ERR_PROTOCOL;
            return -1;
        }
        return r;
    }
}

const char *fetch_url(struct fetch *f)
{
    return f ? f->url : "";
}

const char *fetch_content_type(struct fetch *f)
{
    return f ? f->ctype : "";
}

int fetch_status(struct fetch *f)
{
    return f ? f->status : 0;
}

int fetch_error(struct fetch *f)
{
    return f ? f->err : FETCH_ERR_BAD_URL;
}

int fetch_last_error(void)
{
    return g_last_error;
}

const char *fetch_strerror(int err)
{
    switch (err) {
    case FETCH_ERR_BAD_URL:
        return "malformed or unsupported URL";
    case FETCH_ERR_NO_MEM:
        return "out of memory";
    case FETCH_ERR_PROTOCOL:
        return "protocol or transport error";
    case FETCH_ERR_REDIRECT:
        return "too many redirects";
    case FETCH_ERR_HTTP:
        return "HTTP error";
    default:
        return tls_strerror(err);
    }
}

void fetch_close(struct fetch *f)
{
    if (!f) {
        return;
    }
    if (f->conn) {
        tls_close(f->conn);
    } else if (f->fd >= 0) {
        sys_close(f->fd);
    }
    free(f);
}
