#include <dhcp.h>
#include <errno.h>
#include <kio.h>
#include <net.h>
#include <pit.h>
#include <string.h>
#include <types.h>

#define DHCP_SERVER_PORT 67
#define DHCP_CLIENT_PORT 68
#define DHCP_MAGIC 0x63825363u

#define DHCP_DISCOVER 1
#define DHCP_OFFER    2
#define DHCP_REQUEST  3
#define DHCP_ACK      5

struct dhcp_msg {
    uint8_t op;
    uint8_t htype;
    uint8_t hlen;
    uint8_t hops;
    uint32_t xid;
    uint16_t secs;
    uint16_t flags;
    uint32_t ciaddr;
    uint32_t yiaddr;
    uint32_t siaddr;
    uint32_t giaddr;
    uint8_t chaddr[16];
    uint8_t sname[64];
    uint8_t file[128];
    uint32_t magic;
    uint8_t options[312];
} __attribute__((packed));

static uint8_t *opt_add(uint8_t *p, uint8_t code, uint8_t len,
                        const void *data)
{
    *p++ = code;
    *p++ = len;
    if (len) {
        memcpy(p, data, len);
    }
    return p + len;
}

static const uint8_t *opt_find(const uint8_t *opt, uint16_t len, uint8_t code)
{
    uint16_t i = 0;

    while (i < len) {
        uint8_t c = opt[i];

        if (c == 255) {
            break;
        }
        if (c == 0) {
            i++;
            continue;
        }
        if (i + 1 >= len) {
            break;
        }
        if (c == code) {
            return &opt[i + 2];
        }
        i = (uint16_t)(i + 2 + opt[i + 1]);
    }
    return NULL;
}

static uint16_t build_request(struct dhcp_msg *m, uint8_t type,
                              uint32_t xid, uint32_t requested,
                              uint32_t server_id, const uint8_t *mac)
{
    uint8_t *p;

    memset(m, 0, sizeof(*m));
    m->op = 1;
    m->htype = 1;
    m->hlen = 6;
    m->xid = xid;
    m->flags = 0x8000; /* broadcast reply */
    memcpy(m->chaddr, mac, 6);
    m->magic = 0x63825363u;

    p = m->options;
    p = opt_add(p, 53, 1, &type); /* message type */
    if (type == DHCP_REQUEST && requested) {
        p = opt_add(p, 50, 4, &requested); /* requested IP */
        if (server_id) {
            p = opt_add(p, 54, 4, &server_id); /* server identifier */
        }
    }
    {
        static const uint8_t params[] = {1, 3, 6, 15, 51, 54};
        static const uint8_t hostname[] = "zenku";

        p = opt_add(p, 55, sizeof(params), params);
        p = opt_add(p, 12, sizeof(hostname) - 1, hostname);
    }
    *p++ = 255;
    return (uint16_t)((uint8_t *)p - (uint8_t *)m);
}

int net_dhcp(void)
{
    struct dhcp_msg req;
    struct dhcp_msg reply;
    uint8_t mac[6];
    uint16_t len;
    uint32_t xid = 0x5A4B0000u | (uint32_t)(pit_ticks() & 0xFFFF);
    uint32_t offered = 0;
    uint32_t server = 0;
    uint32_t mask = 0;
    uint32_t gateway = 0;
    uint32_t dns = 0;
    const uint8_t *o;
    int attempt;

    net_mac(mac);

    for (attempt = 0; attempt < 3 && offered == 0; attempt++) {
        int rc;

        len = build_request(&req, DHCP_DISCOVER, xid, 0, 0, mac);
        rc = net_udp_exchange(0, 0xFFFFFFFFu, DHCP_SERVER_PORT,
                              DHCP_CLIENT_PORT, &req, len, &reply,
                              sizeof(reply), &len, 3000, NULL);
        if (rc != 0) {
            continue;
        }
        if (reply.op != 2) {
            continue;
        }
        offered = reply.yiaddr;
        o = opt_find(reply.options,
                     (uint16_t)(len - sizeof(struct dhcp_msg) +
                                sizeof(reply.options)), 54);
        if (o) {
            memcpy(&server, o, 4);
        }
    }
    if (offered == 0) {
        return -ETIMEDOUT;
    }

    for (attempt = 0; attempt < 3; attempt++) {
        len = build_request(&req, DHCP_REQUEST, xid, offered, server, mac);
        if (net_udp_exchange(0, 0xFFFFFFFFu, DHCP_SERVER_PORT,
                             DHCP_CLIENT_PORT, &req, len, &reply,
                             sizeof(reply), &len, 3000, NULL) != 0) {
            continue;
        }
        if (reply.op != 2) {
            continue;
        }
        o = opt_find(reply.options,
                     (uint16_t)(len - sizeof(struct dhcp_msg) +
                                sizeof(reply.options)), 1);
        if (o) {
            memcpy(&mask, o, 4);
        }
        o = opt_find(reply.options,
                     (uint16_t)(len - sizeof(struct dhcp_msg) +
                                sizeof(reply.options)), 3);
        if (o) {
            memcpy(&gateway, o, 4);
        }
        o = opt_find(reply.options,
                     (uint16_t)(len - sizeof(struct dhcp_msg) +
                                sizeof(reply.options)), 6);
        if (o) {
            memcpy(&dns, o, 4);
        }
        if (reply.yiaddr) {
            offered = reply.yiaddr;
        }
        break;
    }

    net_set_config(offered, gateway, mask, dns);
    return 0;
}
