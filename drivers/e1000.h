#ifndef ZENKU_E1000_H
#define ZENKU_E1000_H

#include <types.h>

/* Bring up the first Intel e1000-family NIC found on the PCI bus. */
int e1000_init(void);
bool e1000_ready(void);
void e1000_get_mac(uint8_t out[6]);

/* Transmit one Ethernet frame (without the FCS). Returns 0 or -errno. */
int e1000_send(const void *frame, uint16_t len);

/* Copy the next received frame into buf (capacity cap). Returns the frame
 * length, 0 when no frame is waiting, or a negative errno. */
int e1000_receive(void *buf, uint16_t cap);

#endif /* ZENKU_E1000_H */
