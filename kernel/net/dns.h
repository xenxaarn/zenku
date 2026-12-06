#ifndef ZENKU_DNS_H
#define ZENKU_DNS_H

#include <types.h>

/* Resolve a hostname to an IPv4 address (network byte order). */
int net_dns_resolve(const char *name, uint32_t *ip_out);

#endif /* ZENKU_DNS_H */
