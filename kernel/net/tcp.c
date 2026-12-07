#include <tcp.h>
#include <compiler.h>
#include <errno.h>
#include <io.h>
#include <kio.h>
#include <pit.h>
#include <string.h>
#include <types.h>

#define TCP_MAX_CONNS 16
/* The advertised window is 16 bits (no window scaling), so the buffer
 * cannot be 65536: that would truncate to a zero window when empty. */
#define TCP_RXBUF 65535
#define TCP_TXBUF 16384
#define TCP_MSS 1460
#define TCP_RTO_TICKS 30 /* 300 ms at 100 Hz */
#define TCP_MAX_RETRIES 8

enum {
    TCP_CLOSED = 0,
    TCP_LISTEN,
    TCP_SYN_SENT,
    TCP_SYN_RECEIVED,
    TCP_ESTABLISHED,
    TCP_FIN_WAIT_1,
    TCP_FIN_WAIT_2,
    TCP_CLOSE_WAIT,
    TCP_LAST_ACK,
    TCP_TIME_WAIT,
};

struct tcp_conn {
    bool used;
    uint8_t state;
    uint32_t local_ip;
    uint32_t remote_ip;
    uint16_t local_port;
    uint16_t remote_port;
    uint32_t iss;
    uint32_t snd_una;
    uint32_t snd_nxt;
    uint32_t rcv_nxt;
    uint16_t peer_wnd;
    uint8_t rx[TCP_RXBUF];
    uint32_t rx_len;
    bool rx_eof;
    uint8_t tx[TCP_TXBUF];
    uint32_t tx_len;
    uint64_t last_tx_tick;
    int retries;
    bool fin_sent;
    bool accepted;
};

static struct tcp_conn g_conns[TCP_MAX_CONNS];
static uint32_t g_iss = 0x10000;
static uint16_t g_ephemeral = 40000;

static inline uint16_t htons(uint16_t v)
{
    return bswap16(v);
}

static inline uint16_t ntohs(uint16_t v)
{
    return bswap16(v);
}

static inline uint32_t htonl(uint32_t v)
{
    return bswap32(v);
}

static inline uint32_t ntohl(uint32_t v)
{
    return bswap32(v);
}

void tcp_init(void)
{
    memset(g_conns, 0, sizeof(g_conns));
}

struct tcp_conn *tcp_alloc(void)
{
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        if (!g_conns[i].used) {
            memset(&g_conns[i], 0, sizeof(g_conns[i]));
            g_conns[i].used = true;
            g_conns[i].peer_wnd = 0xFFFF;
            return &g_conns[i];
        }
    }
    return NULL;
}

void tcp_free(struct tcp_conn *c)
{
    if (c) {
        c->used = false;
    }
}

bool tcp_connected(struct tcp_conn *c)
{
    return c && c->state == TCP_ESTABLISHED;
}

bool tcp_readable(struct tcp_conn *c)
{
    return c && (c->rx_len > 0 || c->rx_eof ||
                 c->state == TCP_CLOSE_WAIT || c->state == TCP_CLOSED);
}

bool tcp_writable(struct tcp_conn *c)
{
    return c && c->state == TCP_ESTABLISHED && c->tx_len < TCP_TXBUF;
}

bool tcp_peer_closed(struct tcp_conn *c)
{
    return c && c->rx_eof;
}

static struct tcp_conn *find_conn(uint16_t local_port, uint32_t remote_ip,
                                  uint16_t remote_port)
{
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        struct tcp_conn *c = &g_conns[i];

        if (c->used && c->state != TCP_LISTEN &&
            c->local_port == local_port && c->remote_ip == remote_ip &&
            c->remote_port == remote_port) {
            return c;
        }
    }
    return NULL;
}

static struct tcp_conn *find_listener(uint16_t local_port)
{
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        struct tcp_conn *c = &g_conns[i];

        if (c->used && c->state == TCP_LISTEN &&
            c->local_port == local_port) {
            return c;
        }
    }
    return NULL;
}

static uint16_t tcp_checksum(uint32_t src, uint32_t dst, const uint8_t *seg,
                             uint16_t len)
{
    uint32_t sum = 0;
    const uint8_t *s = (const uint8_t *)&src;
    const uint8_t *d = (const uint8_t *)&dst;
    const uint8_t *p = seg;
    uint16_t n = len;

    sum += (uint32_t)((s[0] << 8) | s[1]);
    sum += (uint32_t)((s[2] << 8) | s[3]);
    sum += (uint32_t)((d[0] << 8) | d[1]);
    sum += (uint32_t)((d[2] << 8) | d[3]);
    sum += NET_IP_PROTO_TCP;
    sum += len;
    while (n > 1) {
        sum += (uint32_t)((p[0] << 8) | p[1]);
        p += 2;
        n -= 2;
    }
    if (n) {
        sum += (uint32_t)p[0] << 8;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFF);
}

static int tcp_send_segment(struct tcp_conn *c, uint32_t seq,
                            const uint8_t *data, uint16_t len, uint8_t flags)
{
    uint8_t seg[20 + TCP_MSS];
    uint8_t pkt[20 + 20 + TCP_MSS];
    struct tcp_hdr *t = (struct tcp_hdr *)seg;
    uint8_t *iph = pkt;
    uint16_t iplen;
    uint16_t seglen;
    uint16_t wnd;
    uint16_t cs;
    uint8_t mac[6];

    if (len > TCP_MSS) {
        len = TCP_MSS;
    }
    t->src_port = htons(c->local_port);
    t->dst_port = htons(c->remote_port);
    t->seq = htonl(seq);
    t->ack = htonl(c->rcv_nxt);
    t->data_off = (uint8_t)((20 / 4) << 4);
    t->flags = flags;
    wnd = (uint16_t)(TCP_RXBUF - c->rx_len);
    t->window = htons(wnd);
    t->checksum = 0;
    t->urgent = 0;
    if (len) {
        memcpy(seg + 20, data, len);
    }
    seglen = (uint16_t)(20 + len);
    cs = tcp_checksum(c->local_ip, c->remote_ip, seg, seglen);
    seg[16] = (uint8_t)(cs >> 8);
    seg[17] = (uint8_t)cs;

    iplen = (uint16_t)(20 + seglen);
    iph[0] = 0x45;
    iph[1] = 0;
    iph[2] = (uint8_t)(iplen >> 8);
    iph[3] = (uint8_t)iplen;
    iph[4] = 0;
    iph[5] = 0;
    iph[6] = 0;
    iph[7] = 0;
    iph[8] = 64;
    iph[9] = NET_IP_PROTO_TCP;
    iph[10] = 0;
    iph[11] = 0;
    memcpy(iph + 12, &c->local_ip, 4);
    memcpy(iph + 16, &c->remote_ip, 4);
    cs = net_checksum(iph, 20);
    iph[10] = (uint8_t)(cs >> 8);
    iph[11] = (uint8_t)cs;
    memcpy(pkt + 20, seg, seglen);

    memset(mac, 0, 6);
    if (c->remote_ip != net_loopback_ip() &&
        !net_arp_resolve(net_next_hop(c->remote_ip), mac, 2000)) {
        return -EHOSTUNREACH;
    }
    return net_ip_output(mac, pkt, iplen);
}

static void tcp_output(struct tcp_conn *c)
{
    uint16_t seglen;

    if (c->state != TCP_ESTABLISHED && c->state != TCP_CLOSE_WAIT &&
        c->state != TCP_FIN_WAIT_1 && c->state != TCP_FIN_WAIT_2 &&
        c->state != TCP_LAST_ACK) {
        return;
    }
    if (c->snd_nxt != c->snd_una || c->tx_len == 0) {
        return; /* stop-and-wait: one segment in flight */
    }
    seglen = c->tx_len > TCP_MSS ? TCP_MSS : (uint16_t)c->tx_len;
    if (seglen > c->peer_wnd) {
        seglen = c->peer_wnd;
    }
    if (seglen == 0) {
        return;
    }
    {
        /* Advance snd_nxt before transmitting: the loopback path delivers the
         * segment (and its ACK) synchronously, before we return here. */
        uint32_t seq = c->snd_nxt;

        c->snd_nxt += seglen;
        (void)tcp_send_segment(c, seq, c->tx, seglen, TCP_ACK | TCP_PSH);
    }
    c->last_tx_tick = pit_ticks();
}

static int tcp_wait_state(struct tcp_conn *c, uint8_t want, uint64_t timeout_ms)
{
    uint64_t start = pit_ticks();
    uint64_t deadline = start +
                        ((uint64_t)timeout_ms * pit_frequency()) / 1000;

    while (pit_ticks() < deadline) {
        net_poll();
        if (c->state == want) {
            return 0;
        }
        if (c->state == TCP_CLOSED) {
            /* Retry exhaustion closes the connection; only a peer RST is a
             * genuine refusal. */
            return c->retries > TCP_MAX_RETRIES ? -ETIMEDOUT
                                                : -ECONNREFUSED;
        }
        __asm__ volatile("sti; hlt");
    }
    return -ETIMEDOUT;
}

int tcp_connect(struct tcp_conn *c, uint32_t remote_ip, uint16_t remote_port)
{
    int rc;

    if (!c) {
        return -EINVAL;
    }
    c->remote_ip = remote_ip;
    c->remote_port = remote_port;
    c->local_ip = (remote_ip == net_loopback_ip()) ? net_loopback_ip()
                                                  : net_local_ip();
    c->local_port = g_ephemeral++;
    c->iss = g_iss;
    g_iss += 0x1000;
    c->snd_una = c->iss;
    c->snd_nxt = c->iss;
    c->rcv_nxt = 0;
    c->peer_wnd = 0xFFFF;
    c->retries = 0;
    c->state = TCP_SYN_SENT;

    c->snd_nxt = c->iss + 1;
    if (tcp_send_segment(c, c->iss, NULL, 0, TCP_SYN) != 0) {
        c->state = TCP_CLOSED;
        return -EHOSTUNREACH;
    }
    c->last_tx_tick = pit_ticks();

    while (c->state == TCP_SYN_SENT) {
        rc = tcp_wait_state(c, TCP_ESTABLISHED, 1000);
        if (rc == 0) {
            return 0;
        }
        if (rc == -ECONNREFUSED) {
            return rc;
        }
        if (++c->retries > TCP_MAX_RETRIES) {
            c->state = TCP_CLOSED;
            return -ETIMEDOUT;
        }
        (void)tcp_send_segment(c, c->iss, NULL, 0, TCP_SYN);
        c->snd_nxt = c->iss + 1;
        c->last_tx_tick = pit_ticks();
    }
    return c->state == TCP_ESTABLISHED ? 0 : -ETIMEDOUT;
}

int tcp_listen(struct tcp_conn *c, uint32_t local_ip, uint16_t local_port)
{
    if (!c) {
        return -EINVAL;
    }
    c->local_ip = local_ip;
    c->local_port = local_port;
    c->state = TCP_LISTEN;
    return 0;
}

struct tcp_conn *tcp_accept(struct tcp_conn *listener, uint32_t *peer_ip,
                            uint16_t *peer_port)
{
    if (!listener || listener->state != TCP_LISTEN) {
        return NULL;
    }
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        struct tcp_conn *c = &g_conns[i];

        if (c->used && !c->accepted &&
            (c->state == TCP_SYN_RECEIVED || c->state == TCP_ESTABLISHED) &&
            c->local_port == listener->local_port) {
            c->accepted = true;
            if (peer_ip) {
                *peer_ip = c->remote_ip;
            }
            if (peer_port) {
                *peer_port = c->remote_port;
            }
            return c;
        }
    }
    return NULL;
}

int tcp_send(struct tcp_conn *c, const void *buf, size_t len)
{
    size_t space;
    size_t n;
    uint64_t f;

    if (!c) {
        return -EINVAL;
    }
    if (c->state != TCP_ESTABLISHED && c->state != TCP_CLOSE_WAIT) {
        return -EPIPE;
    }
    f = irq_save();
    space = TCP_TXBUF - c->tx_len;
    n = len < space ? len : space;
    if (n == 0) {
        irq_restore(f);
        return -EAGAIN;
    }
    memcpy(c->tx + c->tx_len, buf, n);
    c->tx_len += (uint32_t)n;
    tcp_output(c);
    irq_restore(f);
    return (int)n;
}

int64_t tcp_recv(struct tcp_conn *c, void *buf, size_t len)
{
    size_t n;
    uint64_t f;

    if (!c) {
        return -EINVAL;
    }
    f = irq_save();
    if (c->rx_len == 0) {
        irq_restore(f);
        return c->rx_eof ? 0 : -EAGAIN;
    }
    n = len < c->rx_len ? len : c->rx_len;
    memcpy(buf, c->rx, n);
    if (n < c->rx_len) {
        memmove(c->rx, c->rx + n, c->rx_len - n);
    }
    c->rx_len -= (uint32_t)n;
    /* The receive window opened; let the peer know. This must stay inside
     * the IRQ-excluded region: the timer ISR sends ACKs too and the e1000
     * transmit ring is not safe for two interleaved senders (a garbled
     * segment can make the peer reset the connection). */
    (void)tcp_send_segment(c, c->snd_nxt, NULL, 0, TCP_ACK);
    irq_restore(f);
    return (int64_t)n;
}

int tcp_close(struct tcp_conn *c)
{
    uint64_t f;

    if (!c) {
        return -EINVAL;
    }
    f = irq_save();
    if (c->state == TCP_ESTABLISHED || c->state == TCP_CLOSE_WAIT ||
        c->state == TCP_SYN_RECEIVED) {
        uint32_t seq = c->snd_nxt;

        c->snd_nxt++;
        (void)tcp_send_segment(c, seq, NULL, 0, TCP_ACK | TCP_FIN);
        c->fin_sent = true;
        c->last_tx_tick = pit_ticks();
        if (c->state == TCP_ESTABLISHED) {
            c->state = TCP_FIN_WAIT_1;
        } else {
            c->state = TCP_LAST_ACK;
        }
    } else {
        c->state = TCP_CLOSED;
    }
    irq_restore(f);
    return 0;
}

void tcp_tick(void)
{
    static bool in_tick;

    if (in_tick) {
        return;
    }
    in_tick = true;
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        struct tcp_conn *c = &g_conns[i];

        if (!c->used || c->state == TCP_LISTEN) {
            continue;
        }
        if (pit_ticks() - c->last_tx_tick <= TCP_RTO_TICKS) {
            continue;
        }

        if (c->state == TCP_SYN_SENT) {
            (void)tcp_send_segment(c, c->iss, NULL, 0, TCP_SYN);
            c->snd_nxt = c->iss + 1;
            c->last_tx_tick = pit_ticks();
        } else if (c->state == TCP_SYN_RECEIVED) {
            (void)tcp_send_segment(c, c->iss, NULL, 0, TCP_SYN | TCP_ACK);
            c->snd_nxt = c->iss + 1;
            c->last_tx_tick = pit_ticks();
        } else if (c->tx_len > 0 && c->snd_nxt != c->snd_una) {
            uint16_t seglen = c->tx_len > TCP_MSS ? TCP_MSS
                                                  : (uint16_t)c->tx_len;

            (void)tcp_send_segment(c, c->snd_una, c->tx, seglen,
                                   TCP_ACK | TCP_PSH);
            c->last_tx_tick = pit_ticks();
        } else if (c->fin_sent && c->snd_nxt != c->snd_una) {
            (void)tcp_send_segment(c, c->snd_una, NULL, 0, TCP_ACK | TCP_FIN);
            c->last_tx_tick = pit_ticks();
        } else {
            continue;
        }

        if (++c->retries > TCP_MAX_RETRIES) {
            c->state = TCP_CLOSED;
        }
    }
    in_tick = false;
}

void tcp_input(const struct ip_hdr *ip, const uint8_t *seg, uint16_t len)
{
    const struct tcp_hdr *t = (const struct tcp_hdr *)seg;
    uint16_t sport;
    uint16_t dport;
    uint32_t seq;
    uint32_t ack;
    uint16_t hlen;
    uint16_t dlen;
    uint8_t flags;
    struct tcp_conn *c;

    if (len < 20) {
        return;
    }
    sport = ntohs(t->src_port);
    dport = ntohs(t->dst_port);
    seq = ntohl(t->seq);
    ack = ntohl(t->ack);
    hlen = (uint16_t)((t->data_off >> 4) * 4);
    flags = t->flags;
    if (hlen < 20 || hlen > len) {
        return;
    }
    dlen = (uint16_t)(len - hlen);

    c = find_conn(dport, ip->src, sport);
    if (!c) {
        struct tcp_conn *listener = find_listener(dport);

        if (listener && (flags & TCP_SYN) && !(flags & TCP_ACK)) {
            struct tcp_conn *n = tcp_alloc();

            if (!n) {
                return;
            }
            n->local_ip = listener->local_ip;
            n->remote_ip = ip->src;
            n->local_port = dport;
            n->remote_port = sport;
            n->rcv_nxt = seq + 1;
            n->iss = g_iss;
            g_iss += 0x1000;
            n->snd_una = n->iss;
            n->snd_nxt = n->iss;
            n->peer_wnd = ntohs(t->window);
            n->state = TCP_SYN_RECEIVED;
            (void)tcp_send_segment(n, n->iss, NULL, 0, TCP_SYN | TCP_ACK);
            n->snd_nxt = n->iss + 1;
            n->last_tx_tick = pit_ticks();
        }
        return;
    }

    if (flags & TCP_RST) {
        c->state = TCP_CLOSED;
        return;
    }

    if (flags & TCP_ACK) {
        if (ack > c->snd_una && ack <= c->snd_nxt) {
            uint32_t acked = ack - c->snd_una;

            if (acked >= c->tx_len) {
                c->tx_len = 0;
            } else {
                memmove(c->tx, c->tx + acked, c->tx_len - acked);
                c->tx_len -= acked;
            }
            c->snd_una = ack;
            c->retries = 0;
        }
        if (c->state == TCP_SYN_SENT && (flags & TCP_SYN)) {
            c->rcv_nxt = seq + 1;
            c->snd_una = ack;
            c->state = TCP_ESTABLISHED;
            (void)tcp_send_segment(c, c->snd_nxt, NULL, 0, TCP_ACK);
        } else if (c->state == TCP_SYN_RECEIVED && ack == c->snd_nxt) {
            c->state = TCP_ESTABLISHED;
        } else if (c->state == TCP_FIN_WAIT_1 && ack == c->snd_nxt) {
            c->state = TCP_FIN_WAIT_2;
        } else if (c->state == TCP_LAST_ACK && ack == c->snd_nxt) {
            c->state = TCP_CLOSED;
        }
    }

    if (dlen > 0 && c->state != TCP_CLOSED) {
        if (seq == c->rcv_nxt) {
            uint16_t space = (uint16_t)(TCP_RXBUF - c->rx_len);

            if (dlen <= space) {
                memcpy(c->rx + c->rx_len, seg + hlen, dlen);
                c->rx_len += dlen;
                c->rcv_nxt += dlen;
            }
            /* If the segment does not fit, keep rcv_nxt where it is and let
             * the ACK below advertise the current window. Consuming only
             * part of a segment while acknowledging all of it silently
             * corrupts the stream (TLS then fails with a bad MAC). */
        }
        (void)tcp_send_segment(c, c->snd_nxt, NULL, 0, TCP_ACK);
    }

    if ((flags & TCP_FIN) && c->state != TCP_CLOSED) {
        if (seq + dlen == c->rcv_nxt) {
            c->rcv_nxt = seq + dlen + 1;
            c->rx_eof = true;
            (void)tcp_send_segment(c, c->snd_nxt, NULL, 0, TCP_ACK);
            if (c->state == TCP_ESTABLISHED) {
                c->state = TCP_CLOSE_WAIT;
            } else if (c->state == TCP_FIN_WAIT_1 ||
                       c->state == TCP_FIN_WAIT_2) {
                c->state = TCP_TIME_WAIT;
            }
        } else {
            /* Out-of-order FIN: earlier data is still missing. Keep
             * rcv_nxt where it is so those bytes can be retransmitted;
             * accepting this FIN would silently truncate the stream. */
            (void)tcp_send_segment(c, c->snd_nxt, NULL, 0, TCP_ACK);
        }
    }

    tcp_output(c);
}
