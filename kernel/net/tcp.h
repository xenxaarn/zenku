#ifndef ZENKU_TCP_H
#define ZENKU_TCP_H

#include <net.h>
#include <types.h>

#define TCP_FIN 0x01
#define TCP_SYN 0x02
#define TCP_RST 0x04
#define TCP_PSH 0x08
#define TCP_ACK 0x10
#define TCP_URG 0x20

struct tcp_hdr {
    uint16_t src_port;
    uint16_t dst_port;
    uint32_t seq;
    uint32_t ack;
    uint8_t data_off;
    uint8_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent;
} __attribute__((packed));

struct tcp_conn;

void tcp_init(void);

/* Allocate/free a connection slot. */
struct tcp_conn *tcp_alloc(void);
void tcp_free(struct tcp_conn *c);

int tcp_connect(struct tcp_conn *c, uint32_t remote_ip, uint16_t remote_port);
int tcp_listen(struct tcp_conn *c, uint32_t local_ip, uint16_t local_port);
struct tcp_conn *tcp_accept(struct tcp_conn *listener, uint32_t *peer_ip,
                            uint16_t *peer_port);

/* Queue up to len bytes; returns the number accepted or -errno. */
int tcp_send(struct tcp_conn *c, const void *buf, size_t len);
/* Copy up to len buffered bytes; returns the count, 0 if none yet. */
int64_t tcp_recv(struct tcp_conn *c, void *buf, size_t len);

int tcp_close(struct tcp_conn *c);

bool tcp_readable(struct tcp_conn *c);
bool tcp_writable(struct tcp_conn *c);
bool tcp_peer_closed(struct tcp_conn *c);
bool tcp_connected(struct tcp_conn *c);

/* Periodic retransmit/cleanup; call from net_poll(). */
void tcp_tick(void);

/* Called from the IP layer for protocol 6. */
void tcp_input(const struct ip_hdr *ip, const uint8_t *seg, uint16_t len);

#endif /* ZENKU_TCP_H */
