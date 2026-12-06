#ifndef ZENKU_COMPAT_NSU_ENDIAN_H
#define ZENKU_COMPAT_NSU_ENDIAN_H
#include <stdint.h>
#define nsu_bswap16(x) __builtin_bswap16((uint16_t)(x))
#define nsu_bswap32(x) __builtin_bswap32((uint32_t)(x))
#define nsu_bswap64(x) __builtin_bswap64((uint64_t)(x))
#define nsu_htons(x) __builtin_bswap16((uint16_t)(x))
#define nsu_ntohs(x) __builtin_bswap16((uint16_t)(x))
#define nsu_htonl(x) __builtin_bswap32((uint32_t)(x))
#define nsu_ntohl(x) __builtin_bswap32((uint32_t)(x))
static inline int endian_host_is_le(void)
{
    return 1;
}
#endif
