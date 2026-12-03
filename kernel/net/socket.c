#include <socket.h>
#include <errno.h>
#include <string.h>
#include <tcp.h>
#include <types.h>
#include <zenku_abi.h>

#define SOCK_MAX 32

/* sockaddr ports arrive in network order; connections store host order. */
static uint16_t ntohs16(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

struct socket {
    bool used;
    int type;
    bool listening;
    uint32_t bound_ip;
    uint16_t bound_port;
    struct tcp_conn *tcp;
};

static struct socket g_socks[SOCK_MAX];

void sock_init(void)
{
    memset(g_socks, 0, sizeof(g_socks));
    tcp_init();
}

struct socket *sock_alloc(int type)
{
    for (int i = 0; i < SOCK_MAX; i++) {
        struct tcp_conn *c;

        if (g_socks[i].used) {
            continue;
        }
        c = tcp_alloc();
        if (!c) {
            return NULL;
        }
        memset(&g_socks[i], 0, sizeof(g_socks[i]));
        g_socks[i].used = true;
        g_socks[i].type = type;
        g_socks[i].tcp = c;
        return &g_socks[i];
    }
    return NULL;
}

void sock_free(struct socket *s)
{
    if (!s) {
        return;
    }
    if (s->tcp) {
        tcp_free(s->tcp);
    }
    s->used = false;
}

int sock_bind(struct socket *s, uint32_t ip, uint16_t port)
{
    if (!s) {
        return -EINVAL;
    }
    s->bound_ip = ip;
    s->bound_port = ntohs16(port);
    return 0;
}

int sock_listen(struct socket *s, int backlog)
{
    int rc;

    (void)backlog;
    if (!s || s->type != SOCK_STREAM) {
        return -EINVAL;
    }
    rc = tcp_listen(s->tcp, s->bound_ip, s->bound_port);
    if (rc == 0) {
        s->listening = true;
    }
    return rc;
}

struct socket *sock_accept(struct socket *s, uint32_t *ip, uint16_t *port)
{
    struct tcp_conn *c;
    struct socket *n;

    if (!s || !s->listening) {
        return NULL;
    }
    c = tcp_accept(s->tcp, ip, port);
    if (!c) {
        return NULL;
    }
    n = sock_alloc(SOCK_STREAM);
    if (!n) {
        return NULL;
    }
    tcp_free(n->tcp);
    n->tcp = c;
    return n;
}

int sock_connect(struct socket *s, uint32_t ip, uint16_t port)
{
    if (!s || s->type != SOCK_STREAM) {
        return -EINVAL;
    }
    return tcp_connect(s->tcp, ip, ntohs16(port));
}

int sock_send(struct socket *s, const void *buf, size_t len)
{
    if (!s) {
        return -EINVAL;
    }
    return tcp_send(s->tcp, buf, len);
}

int64_t sock_recv(struct socket *s, void *buf, size_t len)
{
    if (!s) {
        return -EINVAL;
    }
    return tcp_recv(s->tcp, buf, len);
}

int sock_close(struct socket *s)
{
    if (!s) {
        return -EINVAL;
    }
    tcp_close(s->tcp);
    sock_free(s);
    return 0;
}

short sock_poll(struct socket *s, short events)
{
    short revents = 0;

    if (!s) {
        return ZENKU_POLLNVAL;
    }
    if ((events & ZENKU_POLLIN) && tcp_readable(s->tcp)) {
        revents |= ZENKU_POLLIN;
    }
    if ((events & ZENKU_POLLOUT) && tcp_writable(s->tcp)) {
        revents |= ZENKU_POLLOUT;
    }
    return revents;
}
