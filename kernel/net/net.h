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

/* Finish network configuration (DHCP and the gateway probe) after boot. Runs
 * from the idle loop so the desktop is not held up waiting on the network. */
void net_bringup(void);

/* Poll the NIC receive ring and dispatch any frames. */
void net_poll(void);

/* Internet checksum over a buffer (returns the value in host order). */
uint16_t net_checksum(const void *data, size_t len);

/* Resolve ip to a hardware address, retransmitting for up to timeout_ms. */
bool net_arp_resolve(uint32_t ip, uint8_t mac[6], uint32_t timeout_ms);

/* Transmit an IP packet. Loopback destinations are delivered internally. */
int net_ip_output(const uint8_t *dst_mac, const uint8_t *packet, uint16_t len);

/* Send a UDP datagram (ports in host order). */
int net_udp_send(uint32_t src_ip, uint32_t dst_ip, uint16_t src_port,
                 uint16_t dst_port, const void *payload, uint16_t len);

/* Send a UDP request and wait for a reply addressed to src_port. Returns 0 and
 * fills reply/reply_len/reply_src_ip, or a negative errno. */
int net_udp_exchange(uint32_t src_ip, uint32_t dst_ip, uint16_t dst_port,
                     uint16_t src_port, const void *req, uint16_t req_len,
                     void *reply, uint16_t reply_cap, uint16_t *reply_len,
                     uint32_t timeout_ms, uint32_t *reply_src_ip);

uint32_t net_local_ip(void);
uint32_t net_gateway_ip(void);
uint32_t net_loopback_ip(void);
uint32_t net_dns_ip(void);
void net_mac(uint8_t out[6]);
void net_set_config(uint32_t ip, uint32_t gateway, uint32_t mask,
                    uint32_t dns);

/* Next hop for ip: itself when on-subnet, otherwise the gateway. */
uint32_t net_next_hop(uint32_t ip);
uint32_t net_ip_from_str(const char *s);
void net_ip_to_str(uint32_t ip, char out[16]);

/* Send one ICMP echo request and wait for the reply. Returns 0 and stores the
 * round-trip time, or a negative errno. A zero address targets the gateway. */
int net_ping(uint32_t ip, uint32_t timeout_ms, uint32_t *rtt_ms);

#endif /* ZENKU_NET_H */
