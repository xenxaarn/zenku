#ifndef ZENKU_CPU_H
#define ZENKU_CPU_H

#include <types.h>

/* MSRs used by the syscall path and paging. */
#define MSR_EFER            0xC0000080u
#define MSR_STAR            0xC0000081u
#define MSR_LSTAR           0xC0000082u
#define MSR_SFMASK          0xC0000084u
#define MSR_GS_BASE         0xC0000101u
#define MSR_KERNEL_GS_BASE  0xC0000102u

#define EFER_SCE  (1ull << 0)
#define EFER_NXE  (1ull << 11)

#define CR4_SMEP  (1ull << 20)
#define CR4_SMAP  (1ull << 21)

#define CR0_MP    (1ull << 1)
#define CR0_EM    (1ull << 2)
#define CR0_TS    (1ull << 3)
#define CR4_OSFXSR     (1ull << 9)
#define CR4_OSXMMEXCPT (1ull << 10)

/* Per-CPU data pointed to by the kernel GS base while a syscall runs. */
struct percpu {
    uint64_t kernel_rsp;   /* offset 0: stack top loaded by syscall_entry */
    uint64_t user_rsp;     /* offset 8: user stack saved by syscall_entry */
};

struct cpu_features {
    bool nx;
    bool smep;
    bool smap;
    uint32_t max_basic;
    uint32_t max_extended;
    char vendor[13];
};

extern struct cpu_features g_cpu;

static inline uint64_t cpu_read_cr4(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}

static inline void cpu_write_cr4(uint64_t value)
{
    __asm__ volatile("mov %0, %%cr4" : : "r"(value) : "memory");
}

static inline uint64_t cpu_read_cr0(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr0, %0" : "=r"(value));
    return value;
}

static inline void cpu_write_cr0(uint64_t value)
{
    __asm__ volatile("mov %0, %%cr0" : : "r"(value) : "memory");
}

/* Enable SSE so user space can use floating point. Called once during boot. */
void cpu_fpu_enable(void);

/*
 * FPU/SIMD context. The FXSAVE area is 512 bytes and must be 16-byte aligned.
 * The kernel itself is built without SSE, so saving and restoring around a
 * context switch is enough to preserve a process's vector registers.
 */
static inline void fpu_save(void *area)
{
    __asm__ volatile("fxsave (%0)" : : "r"(area) : "memory");
}

static inline void fpu_restore(const void *area)
{
    __asm__ volatile("fxrstor (%0)" : : "r"(area) : "memory");
}

/* Write the architectural default state (FCW, MXCSR) into a fresh area. */
static inline void fpu_state_init(void *area)
{
    unsigned char *p = (unsigned char *)area;

    for (int i = 0; i < 512; i++) {
        p[i] = 0;
    }
    p[0] = 0x7F; /* FCW = 0x037F */
    p[1] = 0x03;
    p[24] = 0x80; /* MXCSR = 0x1F80 */
    p[25] = 0x1F;
    p[28] = 0xFF; /* MXCSR_MASK */
    p[29] = 0xFF;
}

static inline uint64_t cpu_read_msr(uint32_t msr)
{
    uint32_t low;
    uint32_t high;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return ((uint64_t)high << 32) | low;
}

static inline void cpu_write_msr(uint32_t msr, uint64_t value)
{
    uint32_t low = (uint32_t)value;
    uint32_t high = (uint32_t)(value >> 32);

    __asm__ volatile("wrmsr" : : "c"(msr), "a"(low), "d"(high) : "memory");
}

void cpu_detect_features(void);
void cpu_enable_features(void);
void cpu_selftest(void);

/* Per-CPU GS state. */
void percpu_init(void);
void percpu_set_kernel_rsp(uint64_t rsp);
void percpu_restore_user(void);

/*
 * SMAP makes supervisor accesses to user pages fault unless EFLAGS.AC is set.
 * These helpers are no-ops on CPUs without SMAP so the kernel remains
 * compatible with older firmware/CPU configurations.
 */
static inline void usercopy_begin(void)
{
    if (g_cpu.smap) {
        __asm__ volatile("stac" : : : "memory");
    }
}

static inline void usercopy_end(void)
{
    if (g_cpu.smap) {
        __asm__ volatile("clac" : : : "memory");
    }
}

#endif /* ZENKU_CPU_H */
