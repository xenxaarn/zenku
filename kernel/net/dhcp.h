#ifndef ZENKU_DHCP_H
#define ZENKU_DHCP_H

#include <types.h>

/* Acquire an IPv4 lease (address, gateway, netmask, DNS) and apply it to the
 * network stack. Returns 0 on success or a negative errno. */
int net_dhcp(void);

#endif /* ZENKU_DHCP_H */
