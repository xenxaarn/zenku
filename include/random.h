#ifndef ZENKU_RANDOM_H
#define ZENKU_RANDOM_H

#include <types.h>

/* Seed the kernel CSPRNG from the RTC, the timer, the cycle counter, and
 * RDRAND when the CPU supports it. Safe to call once during boot. */
void random_init(void);

/* Fill `buf` with `len` cryptographically strong pseudo-random bytes. */
void random_bytes(void *buf, size_t len);

#endif /* ZENKU_RANDOM_H */
