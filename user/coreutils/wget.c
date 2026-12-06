#include <stdio.h>
#include <string.h>
#include <zenku.h>

#include "tls.h"

static unsigned int parse_ip(const char *s)
{
    unsigned int parts[4] = {0, 0, 0, 0};
    int idx = 0;

    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + (unsigned int)(*s - '0');
            s++;
        } else if (*s == '.') {
            idx++;
            s++;
        } else {
            break;
        }
    }
    return (parts[0] & 0xFF) | ((parts[1] & 0xFF) << 8) |
           ((parts[2] & 0xFF) << 16) | ((parts[3] & 0xFF) << 24);
}

static int host_is_numeric(const char *host)
{
    for (const char *q = host; *q; q++) {
        if (!((*q >= '0' && *q <= '9') || *q == '.')) {
            return 0;
        }
    }
    return 1;
}

static int resolve_host(const char *host, unsigned int *out)
{
    if (host_is_numeric(host)) {
        *out = parse_ip(host);
        return 0;
    }
    return (int)sys_resolve(host, out);
}

static int fetch_plain(const char *host, int port, const char *req, int reqlen)
{
    struct zenku_sockaddr_in sa;
    unsigned int ip = 0;
    char buf[2048];
    long r;
    int fd;

    if (resolve_host(host, &ip) != 0) {
        printf("wget: cannot resolve %s\n", host);
        return 1;
    }
    fd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        printf("wget: socket failed (%d)\n", fd);
        return 1;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = (unsigned short)(((port & 0xFF) << 8) | ((port >> 8) & 0xFF));
    sa.sin_addr = ip;

    printf("wget: connecting to %s:%d\n", host, port);
    if (sys_connect(fd, &sa) < 0) {
        printf("wget: connect failed\n");
        sys_close(fd);
        return 1;
    }
    sys_send(fd, req, (size_t)reqlen);
    while ((r = sys_recv(fd, buf, sizeof(buf))) != 0) {
        if (r < 0) {
            if (r == -11) { /* EAGAIN: let the kernel pump the NIC */
                sys_yield();
                continue;
            }
            printf("wget: recv failed (%ld)\n", r);
            break;
        }
        sys_write(1, buf, (size_t)r);
    }
    sys_close(fd);
    return 0;
}

static int fetch_tls(const char *host, int port, const char *req, int reqlen)
{
    struct tls_conn *conn;
    char buf[2048];
    long r;

    printf("wget: connecting to %s:%d (TLS)\n", host, port);
    conn = tls_connect(host, (unsigned short)port);
    if (!conn) {
        printf("wget: TLS connect failed\n");
        return 1;
    }
    if (tls_write(conn, req, (size_t)reqlen) != reqlen) {
        printf("wget: TLS write failed: %s\n", tls_strerror(tls_error(conn)));
        tls_close(conn);
        return 1;
    }
    while ((r = tls_read(conn, buf, sizeof(buf))) > 0) {
        sys_write(1, buf, (size_t)r);
    }
    if (r < 0) {
        int err = tls_error(conn);

        if (!tls_error_is_eof(err)) {
            printf("\nwget: TLS error: %s\n", tls_strerror(err));
        }
    }
    tls_close(conn);
    return 0;
}

int main(long argc, char **argv)
{
    const char *arg = argc > 1 ? argv[1] : "http://10.0.2.2:8080/";
    const char *p = arg;
    char host[128];
    const char *path = "/";
    int port = 0;
    int use_tls = 0;
    int hn = 0;
    char req[512];
    int reqlen;

    if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    } else if (strncmp(p, "https://", 8) == 0) {
        use_tls = 1;
        p += 8;
    }

    while (*p && *p != ':' && *p != '/' && hn < (int)sizeof(host) - 1) {
        host[hn++] = *p++;
    }
    host[hn] = '\0';
    if (hn == 0) {
        printf("wget: no host in URL\n");
        return 1;
    }
    if (*p == ':') {
        port = 0;
        p++;
        while (*p >= '0' && *p <= '9') {
            port = port * 10 + (*p - '0');
            p++;
        }
    }
    if (*p == '/') {
        path = p;
    }
    if (port == 0) {
        port = use_tls ? 443 : 80;
    }

    reqlen = snprintf(req, sizeof(req),
                      "GET %s HTTP/1.0\r\nHost: %s\r\n"
                      "User-Agent: zenku/0.1\r\nConnection: close\r\n\r\n",
                      path, host);

    if (use_tls) {
        return fetch_tls(host, port, req, reqlen);
    }
    return fetch_plain(host, port, req, reqlen);
}
