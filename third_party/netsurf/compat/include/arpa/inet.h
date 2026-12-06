#ifndef ZENKU_COMPAT_ARPA_INET_H
#define ZENKU_COMPAT_ARPA_INET_H
#include <stdint.h>
#include <netinet/in.h>
int inet_aton(const char *cp, struct in_addr *inp);
in_addr_t inet_addr(const char *cp);
in_addr_t inet_network(const char *cp);
int inet_pton(int af, const char *src, void *dst);
const char *inet_ntop(int af, const void *src, char *dst, uint32_t size);
char *inet_ntoa(struct in_addr in);
#endif
