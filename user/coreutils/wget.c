#include <stdio.h>
#include <string.h>
#include <zenku.h>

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

int main(long argc, char **argv)
{
    const char *arg = argc > 1 ? argv[1] : "10.0.2.2:8080";
    char host[64];
    const char *path = "/";
    const char *p = arg;
    int port = 80;
    int hn = 0;
    int fd;
    struct zenku_sockaddr_in sa;
    char req[256];
    int reqlen;
    char buf[1024];
    long r;
    long rc;

    while (*p && *p != ':' && *p != '/' && hn < (int)sizeof(host) - 1) {
        host[hn++] = *p++;
    }
    host[hn] = '\0';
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

    fd = (int)sys_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        printf("wget: socket failed (%d)\n", fd);
        return 1;
    }

    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = (unsigned short)(((port & 0xFF) << 8) | ((port >> 8) & 0xFF));
    {
        int numeric = 1;

        for (const char *q = host; *q; q++) {
            if (!((*q >= '0' && *q <= '9') || *q == '.')) {
                numeric = 0;
                break;
            }
        }
        if (numeric) {
            sa.sin_addr = parse_ip(host);
        } else {
            unsigned int ip = 0;
            long rc = sys_resolve(host, &ip);

            if (rc < 0) {
                printf("wget: cannot resolve %s (%ld)\n", host, rc);
                sys_close(fd);
                return 1;
            }
            sa.sin_addr = ip;
        }
    }

    printf("wget: connecting to %s:%d\n", host, port);
    rc = sys_connect(fd, &sa);
    if (rc < 0) {
        printf("wget: connect failed (%ld)\n", rc);
        sys_close(fd);
        return 1;
    }

    reqlen = snprintf(req, sizeof(req),
                      "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n"
                      "\r\n",
                      path, host);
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
