#include <net.h>
#include <compiler.h>
#include <dhcp.h>
#include <e1000.h>
#include <errno.h>
#include <kio.h>
#include <pit.h>
#include <socket.h>
#include <string.h>
#include <tcp.h>
#include <types.h>

#define ETH_HDR_LEN 14
#define ETH_TYPE_IP  0x0800
#define ETH_TYPE_ARP 0x0806

#define ARP_REQUEST 1
#define ARP_REPLY   2

#define IP_PROTO_ICMP 1

#define ICMP_ECHO_REPLY   0
#define ICMP_ECHO_REQUEST 8

#define ARP_CACHE_SIZE 8
#define FRAME_MAX 1536

struct eth_hdr {
    uint8_t dst[6];
    uint8_t src[6];
    uint16_t type;
} __attribute__((packed));

struct arp_hdr {
    uint16_t htype;
    uint16_t ptype;
    uint8_t hlen;
    uint8_t plen;
    uint16_t oper;
    uint8_t sha[6];
    uint32_t spa;
    uint8_t tha[6];
    uint32_t tpa;
} __attribute__((packed));

struct icmp_hdr {
    uint8_t type;
    uint8_t code;
    uint16_t checksum;
    uint16_t id;
    uint16_t seq;
} __attribute__((packed));

static const uint8_t g_bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static uint8_t g_mac[6];
static uint32_t g_ip;
static uint32_t g_gateway;
static uint32_t g_mask;
static uint32_t g_dns;
static uint32_t g_loopback;
static bool g_ready;
static bool g_bringup;

static uint8_t g_tx[FRAME_MAX];
static uint8_t g_rx[FRAME_MAX];

static void net_rx(const uint8_t *frame, uint16_t len);

struct arp_entry {
    uint32_t ip;
    uint8_t mac[6];
    bool valid;
};

static struct arp_entry g_arp[ARP_CACHE_SIZE];

static volatile bool g_reply_seen;
static uint16_t g_ping_id;
static uint16_t g_ping_seq;

static uint16_t g_udp_wait_port;
static uint32_t g_udp_reply_src;
static uint8_t g_udp_reply[2048];
static uint16_t g_udp_reply_len;
static volatile bool g_udp_reply_ready;

static inline uint16_t htons(uint16_t v)
{
    return bswap16(v);
}

static inline uint16_t ntohs(uint16_t v)
{
    return bswap16(v);
}

uint16_t net_checksum(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t sum = 0;

    while (len > 1) {
        sum += (uint32_t)((p[0] << 8) | p[1]);
        p += 2;
        len -= 2;
    }
    if (len) {
        sum += (uint32_t)p[0] << 8;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xFFFF);
}

uint32_t net_ip_from_str(const char *s)
{
    uint32_t parts[4] = {0, 0, 0, 0};
    int idx = 0;

    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + (uint32_t)(*s - '0');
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

void net_ip_to_str(uint32_t ip, char out[16])
{
    static const char digits[] = "0123456789";
    int pos = 0;

    for (int i = 0; i < 4; i++) {
        unsigned value = (ip >> (i * 8)) & 0xFF;
        char tmp[3];
        int n = 0;

        if (value == 0) {
            tmp[n++] = '0';
        }
        while (value) {
            tmp[n++] = digits[value % 10];
            value /= 10;
        }
        while (n > 0) {
            out[pos++] = tmp[--n];
        }
        if (i < 3) {
            out[pos++] = '.';
        }
    }
    out[pos] = '\0';
}

static bool arp_lookup(uint32_t ip, uint8_t *mac)
{
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_arp[i].valid && g_arp[i].ip == ip) {
            memcpy(mac, g_arp[i].mac, 6);
            return true;
        }
    }
    return false;
}

static void arp_store(uint32_t ip, const uint8_t *mac)
{
    int slot = -1;

    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_arp[i].valid && g_arp[i].ip == ip) {
            memcpy(g_arp[i].mac, mac, 6);
            return;
        }
        if (!g_arp[i].valid && slot < 0) {
            slot = i;
        }
    }
    if (slot >= 0) {
        g_arp[slot].ip = ip;
        memcpy(g_arp[slot].mac, mac, 6);
        g_arp[slot].valid = true;
    }
}

static int eth_send(const uint8_t *dst, uint16_t type, const void *payload,
                    uint16_t len)
{
    uint16_t total = (uint16_t)(ETH_HDR_LEN + len);

    if (total > FRAME_MAX) {
        return -EINVAL;
    }
    if (total < 60) {
        total = 60; /* pad to the Ethernet minimum */
    }
    memcpy(g_tx, dst, 6);
    memcpy(g_tx + 6, g_mac, 6);
    g_tx[12] = (uint8_t)(type >> 8);
    g_tx[13] = (uint8_t)type;
    memcpy(g_tx + ETH_HDR_LEN, payload, len);
    if (total > (uint16_t)(ETH_HDR_LEN + len)) {
        memset(g_tx + ETH_HDR_LEN + len, 0,
               total - (uint16_t)(ETH_HDR_LEN + len));
    }
    return e1000_send(g_tx, total);
}

/*
 * IP output. Packets addressed to the loopback address are delivered straight
 * back into the receive path, so ping/ICMP works without a NIC or gateway.
 */
int net_ip_output(const uint8_t *dst_mac, const uint8_t *frame, uint16_t len)
{
    uint32_t dst;

    if (len < 20) {
        return -EINVAL;
    }
    memcpy(&dst, frame + 16, 4);
    if (dst == g_loopback) {
        uint8_t loop[FRAME_MAX];

        if ((uint32_t)len + ETH_HDR_LEN > FRAME_MAX) {
            return -EINVAL;
        }
        memcpy(loop, g_mac, 6);
        memcpy(loop + 6, g_mac, 6);
        loop[12] = (uint8_t)(ETH_TYPE_IP >> 8);
        loop[13] = (uint8_t)ETH_TYPE_IP;
        memcpy(loop + ETH_HDR_LEN, frame, len);
        net_rx(loop, (uint16_t)(ETH_HDR_LEN + len));
        return 0;
    }
    return eth_send(dst_mac, ETH_TYPE_IP, frame, len);
}

static void arp_send_request(uint32_t ip)
{
    struct arp_hdr a;

    a.htype = htons(1);
    a.ptype = htons(ETH_TYPE_IP);
    a.hlen = 6;
    a.plen = 4;
    a.oper = htons(ARP_REQUEST);
    memcpy(a.sha, g_mac, 6);
    a.spa = g_ip;
    memset(a.tha, 0, 6);
    a.tpa = ip;
    eth_send(g_bcast, ETH_TYPE_ARP, &a, sizeof(a));
}

static void handle_arp(const uint8_t *p, uint16_t len)
{
    const struct arp_hdr *a = (const struct arp_hdr *)p;

    if (len < sizeof(struct arp_hdr)) {
        return;
    }
    if (ntohs(a->htype) != 1 || ntohs(a->ptype) != ETH_TYPE_IP ||
        a->hlen != 6 || a->plen != 4) {
        return;
    }
    if (ntohs(a->oper) == ARP_REQUEST && a->tpa == g_ip) {
        struct arp_hdr r;

        r.htype = htons(1);
        r.ptype = htons(ETH_TYPE_IP);
        r.hlen = 6;
        r.plen = 4;
        r.oper = htons(ARP_REPLY);
        memcpy(r.sha, g_mac, 6);
        r.spa = g_ip;
        memcpy(r.tha, a->sha, 6);
        r.tpa = a->spa;
        eth_send(a->sha, ETH_TYPE_ARP, &r, sizeof(r));
    } else if (ntohs(a->oper) == ARP_REPLY) {
        arp_store(a->spa, a->sha);
    }
}

static uint16_t udp_checksum(uint32_t src, uint32_t dst, const uint8_t *udp,
                             uint16_t len)
{
    uint32_t sum = 0;
    const uint8_t *s = (const uint8_t *)&src;
    const uint8_t *d = (const uint8_t *)&dst;
    const uint8_t *p = udp;
    uint16_t n = len;

    sum += (uint32_t)((s[0] << 8) | s[1]);
    sum += (uint32_t)((s[2] << 8) | s[3]);
    sum += (uint32_t)((d[0] << 8) | d[1]);
    sum += (uint32_t)((d[2] << 8) | d[3]);
    sum += NET_IP_PROTO_UDP;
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

int net_udp_send(uint32_t src_ip, uint32_t dst_ip, uint16_t src_port,
                 uint16_t dst_port, const void *payload, uint16_t len)
{
    uint8_t pkt[20 + 8 + 1500];
    uint8_t *udp = pkt + 20;
    uint8_t *iph = pkt;
    uint16_t udplen = (uint16_t)(8 + len);
    uint16_t iplen = (uint16_t)(20 + udplen);
    uint16_t cs;
    uint8_t mac[6];

    if (len > 1500) {
        return -EINVAL;
    }
    udp[0] = (uint8_t)(src_port >> 8);
    udp[1] = (uint8_t)src_port;
    udp[2] = (uint8_t)(dst_port >> 8);
    udp[3] = (uint8_t)dst_port;
    udp[4] = (uint8_t)(udplen >> 8);
    udp[5] = (uint8_t)udplen;
    udp[6] = 0;
    udp[7] = 0;
    if (len) {
        memcpy(udp + 8, payload, len);
    }
    cs = udp_checksum(src_ip, dst_ip, udp, udplen);
    if (cs == 0) {
        cs = 0xFFFF;
    }
    udp[6] = (uint8_t)(cs >> 8);
    udp[7] = (uint8_t)cs;

    iph[0] = 0x45;
    iph[1] = 0;
    iph[2] = (uint8_t)(iplen >> 8);
    iph[3] = (uint8_t)iplen;
    iph[4] = 0;
    iph[5] = 0;
    iph[6] = 0;
    iph[7] = 0;
    iph[8] = 64;
    iph[9] = NET_IP_PROTO_UDP;
    iph[10] = 0;
    iph[11] = 0;
    memcpy(iph + 12, &src_ip, 4);
    memcpy(iph + 16, &dst_ip, 4);
    cs = net_checksum(iph, 20);
    iph[10] = (uint8_t)(cs >> 8);
    iph[11] = (uint8_t)cs;

    if (dst_ip == 0xFFFFFFFFu) {
        memset(mac, 0xFF, 6);
    } else if (dst_ip == g_loopback) {
        memset(mac, 0, 6);
    } else if (!net_arp_resolve(net_next_hop(dst_ip), mac, 2000)) {
        return -EHOSTUNREACH;
    }
    return net_ip_output(mac, pkt, iplen);
}

static void handle_udp(const struct ip_hdr *ip, const uint8_t *p, uint16_t len)
{
    uint16_t sport;
    uint16_t dport;
    uint16_t ulen;
    uint16_t plen;

    if (len < 8) {
        return;
    }
    sport = (uint16_t)((p[0] << 8) | p[1]);
    dport = (uint16_t)((p[2] << 8) | p[3]);
    ulen = (uint16_t)((p[4] << 8) | p[5]);
    if (ulen < 8 || ulen > len) {
        ulen = len;
    }
    if (g_udp_wait_port == 0 || dport != g_udp_wait_port) {
        return;
    }
    plen = (uint16_t)(ulen - 8);
    if (plen > sizeof(g_udp_reply)) {
        plen = sizeof(g_udp_reply);
    }
    memcpy(g_udp_reply, p + 8, plen);
    g_udp_reply_len = plen;
    g_udp_reply_src = ip->src;
    (void)sport;
    g_udp_reply_ready = true;
}

int net_udp_exchange(uint32_t src_ip, uint32_t dst_ip, uint16_t dst_port,
                     uint16_t src_port, const void *req, uint16_t req_len,
                     void *reply, uint16_t reply_cap, uint16_t *reply_len,
                     uint32_t timeout_ms, uint32_t *reply_src_ip)
{
    uint64_t deadline;

    /* Arm the reply filter before transmitting: net_udp_send() polls the NIC
     * while resolving ARP, and a fast reply must not be dropped as unclaimed. */
    g_udp_reply_ready = false;
    g_udp_wait_port = src_port;
    if (net_udp_send(src_ip, dst_ip, src_port, dst_port, req, req_len) != 0) {
        g_udp_wait_port = 0;
        return -EHOSTUNREACH;
    }
    deadline = pit_ticks() + ((uint64_t)timeout_ms * pit_frequency()) / 1000;
    while (pit_ticks() < deadline) {
        net_poll();
        if (g_udp_reply_ready) {
            uint16_t n = g_udp_reply_len;

            if (n > reply_cap) {
                n = reply_cap;
            }
            memcpy(reply, g_udp_reply, n);
            if (reply_len) {
                *reply_len = n;
            }
            if (reply_src_ip) {
                *reply_src_ip = g_udp_reply_src;
            }
            g_udp_wait_port = 0;
            return 0;
        }
        __asm__ volatile("sti; hlt");
    }
    g_udp_wait_port = 0;
    return -ETIMEDOUT;
}

static void handle_icmp(const uint8_t *ethsrc, const struct ip_hdr *ip,
                        const uint8_t *p, uint16_t len)
{
    const struct icmp_hdr *ic = (const struct icmp_hdr *)p;

    if (len < sizeof(struct icmp_hdr)) {
        return;
    }
    if (ic->type == ICMP_ECHO_REQUEST) {
        uint8_t frame[FRAME_MAX];
        uint8_t *iph = frame;
        uint16_t iplen = (uint16_t)(sizeof(struct ip_hdr) + len);
        uint16_t c;

        if (iplen > FRAME_MAX) {
            return;
        }
        memcpy(frame + sizeof(struct ip_hdr), p, len);
        frame[sizeof(struct ip_hdr)] = ICMP_ECHO_REPLY;
        frame[sizeof(struct ip_hdr) + 2] = 0;
        frame[sizeof(struct ip_hdr) + 3] = 0;
        c = net_checksum(frame + sizeof(struct ip_hdr), len);
        frame[sizeof(struct ip_hdr) + 2] = (uint8_t)(c >> 8);
        frame[sizeof(struct ip_hdr) + 3] = (uint8_t)c;

        iph[0] = 0x45;
        iph[1] = 0;
        iph[2] = (uint8_t)(iplen >> 8);
        iph[3] = (uint8_t)iplen;
        iph[4] = 0;
        iph[5] = 0;
        iph[6] = 0;
        iph[7] = 0;
        iph[8] = 64;
        iph[9] = IP_PROTO_ICMP;
        iph[10] = 0;
        iph[11] = 0;
        memcpy(iph + 12, &g_ip, 4);
        memcpy(iph + 16, &ip->src, 4);
        c = net_checksum(iph, sizeof(struct ip_hdr));
        iph[10] = (uint8_t)(c >> 8);
        iph[11] = (uint8_t)c;
        net_ip_output(ethsrc, frame, iplen);
    } else if (ic->type == ICMP_ECHO_REPLY) {
        if (ntohs(ic->id) == g_ping_id && ntohs(ic->seq) == g_ping_seq) {
            g_reply_seen = true;
        }
    }
}

static void handle_ip(const uint8_t *ethsrc, const uint8_t *p, uint16_t len)
{
    const struct ip_hdr *ip = (const struct ip_hdr *)p;
    uint16_t ihl;
    uint16_t total;

    if (len < sizeof(struct ip_hdr)) {
        return;
    }
    if ((ip->ver_ihl >> 4) != 4) {
        return;
    }
    ihl = (uint16_t)((ip->ver_ihl & 0x0F) * 4);
    if (ihl < sizeof(struct ip_hdr) || len < ihl) {
        return;
    }
    if (ip->dst != g_ip && ip->dst != g_loopback &&
        ip->dst != 0xFFFFFFFFu) {
        return;
    }
    total = ntohs(ip->total_len);
    if (total > len) {
        total = len;
    }
    if (ip->proto == IP_PROTO_ICMP) {
        handle_icmp(ethsrc, ip, p + ihl, (uint16_t)(total - ihl));
    } else if (ip->proto == NET_IP_PROTO_TCP) {
        tcp_input(ip, p + ihl, (uint16_t)(total - ihl));
    } else if (ip->proto == NET_IP_PROTO_UDP) {
        handle_udp(ip, p + ihl, (uint16_t)(total - ihl));
    }
}

static void net_rx(const uint8_t *frame, uint16_t len)
{
    uint16_t type;

    if (len < ETH_HDR_LEN) {
        return;
    }
    type = (uint16_t)((frame[12] << 8) | frame[13]);
    if (type == ETH_TYPE_ARP) {
        handle_arp(frame + ETH_HDR_LEN, (uint16_t)(len - ETH_HDR_LEN));
    } else if (type == ETH_TYPE_IP) {
        handle_ip(frame + 6, frame + ETH_HDR_LEN,
                  (uint16_t)(len - ETH_HDR_LEN));
    }
}

void net_poll(void)
{
    static bool in_poll;
    int n;

    if (in_poll) {
        return;
    }
    in_poll = true;
    if (g_ready) {
        while ((n = e1000_receive(g_rx, sizeof(g_rx))) > 0) {
            net_rx(g_rx, (uint16_t)n);
        }
    }
    tcp_tick();
    in_poll = false;
}

bool net_arp_resolve(uint32_t ip, uint8_t mac[6], uint32_t timeout_ms)
{
    uint64_t deadline = pit_ticks() +
                        ((uint64_t)timeout_ms * pit_frequency()) / 1000;
    uint64_t next = 0;

    if (arp_lookup(ip, mac)) {
        return true;
    }
    while (pit_ticks() < deadline) {
        if (pit_ticks() >= next) {
            arp_send_request(ip);
            next = pit_ticks() + pit_frequency() / 2;
        }
        net_poll();
        if (arp_lookup(ip, mac)) {
            return true;
        }
        __asm__ volatile("sti; hlt");
    }
    return arp_lookup(ip, mac);
}

int net_ping(uint32_t ip, uint32_t timeout_ms, uint32_t *rtt_ms)
{
    uint8_t mac[6];
    uint8_t frame[FRAME_MAX];
    uint8_t *iph = frame;
    uint8_t *icmp = frame + sizeof(struct ip_hdr);
    uint16_t icmp_len = 56;
    uint16_t iplen = (uint16_t)(sizeof(struct ip_hdr) + icmp_len);
    uint16_t c;
    uint64_t start;
    uint64_t deadline;

    if (!g_ready) {
        return -ENODEV;
    }
    if (ip == 0) {
        ip = g_gateway;
    }
    if (timeout_ms == 0) {
        timeout_ms = 2000;
    }
    if (ip == g_loopback) {
        memcpy(mac, g_mac, 6);
    } else if (!net_arp_resolve(net_next_hop(ip), mac, timeout_ms)) {
        return -EHOSTUNREACH;
    }

    memset(frame, 0, iplen);
    icmp[0] = ICMP_ECHO_REQUEST;
    g_ping_id = (uint16_t)(pit_ticks() & 0xFFFF);
    g_ping_seq++;
    icmp[4] = (uint8_t)(g_ping_id >> 8);
    icmp[5] = (uint8_t)g_ping_id;
    icmp[6] = (uint8_t)(g_ping_seq >> 8);
    icmp[7] = (uint8_t)g_ping_seq;
    for (int i = 8; i < icmp_len; i++) {
        icmp[i] = (uint8_t)i;
    }
    c = net_checksum(icmp, icmp_len);
    icmp[2] = (uint8_t)(c >> 8);
    icmp[3] = (uint8_t)c;

    iph[0] = 0x45;
    iph[1] = 0;
    iph[2] = (uint8_t)(iplen >> 8);
    iph[3] = (uint8_t)iplen;
    iph[4] = 0;
    iph[5] = 0;
    iph[6] = 0;
    iph[7] = 0;
    iph[8] = 64;
    iph[9] = IP_PROTO_ICMP;
    iph[10] = 0;
    iph[11] = 0;
    {
        uint32_t src_ip = (ip == g_loopback) ? g_loopback : g_ip;

        memcpy(iph + 12, &src_ip, 4);
    }
    memcpy(iph + 16, &ip, 4);
    c = net_checksum(iph, sizeof(struct ip_hdr));
    iph[10] = (uint8_t)(c >> 8);
    iph[11] = (uint8_t)c;

    g_reply_seen = false;
    net_ip_output(mac, frame, iplen);

    start = pit_ticks();
    deadline = start + ((uint64_t)timeout_ms * pit_frequency()) / 1000;
    while (pit_ticks() < deadline) {
        net_poll();
        if (g_reply_seen) {
            uint64_t elapsed = pit_ticks() - start;

            if (rtt_ms) {
                *rtt_ms = (uint32_t)(elapsed * 1000 / pit_frequency());
            }
            return 0;
        }
        __asm__ volatile("sti; hlt");
    }
    return -ETIMEDOUT;
}

void net_init(void)
{
    char addr[16];

    g_loopback = net_ip_from_str("127.0.0.1");
    sock_init();

    if (e1000_init() != 0) {
        kprintf("net: no supported NIC found\n");
        return;
    }
    e1000_get_mac(g_mac);
    g_ip = net_ip_from_str("10.0.2.15");
    g_gateway = net_ip_from_str("10.0.2.2");
    g_mask = net_ip_from_str("255.255.255.0");
    g_dns = net_ip_from_str("10.0.2.3");
    g_ready = true;
    net_ip_to_str(g_ip, addr);
    kprintf("net: %s/24 gw 10.0.2.2 (static)\n", addr);

    /* The address above is a working starting point; the rest (a real DHCP
     * lease and the gateway probe) is done from the idle loop so the boot
     * does not stall on the network. */
    g_bringup = true;
}

void net_bringup(void)
{
    char addr[16];
    uint32_t rtt = 0;
    uint8_t gwmac[6];

    if (!g_bringup) {
        return;
    }
    g_bringup = false;

    if (!g_ready) {
        return;
    }

    /* Prefer a real lease when the network offers one. */
    if (net_dhcp() == 0) {
        net_ip_to_str(g_ip, addr);
        kprintf("net: dhcp lease %s\n", addr);
    } else {
        kprintf("net: dhcp unavailable, using static address\n");
    }

    /* Loopback proves the IPv4/ICMP path without any gateway. */
    if (net_ping(g_loopback, 1000, &rtt) == 0) {
        kprintf("net: loopback ping ok, rtt %u ms\n", rtt);
    } else {
        kprintf("net: loopback ping failed\n");
    }

    /* Resolving the gateway exercises the e1000 transmit and receive rings. */
    if (net_arp_resolve(g_gateway, gwmac, 2500)) {
        kprintf("net: arp gateway ok\n");
    } else {
        kprintf("net: arp gateway unresolved\n");
    }
}

bool net_ready(void)
{
    return g_ready;
}

uint32_t net_local_ip(void)
{
    return g_ip;
}

uint32_t net_gateway_ip(void)
{
    return g_gateway;
}

uint32_t net_loopback_ip(void)
{
    return g_loopback;
}

uint32_t net_dns_ip(void)
{
    return g_dns;
}

void net_mac(uint8_t out[6])
{
    memcpy(out, g_mac, 6);
}

void net_set_config(uint32_t ip, uint32_t gateway, uint32_t mask, uint32_t dns)
{
    g_ip = ip;
    g_gateway = gateway;
    g_mask = mask;
    g_dns = dns;
}

uint32_t net_next_hop(uint32_t ip)
{
    if (ip == g_loopback) {
        return ip;
    }
    if ((ip & g_mask) == (g_ip & g_mask)) {
        return ip;
    }
    return g_gateway;
}
