/*
 * Zenku port of NetSurf: libnsutils shims and a zlib stub.
 *
 * libnsutils provides monotonic time, base64 and positional I/O. The real
 * library is not vendored; the small surface NetSurf uses is implemented here
 * on top of Zenku's syscalls. zlib is stubbed: NetSurf only reaches for it to
 * load gzip-compressed message/hash data, which the port does not ship.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <nsutils/errors.h>
#include <nsutils/time.h>
#include <nsutils/base64.h>
#include <nsutils/unistd.h>
#include <zlib.h>
#include <zenku.h>

nsuerror nsu_getmonotonic_ms(uint64_t *ms)
{
    struct zenku_timespec ts;

    if (!ms) {
        return NSUERROR_BAD_PARAMETER;
    }
    if (sys_clock_gettime(1, &ts) < 0) {
        *ms = sys_getticks();
        return NSUERROR_OK;
    }
    *ms = (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
    return NSUERROR_OK;
}

ssize_t nsu_pread(int fd, void *buf, size_t count, off_t offset)
{
    if (sys_lseek(fd, offset, 0) < 0) {
        return -1;
    }
    return (ssize_t)sys_read(fd, buf, count);
}

ssize_t nsu_pwrite(int fd, const void *buf, size_t count, off_t offset)
{
    if (sys_lseek(fd, offset, 0) < 0) {
        return -1;
    }
    return (ssize_t)sys_write(fd, buf, count);
}

/* ---- base64 ------------------------------------------------------------ */

static const char b64_std[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char b64_url[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

static size_t b64_encode(const uint8_t *src, size_t srclen, char *dst,
                         int url)
{
    const char *tab = url ? b64_url : b64_std;
    size_t i, o = 0;

    for (i = 0; i + 2 < srclen; i += 3) {
        uint32_t v = ((uint32_t)src[i] << 16) | ((uint32_t)src[i + 1] << 8) |
                     src[i + 2];
        dst[o++] = tab[(v >> 18) & 0x3f];
        dst[o++] = tab[(v >> 12) & 0x3f];
        dst[o++] = tab[(v >> 6) & 0x3f];
        dst[o++] = tab[v & 0x3f];
    }
    if (i < srclen) {
        uint32_t v = (uint32_t)src[i] << 16;
        dst[o++] = tab[(v >> 18) & 0x3f];
        if (i + 1 < srclen) {
            v |= (uint32_t)src[i + 1] << 8;
            dst[o++] = tab[(v >> 12) & 0x3f];
            dst[o++] = tab[(v >> 6) & 0x3f];
            if (!url) {
                dst[o++] = '=';
            }
        } else {
            dst[o++] = tab[(v >> 12) & 0x3f];
            if (!url) {
                dst[o++] = '=';
                dst[o++] = '=';
            }
        }
    }
    dst[o] = '\0';
    return o;
}

nsuerror nsu_base64_encode(const uint8_t *src, size_t srclen, uint8_t *dst,
                           size_t *dstlen)
{
    size_t need;

    if (!src || !dst || !dstlen) {
        return NSUERROR_BAD_PARAMETER;
    }
    need = ((srclen + 2) / 3) * 4 + 1;
    if (*dstlen < need) {
        return NSUERROR_NOMEM;
    }
    *dstlen = b64_encode(src, srclen, (char *)dst, 0);
    return NSUERROR_OK;
}

nsuerror nsu_base64_encode_url(const uint8_t *src, size_t srclen,
                               uint8_t *dst, size_t *dstlen)
{
    size_t need;

    if (!src || !dst || !dstlen) {
        return NSUERROR_BAD_PARAMETER;
    }
    need = ((srclen + 2) / 3) * 4 + 1;
    if (*dstlen < need) {
        return NSUERROR_NOMEM;
    }
    *dstlen = b64_encode(src, srclen, (char *)dst, 1);
    return NSUERROR_OK;
}

nsuerror nsu_base64_encode_alloc(const uint8_t *src, size_t srclen,
                                 char **dst, size_t *dstlen)
{
    size_t need;
    char *out;

    if (!src || !dst || !dstlen) {
        return NSUERROR_BAD_PARAMETER;
    }
    need = ((srclen + 2) / 3) * 4 + 1;
    out = (char *)malloc(need);
    if (!out) {
        return NSUERROR_NOMEM;
    }
    *dstlen = b64_encode(src, srclen, out, 0);
    *dst = out;
    return NSUERROR_OK;
}

static int b64_val(char c, int url)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (url) {
        if (c == '-') {
            return 62;
        }
        if (c == '_') {
            return 63;
        }
    } else {
        if (c == '+') {
            return 62;
        }
        if (c == '/') {
            return 63;
        }
    }
    return -1;
}

static nsuerror b64_decode(const uint8_t *src, size_t srclen, uint8_t **dst,
                           size_t *dstlen, int url)
{
    uint8_t *out;
    size_t i, o = 0;
    uint32_t acc = 0;
    int nbits = 0;

    if (!src || !dst || !dstlen) {
        return NSUERROR_BAD_PARAMETER;
    }
    out = (uint8_t *)malloc(srclen / 4 * 3 + 4);
    if (!out) {
        return NSUERROR_NOMEM;
    }
    for (i = 0; i < srclen; i++) {
        int v = b64_val((char)src[i], url);

        if (v < 0) {
            continue; /* skip padding / whitespace */
        }
        acc = (acc << 6) | (uint32_t)v;
        nbits += 6;
        if (nbits >= 8) {
            nbits -= 8;
            out[o++] = (uint8_t)((acc >> nbits) & 0xff);
        }
    }
    *dst = out;
    *dstlen = o;
    return NSUERROR_OK;
}

nsuerror nsu_base64_decode_alloc(const uint8_t *src, size_t srclen,
                                 uint8_t **dst, size_t *dstlen)
{
    return b64_decode(src, srclen, dst, dstlen, 0);
}

nsuerror nsu_base64_decode_alloc_url(const uint8_t *src, size_t srclen,
                                     uint8_t **dst, size_t *dstlen)
{
    return b64_decode(src, srclen, dst, dstlen, 1);
}

/* ---- zlib stubs -------------------------------------------------------- */

int inflateInit2_(z_stream *strm, int windowBits, const char *version,
                  int stream_size)
{
    (void)strm;
    (void)windowBits;
    (void)version;
    (void)stream_size;
    return Z_OK;
}

int inflate(z_stream *strm, int flush)
{
    (void)strm;
    (void)flush;
    return Z_DATA_ERROR;
}

int inflateEnd(z_stream *strm)
{
    (void)strm;
    return Z_OK;
}

int deflateInit2_(z_stream *strm, int level, int method, int windowBits,
                  int memLevel, int strategy, const char *version,
                  int stream_size)
{
    (void)strm;
    (void)level;
    (void)method;
    (void)windowBits;
    (void)memLevel;
    (void)strategy;
    (void)version;
    (void)stream_size;
    return Z_STREAM_ERROR;
}

int deflate(z_stream *strm, int flush)
{
    (void)strm;
    (void)flush;
    return Z_STREAM_ERROR;
}

int deflateEnd(z_stream *strm)
{
    (void)strm;
    return Z_OK;
}

int compress(Bytef *dest, uLongf *destLen, const Bytef *source,
             uLong sourceLen)
{
    (void)dest;
    (void)destLen;
    (void)source;
    (void)sourceLen;
    return Z_DATA_ERROR;
}

int uncompress(Bytef *dest, uLongf *destLen, const Bytef *source,
               uLong sourceLen)
{
    (void)dest;
    (void)destLen;
    (void)source;
    (void)sourceLen;
    return Z_DATA_ERROR;
}

uLong crc32(uLong crc, const Bytef *buf, uInt len)
{
    (void)buf;
    (void)len;
    return crc;
}

gzFile gzopen(const char *path, const char *mode)
{
    (void)path;
    (void)mode;
    return NULL;
}

int gzread(gzFile file, void *buf, unsigned len)
{
    (void)file;
    (void)buf;
    (void)len;
    return -1;
}

int gzclose(gzFile file)
{
    (void)file;
    return Z_OK;
}

char *gzgets(gzFile file, char *buf, int len)
{
    (void)file;
    (void)buf;
    (void)len;
    return NULL;
}

const char *gzerror(gzFile file, int *errnum)
{
    (void)file;
    if (errnum) {
        *errnum = Z_DATA_ERROR;
    }
    return "zlib not available";
}
