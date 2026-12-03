#ifndef ZENKU_SOCKET_H
#define ZENKU_SOCKET_H

#include <types.h>

#define AF_INET      2
#define SOCK_STREAM  1
#define SOCK_DGRAM   2

#define ZENKU_SOL_SOCKET    1
#define ZENKU_SO_REUSEADDR  2

struct socket;

void sock_init(void);
struct socket *sock_alloc(int type);
void sock_free(struct socket *s);

int sock_bind(struct socket *s, uint32_t ip, uint16_t port);
int sock_listen(struct socket *s, int backlog);
struct socket *sock_accept(struct socket *s, uint32_t *ip, uint16_t *port);
int sock_connect(struct socket *s, uint32_t ip, uint16_t port);
int sock_send(struct socket *s, const void *buf, size_t len);
int64_t sock_recv(struct socket *s, void *buf, size_t len);
int sock_close(struct socket *s);
short sock_poll(struct socket *s, short events);

#endif /* ZENKU_SOCKET_H */
