#ifndef ZENKU_COMPAT_NSU_BASE64_H
#define ZENKU_COMPAT_NSU_BASE64_H
#include <stddef.h>
#include <stdint.h>
#include <nsutils/errors.h>
nsuerror nsu_base64_encode_alloc(const uint8_t *src, size_t srclen, char **dst, size_t *dstlen);
nsuerror nsu_base64_encode(const uint8_t *src, size_t srclen, uint8_t *dst, size_t *dstlen);
nsuerror nsu_base64_encode_url(const uint8_t *src, size_t srclen, uint8_t *dst, size_t *dstlen);
nsuerror nsu_base64_decode_alloc(const uint8_t *src, size_t srclen, uint8_t **dst, size_t *dstlen);
nsuerror nsu_base64_decode_alloc_url(const uint8_t *src, size_t srclen, uint8_t **dst, size_t *dstlen);
#endif
