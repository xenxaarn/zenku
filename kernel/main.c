#include <acpi.h>
#include <arch/x86_64/cpu.h>
#include <arch/x86_64/gdt.h>
#include <arch/x86_64/idt.h>
#include <arch/x86_64/irq.h>
#include <boot_info.h>
#include <compiler.h>
#include <console.h>
#include <disk.h>
#include <fb.h>
#include <idle.h>
#include <io.h>
#include <kio.h>
#include <kpanic.h>
#include <mm/heap.h>
#include <mm/pmm.h>
#include <net.h>
#include <vfs.h>
#include <mm/vmm.h>
#include <mouse.h>
#include <pic.h>
#include <pit.h>
#include <process.h>
#include <ps2.h>
#include <random.h>
#include <serial.h>
#include <syscall.h>
#include <types.h>
#include <version.h>

#define PHYS_MAP_BASE 0xFFFF800000000000ull

/* Kernel boot stack, defined by arch/x86_64/entry.asm. */
extern uint8_t boot_stack_top[];

static inline void *phys_to_virt(uint64_t phys)
{
    return (void *)(uintptr_t)(PHYS_MAP_BASE + phys);
}

static uint64_t total_usable_memory(const struct boot_info *bi)
{
    const struct e820_entry *entries;
    uint64_t total = 0;

    if (!bi->e820_addr || !bi->e820_count) {
        return 0;
    }

    entries = phys_to_virt(bi->e820_addr);
    for (uint32_t i = 0; i < bi->e820_count; i++) {
        if (entries[i].type == E820_TYPE_USABLE) {
            total += entries[i].length;
        }
    }
    return total;
}

#ifdef FAULT_TEST
static void fault_selftest(void)
{
#if FAULT_TEST == 0
    volatile int zero = 0;
    volatile int one = 1;

    kprintf("kernel: triggering #DE (divide by zero)\n");
    kprintf("kernel: result %d\n", one / zero);
#elif FAULT_TEST == 1
    kprintf("kernel: triggering #UD (ud2)\n");
    __asm__ volatile("ud2");
#elif FAULT_TEST == 2
    kprintf("kernel: triggering #GP (invalid SS load)\n");
    __asm__ volatile("movw $0x28, %%ax; movw %%ax, %%ss" : : : "rax");
#elif FAULT_TEST == 3
    kprintf("kernel: triggering #PF (unmapped kernel write)\n");
    *(volatile uint64_t *)(uintptr_t)0xFFFFFFFFB0000000ull = 0xDEADBEEFull;
#endif

    kprintf("kernel: fault selftest returned unexpectedly\n");
    kpanic("fault selftest (vector %d) did not fault", FAULT_TEST);
}
#endif

static void early_puts(const char *s);

static void cpu_init(void)
{
    early_puts("K: gdt\n");
    gdt_init((uint64_t)(uintptr_t)boot_stack_top);
    kprintf("kernel: gdt loaded, tss rsp0 0x%llx, double-fault IST ready\n",
            tss_get_rsp0());

    early_puts("K: idt\n");
    idt_init();
    early_puts("K: irqinit\n");
    irq_init();
    early_puts("K: syscall\n");
    syscall_init();
    early_puts("K: cpuself\n");
    cpu_selftest();

    early_puts("K: pic\n");
    pic_remap(IDT_IRQ_BASE, IDT_IRQ_BASE + 8);
    pic_disable();
    pit_init(100);
    pic_unmask(0);
    pic_unmask(2);

    kprintf("kernel: idt %u vectors, pic remapped to 0x%x/0x%x\n",
            IDT_VECTORS, IDT_IRQ_BASE, IDT_IRQ_BASE + 8);
    kprintf("kernel: pit configured at %u Hz\n", pit_frequency());

    early_puts("K: ps2\n");
    ps2_init();
    kprintf("kernel: ps2 keyboard irq1 enabled\n");

    early_puts("K: serialirq\n");
    serial_enable_rx_irq();
    kprintf("kernel: serial irq4 receive enabled\n");
}

/*
 * Early boot console: draws straight into the bootloader's framebuffer using
 * the font it handed us, before fb_init/vmm_init are up. This is the only way
 * to see how far the kernel gets on hosts where the serial console is not
 * visible (e.g. UTM SE), so each stage prints a short marker.
 */
static uint32_t *g_early_fb;
static int g_early_w;
static int g_early_h;
static int g_early_pitch;
static const uint8_t *g_early_font;
static int g_early_x;
static int g_early_y;

static void early_init(struct boot_info *bi)
{
    if (!(bi->flags & BOOT_FLAG_FB) || bi->fb_width == 0) {
        return;
    }
    g_early_fb = (uint32_t *)(uintptr_t)(PHYS_MAP_BASE + bi->fb_addr);
    g_early_w = (int)bi->fb_width;
    g_early_h = (int)bi->fb_height;
    g_early_pitch = (int)(bi->fb_pitch / 4);
    if (bi->flags & BOOT_FLAG_FONT) {
        g_early_font =
            (const uint8_t *)(uintptr_t)(PHYS_MAP_BASE + bi->font_addr);
    }
    g_early_x = 8;
    g_early_y = 8;

    if (g_early_pitch > 0 && g_early_h > 0) {
        for (int row = 0; row < g_early_h; row++) {
            uint32_t *p = g_early_fb + (unsigned long)row * g_early_pitch;

            for (int col = 0; col < g_early_w; col++) {
                p[col] = 0x00101012;
            }
        }
    }
}

static void early_puts(const char *s)
{
    if (!g_early_fb || !g_early_font || g_early_pitch <= 0) {
        return;
    }
    while (*s) {
        unsigned char c = (unsigned char)*s++;

        if (c == '\n') {
            g_early_x = 8;
            g_early_y += 16;
            continue;
        }
        if (g_early_y + 16 > g_early_h) {
            g_early_x = 8;
            g_early_y = 8;
        }
        if (g_early_x + 8 > g_early_w) {
            g_early_x = 8;
            g_early_y += 16;
        }
        {
            const uint8_t *bmp = g_early_font + (unsigned long)c * 16;

            for (int row = 0; row < 16; row++) {
                uint8_t bits = bmp[row];

                if (!bits) {
                    continue;
                }
                {
                    uint32_t *p = g_early_fb +
                        (unsigned long)(g_early_y + row) *
                        (unsigned long)g_early_pitch + g_early_x;

                    for (int col = 0; col < 8; col++) {
                        if (bits & (0x80u >> col)) {
                            p[col] = 0x00FFFFFF;
                        }
                    }
                }
            }
        }
        g_early_x += 8;
    }
}

void kmain(struct boot_info *bi)
{
    uint64_t usable;

    serial_init();
    early_init(bi);
    early_puts("K: kmain\n");

    kprintf("\nZENKU KERNEL OK\n");
    kprintf("kernel: %s, 64-bit higher half\n", OS_VERSION_STRING);
    kprintf("kernel: kmain at %p\n", (void *)(uintptr_t)&kmain);
    kprintf("kernel: boot_info at %p (v%u, flags 0x%x)\n",
            (void *)bi, bi->version, bi->flags);
    kprintf("kernel: firmware %s\n",
            (bi->flags & BOOT_FLAG_UEFI) ? "UEFI" : "BIOS");

    if (bi->magic != BOOT_MAGIC) {
        kpanic("boot_info magic mismatch: 0x%llx", bi->magic);
    }
    if (bi->version != BOOT_ABI_VERSION) {
        kpanic("boot_info version %u, expected %u", bi->version,
               BOOT_ABI_VERSION);
    }

    usable = total_usable_memory(bi);
    kprintf("kernel: e820 %u entries, usable %llu MiB\n",
            bi->e820_count, usable / MB(1));

    kprintf("kernel: kernel phys 0x%llx size 0x%llx entry 0x%llx\n",
            bi->kernel_phys_base, bi->kernel_size, bi->kernel_entry);
    kprintf("kernel: initrd 0x%llx (%llu bytes), boot drive 0x%llx\n",
            bi->initrd_addr, bi->initrd_size, bi->boot_drive);

    pmm_init(bi);
    early_puts("K: pmm\n");
    cpu_detect_features();
    cpu_enable_features();
    early_puts("K: cpu\n");
    if (vmm_init() != 0) {
        kpanic("vmm: initialization failed");
    }
    early_puts("K: vmm\n");
    heap_init();
    early_puts("K: heap\n");
    kprintf("kernel: memory managers ready\n");

    pmm_selftest();
    vmm_selftest();
    heap_selftest();
    early_puts("K: selftests\n");
    acpi_init(bi->rsdp_addr);
    early_puts("K: acpi\n");

    if (vfs_init(bi->initrd_addr, bi->initrd_size) != 0) {
        kprintf("kernel: root filesystem unavailable\n");
    } else {
        kprintf("kernel: root filesystem ready\n");
        disk_init();
    }
    early_puts("K: vfs\n");

    if (bi->flags & BOOT_FLAG_FB) {
        kprintf("kernel: framebuffer %ux%u %ubpp pitch %u at 0x%llx\n",
                bi->fb_width, bi->fb_height, bi->fb_bpp, bi->fb_pitch,
                bi->fb_addr);
        if (fb_init(bi) == 0) {
            early_puts("K: fbinit\n");
            fb_splash(bi);
            early_puts("K: splash\n");
            kprintf("kernel: framebuffer banner drawn\n");
        } else {
            kprintf("kernel: framebuffer unsupported by fb driver\n");
        }
    } else {
        kprintf("kernel: no framebuffer\n");
    }

    cpu_init();
    early_puts("K: cpuinit\n");
#ifdef FAULT_TEST
    fault_selftest();
#endif
    kprintf("kernel: enabling interrupts\n");
    irq_enable();
    early_puts("K: irq\n");

    /* Prove the timer actually fires before the kernel idles. */
    pit_wait_ticks(3);
    early_puts("K: timer\n");
    kprintf("kernel: timer running (%llu ticks)\n", pit_ticks());

    random_init();

    net_init();
    early_puts("K: net\n");

    /* Hold the boot splash briefly, then bring up the kernel boot console.
     * The desktop itself is the userland compositor: type "wm" to run it. */
    fb_present();
    early_puts("K: present\n");
    pit_wait_ticks(pit_frequency() / 4);

    if (fb_ready() && (bi->flags & BOOT_FLAG_FONT)) {
        console_init(0, 0, (int)fb_width(), (int)fb_height(), 1);
        early_puts("K: console\n");
        console_puts(OS_VERSION_STRING " - higher-half kernel\n");
        console_puts("memory managers online, PS/2 keyboard and mouse ready\n");
        console_puts("type 'help' for commands, 'wm' for the desktop\n\n");
        console_prompt();
        mouse_init();
        early_puts("K: mouse\n");
        kprintf("console: ready (%dx%d cells), mouse ready\n",
                console_columns(), console_rows());
    } else {
        kprintf("console: serial only\n");
    }

    /* Show the boot console now, rather than waiting for the first idle pass. */
    fb_present();

#ifdef TEST_EXIT
    kprintf("kernel: ALL TESTS PASSED\n");
    kprintf("kernel: entering idle loop\n");
    outb(0x501, 0x10);
    cpu_halt();
#endif

    kprintf("kernel: entering idle loop\n");

    if (vfs_ready()) {
        process_init();

        /* /init is the ring-3 self-test suite. Run it only on a bare console
         * (no data disk), where it is the boot smoke test. A normal system
         * boot with /data attached goes straight to the desktop; the tests
         * are still available with the 'init' command. */
        if (!vfs_has_data()) {
            early_puts("K: init\n");
            int rc = process_run("/init");

            if (rc != 0) {
                kprintf("kernel: /init did not run (%d)\n", rc);
            }
            early_puts("K: initdone\n");
        }

        /* The kernel console stays reachable over serial, and 'stop' returns
         * the screen to it. */
        if (fb_ready()) {
            /* Resolve DHCP and the gateway before taking the screen. The
             * kernel is not preemptible here, so doing this after the
             * compositor starts would freeze the pointer; doing it lazily
             * leaves the first network fetch without a gateway MAC. */
            net_bringup();
            early_puts("K: wm\n");
            int rc = process_run("/bin/wm");

            if (rc != 0) {
                kprintf("kernel: desktop did not start (%d)\n", rc);
            }
        }
    }

    for (;;) {
        idle_poll();
    }
}
