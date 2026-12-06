#include <random.h>

#include <pit.h>
#include <rtc.h>
#include <string.h>

/*
 * Kernel CSPRNG: a ChaCha20 keystream seeded once at boot from the available
 * entropy sources. The key never leaves the kernel; the block counter is the
 * only thing that advances, so the keystream is a strong PRNG. It is used to
 * seed user-space crypto (BearSSL's DRBG) through the getrandom syscall.
 *
 * The boot-time seed is not a hardware entropy source: the RTC, the PIT tick
 * count, and the cycle counter are all observable. RDRAND is mixed in when
 * the CPU provides it, which is the case on most real hardware.
 */

#define CHACHA_ROUNDS 10

static uint32_t g_key[8];
static uint32_t g_nonce[3];
static uint32_t g_counter;
static bool g_ready;

static inline uint32_t rotl32(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static inline void store32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline uint64_t rdtsc(void)
{
    uint32_t lo;
    uint32_t hi;

    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static inline void quarter_round(uint32_t *x, int a, int b, int c, int d)
{
    x[a] += x[b];
    x[d] = rotl32(x[d] ^ x[a], 16);
    x[c] += x[d];
    x[b] = rotl32(x[b] ^ x[c], 12);
    x[a] += x[b];
    x[d] = rotl32(x[d] ^ x[a], 8);
    x[c] += x[d];
    x[b] = rotl32(x[b] ^ x[c], 7);
}

static void chacha20_block(const uint32_t key[8], uint32_t counter,
                           const uint32_t nonce[3], uint8_t out[64])
{
    static const uint32_t sigma[4] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u
    };
    uint32_t s[16];
    uint32_t x[16];
    int i;

    for (i = 0; i < 4; i++) {
        s[i] = sigma[i];
    }
    for (i = 0; i < 8; i++) {
        s[4 + i] = key[i];
    }
    s[12] = counter;
    s[13] = nonce[0];
    s[14] = nonce[1];
    s[15] = nonce[2];
    memcpy(x, s, sizeof(x));

    for (i = 0; i < CHACHA_ROUNDS; i++) {
        quarter_round(x, 0, 4, 8, 12);
        quarter_round(x, 1, 5, 9, 13);
        quarter_round(x, 2, 6, 10, 14);
        quarter_round(x, 3, 7, 11, 15);
        quarter_round(x, 0, 5, 10, 15);
        quarter_round(x, 1, 6, 11, 12);
        quarter_round(x, 2, 7, 8, 13);
        quarter_round(x, 3, 4, 9, 14);
    }
    for (i = 0; i < 16; i++) {
        store32le(out + i * 4, x[i] + s[i]);
    }
}

/* splitmix64: turns a counter into well-mixed 64-bit words for seeding. */
static uint64_t splitmix64(uint64_t *state)
{
    uint64_t z;

    *state += 0x9E3779B97F4A7C15ull;
    z = *state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static int cpu_has_rdrand(void)
{
    uint32_t eax = 1;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    __asm__ volatile("cpuid"
                     : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     :
                     : "memory");
    (void)ebx;
    (void)edx;
    return (ecx & (1u << 30)) != 0;
}

static uint64_t rdrand64(void)
{
    uint64_t value = 0;
    uint8_t ok;

    __asm__ volatile("rdrand %0; setc %1" : "=r"(value), "=qm"(ok));
    return ok ? value : 0;
}

void random_init(void)
{
    uint64_t seed;
    uint64_t s;
    struct rtc_time rt;
    uint8_t block[64];
    int i;

    seed = rdtsc();
    seed ^= pit_ticks() * 0x2545F4914F6CDD1Dull;
    if (rtc_read(&rt) == 0) {
        seed ^= (uint64_t)rt.second << 0;
        seed ^= (uint64_t)rt.minute << 8;
        seed ^= (uint64_t)rt.hour << 16;
        seed ^= (uint64_t)rt.day << 24;
        seed ^= (uint64_t)rt.month << 32;
        seed ^= (uint64_t)rt.year << 40;
    }
    if (cpu_has_rdrand()) {
        seed ^= rdrand64();
        seed ^= rdrand64() << 17;
    }

    s = seed;
    for (i = 0; i < 8; i++) {
        uint64_t z = splitmix64(&s);

        g_key[i] = (uint32_t)z ^ (uint32_t)(z >> 32);
    }
    for (i = 0; i < 3; i++) {
        g_nonce[i] = (uint32_t)splitmix64(&s);
    }

    /* Discard the first block so a partially predictable seed cannot be read
     * straight out of the first keystream bytes. */
    chacha20_block(g_key, 0, g_nonce, block);
    memset(block, 0, sizeof(block));
    g_counter = 1;
    g_ready = true;
}

void random_bytes(void *buf, size_t len)
{
    uint8_t *out = (uint8_t *)buf;
    uint8_t block[64];

    if (!g_ready) {
        /* Defensive: never hand out predictable bytes if init was skipped. */
        random_init();
    }
    while (len > 0) {
        size_t n = len < sizeof(block) ? len : sizeof(block);

        chacha20_block(g_key, g_counter++, g_nonce, block);
        memcpy(out, block, n);
        out += n;
        len -= n;
    }
    memset(block, 0, sizeof(block));
}
