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

void net_init(void);
bool net_ready(void);

/* Poll the NIC receive ring and dispatch any frames. */
void net_poll(void);

uint32_t net_local_ip(void);
uint32_t net_gateway_ip(void);
uint32_t net_ip_from_str(const char *s);
void net_ip_to_str(uint32_t ip, char out[16]);

/* Send one ICMP echo request and wait for the reply. Returns 0 and stores the
 * round-trip time, or a negative errno. A zero address targets the gateway. */
int net_ping(uint32_t ip, uint32_t timeout_ms, uint32_t *rtt_ms);

#endif /* ZENKU_NET_H */
