#include <dns.h>
#include <errno.h>
#include <net.h>
#include <pit.h>
#include <string.h>
#include <types.h>

#define DNS_PORT 53
#define DNS_TYPE_A 1
#define DNS_CLASS_IN 1

/* A tiny per-boot cache. Resolving through slirp can take seconds on the
 * first lookup of a name, and installers resolve the same release host more
 * than once (retries, then the browser). */
#define DNS_CACHE_MAX 8
struct dns_cache_entry {
    char name[64];
    uint32_t ip;
};
static struct dns_cache_entry g_dns_cache[DNS_CACHE_MAX];
static int g_dns_cache_next;

static uint32_t dns_cache_lookup(const char *name)
{
    for (int i = 0; i < DNS_CACHE_MAX; i++) {
        if (g_dns_cache[i].name[0] &&
            strcmp(g_dns_cache[i].name, name) == 0) {
            return g_dns_cache[i].ip;
        }
    }
    return 0;
}

static void dns_cache_store(const char *name, uint32_t ip)
{
    size_t len = strlen(name);

    if (len == 0 || len >= sizeof(g_dns_cache[0].name) || ip == 0) {
        return;
    }
    memcpy(g_dns_cache[g_dns_cache_next].name, name, len + 1);
    g_dns_cache[g_dns_cache_next].ip = ip;
    g_dns_cache_next = (g_dns_cache_next + 1) % DNS_CACHE_MAX;
}

static int skip_name(const uint8_t *p, uint16_t len, uint16_t off)
{
    while (off < len) {
        uint8_t c = p[off];

        if (c == 0) {
            return off + 1;
        }
        if ((c & 0xC0) == 0xC0) {
            return off + 2;
        }
        off = (uint16_t)(off + 1 + c);
    }
    return -1;
}

int net_dns_resolve(const char *name, uint32_t *ip_out)
{
    uint8_t query[512];
    uint8_t reply[512];
    uint16_t qlen = 0;
    uint16_t rlen = 0;
    uint16_t id = (uint16_t)(pit_ticks() & 0xFFFF);
    uint16_t src_port = (uint16_t)(0x8000 | (id & 0x3FFF));
    uint32_t server = net_dns_ip();
    const char *p;
    uint16_t ancount;
    uint16_t off;
    int i;

    if (!ip_out || !name || !*name) {
        return -EINVAL;
    }
    {
        uint32_t cached = dns_cache_lookup(name);

        if (cached) {
            *ip_out = cached;
            return 0;
        }
    }
    if (server == 0) {
        server = net_ip_from_str("10.0.2.3");
    }

    memset(query, 0, sizeof(query));
    query[0] = (uint8_t)(id >> 8);
    query[1] = (uint8_t)id;
    query[2] = 0x01; /* recursion desired */
    query[5] = 1;    /* qdcount = 1 */
    qlen = 12;

    p = name;
    while (*p) {
        const char *dot = p;
        uint8_t label;

        while (*dot && *dot != '.') {
            dot++;
        }
        label = (uint8_t)(dot - p);
        if (label == 0 || label > 63 ||
            (size_t)(qlen + label + 2) >= sizeof(query)) {
            return -EINVAL;
        }
        query[qlen++] = label;
        memcpy(query + qlen, p, label);
        qlen += label;
        p = *dot ? dot + 1 : dot;
    }
    query[qlen++] = 0;
    query[qlen++] = 0;
    query[qlen++] = DNS_TYPE_A;
    query[qlen++] = 0;
    query[qlen++] = DNS_CLASS_IN;

    {
        int ok = 0;

        /* slirp answers occasionally arrive several seconds late; a second
         * attempt normally hits its cache and returns at once. */
        for (int attempt = 0; attempt < 2 && !ok; attempt++) {
            ok = net_udp_exchange(net_local_ip(), server, DNS_PORT, src_port,
                                  query, qlen, reply, sizeof(reply), &rlen,
                                  8000, NULL) == 0;
        }
        if (!ok) {
            return -ETIMEDOUT;
        }
    }
    if (rlen < 12) {
        return -EIO;
    }
    ancount = (uint16_t)((reply[6] << 8) | reply[7]);
    if (ancount == 0) {
        return -ENOENT;
    }

    {
        int noff = skip_name(reply, rlen, 12);

        if (noff < 0) {
            return -EIO;
        }
        off = (uint16_t)(noff + 4); /* qtype + qclass */
    }

    for (i = 0; i < ancount; i++) {
        uint16_t type;
        uint16_t rdlen;
        int noff = skip_name(reply, rlen, off);

        if (noff < 0 || noff + 10 > (int)rlen) {
            return -EIO;
        }
        off = (uint16_t)noff;
        type = (uint16_t)((reply[off] << 8) | reply[off + 1]);
        rdlen = (uint16_t)((reply[off + 8] << 8) | reply[off + 9]);
        off = (uint16_t)(off + 10);
        if (type == DNS_TYPE_A && rdlen == 4 && off + 4 <= rlen) {
            memcpy(ip_out, reply + off, 4);
            dns_cache_store(name, *ip_out);
            return 0;
        }
        off = (uint16_t)(off + rdlen);
    }
    return -ENOENT;
}
