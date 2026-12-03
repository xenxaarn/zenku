#ifndef ZENKU_NET_H
#define ZENKU_NET_H

#include <types.h>

/*
 * Minimal IPv4 stack for slice 1: Ethernet + ARP + IPv4 + ICMP, with a static
 * address for QEMU/UTM user-mode networking (10.0.2.0/24). TCP, DHCP, DNS, and
 * sockets arrive in later slices.
 *
 * IP addresses are held in "network order": the 32-bit value whose in-memory
 * byte layout is a.b.c.d, so it can be memcpy'd straight into packet headers.
 */

#define NET_IP_PROTO_ICMP 1
#define NET_IP_PROTO_TCP  6
#define NET_IP_PROTO_UDP  17

#define NET_ETH_ALEN 6

struct ip_hdr {
    uint8_t ver_ihl;
    uint8_t tos;
    uint16_t total_len;
    uint16_t id;
    uint16_t flags_frag;
    uint8_t ttl;
    uint8_t proto;
    uint16_t checksum;
    uint32_t src;
    uint32_t dst;
} __attribute__((packed));

void net_init(void);
bool net_ready(void);

/* Poll the NIC receive ring and dispatch any frames. */
void net_poll(void);

/* Internet checksum over a buffer (returns the value in host order). */
uint16_t net_checksum(const void *data, size_t len);

/* Resolve ip to a hardware address, retransmitting for up to timeout_ms. */
bool net_arp_resolve(uint32_t ip, uint8_t mac[6], uint32_t timeout_ms);

/* Transmit an IP packet. Loopback destinations are delivered internally. */
int net_ip_output(const uint8_t *dst_mac, const uint8_t *packet, uint16_t len);

uint32_t net_local_ip(void);
uint32_t net_gateway_ip(void);
uint32_t net_loopback_ip(void);

/* Next hop for ip: itself when on-subnet, otherwise the gateway. */
uint32_t net_next_hop(uint32_t ip);
uint32_t net_ip_from_str(const char *s);
void net_ip_to_str(uint32_t ip, char out[16]);

/* Send one ICMP echo request and wait for the reply. Returns 0 and stores the
 * round-trip time, or a negative errno. A zero address targets the gateway. */
int net_ping(uint32_t ip, uint32_t timeout_ms, uint32_t *rtt_ms);

#endif /* ZENKU_NET_H */
