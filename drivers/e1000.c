#include <e1000.h>
#include <errno.h>
#include <io.h>
#include <kio.h>
#include <mm/pmm.h>
#include <pci.h>
#include <string.h>
#include <types.h>

#define PHYS_MAP_BASE 0xFFFF800000000000ull

#define RX_COUNT 32
#define TX_COUNT 16
#define BUF_SIZE 2048

/* Register offsets from BAR0 (legacy 82540/82545/82574 layout). */
#define R_CTRL   0x0000
#define R_STATUS 0x0008
#define R_EERD   0x0014
#define R_ICR    0x00C0
#define R_IMS    0x00D0
#define R_IMC    0x00D8
#define R_RCTL   0x0100
#define R_TCTL   0x0400
#define R_TIPG   0x0410
#define R_RDBAL  0x2800
#define R_RDBAH  0x2804
#define R_RDLEN  0x2808
#define R_RDH    0x2810
#define R_RDT    0x2818
#define R_TDBAL  0x3800
#define R_TDBAH  0x3804
#define R_TDLEN  0x3808
#define R_TDH    0x3810
#define R_TDT    0x3818
#define R_RAL    0x5400
#define R_RAH    0x5404

#define CTRL_RST (1u << 26)
#define CTRL_SLU (1u << 6)

#define RCTL_EN    (1u << 1)
#define RCTL_SBP   (1u << 2)
#define RCTL_UPE   (1u << 3)
#define RCTL_MPE   (1u << 4)
#define RCTL_BAM   (1u << 15)
#define RCTL_SECRC (1u << 26)

#define TCTL_EN   (1u << 1)
#define TCTL_PSP  (1u << 3)
#define TCTL_CT   (0x10u << 4)
#define TCTL_COLD (0x40u << 12)

#define RXD_DD   (1u << 0)
#define TXD_EOP  (1u << 0)
#define TXD_IFCS (1u << 1)
#define TXD_RS   (1u << 3)
#define TXD_DD   (1u << 0)

struct rx_desc {
    uint64_t addr;
    uint16_t length;
    uint16_t checksum;
    uint8_t status;
    uint8_t errors;
    uint16_t special;
} __attribute__((packed));

struct tx_desc {
    uint64_t addr;
    uint16_t length;
    uint8_t cso;
    uint8_t cmd;
    uint8_t status;
    uint8_t css;
    uint16_t special;
} __attribute__((packed));

static volatile uint8_t *g_mmio;
static uint8_t g_mac[6];
static bool g_ready;

static uint64_t g_rx_phys;
static uint64_t g_rx_buf[RX_COUNT];
static uint32_t g_rx_cur;

static uint64_t g_tx_phys;
static uint64_t g_tx_buf[TX_COUNT];
static uint32_t g_tx_cur;

static inline void *p2v(uint64_t phys)
{
    return (void *)(uintptr_t)(PHYS_MAP_BASE + phys);
}

static inline uint32_t er(uint32_t off)
{
    return *(volatile uint32_t *)(uintptr_t)(g_mmio + off);
}

static inline void ew(uint32_t off, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)(g_mmio + off) = value;
}

static inline void fence(void)
{
    __asm__ volatile("mfence" : : : "memory");
}

static bool is_e1000(uint16_t device)
{
    switch (device) {
    case 0x100E: /* 82540EM (QEMU default) */
    case 0x100F: /* 82545EM */
    case 0x1004: /* 82543GC */
    case 0x10D3: /* 82574L */
    case 0x153A: /* I217-LM */
    case 0x15A1: /* I218-LM */
    case 0x1539:
        return true;
    default:
        return false;
    }
}

static int read_eeprom(uint8_t addr, uint16_t *out)
{
    ew(R_EERD, ((uint32_t)addr << 8) | 1u);
    for (int i = 0; i < 100000; i++) {
        uint32_t value = er(R_EERD);

        if (value & (1u << 4)) {
            *out = (uint16_t)(value >> 16);
            return 0;
        }
    }
    return -EIO;
}

static void read_mac(void)
{
    uint16_t w0;
    uint16_t w1;
    uint16_t w2;

    if (read_eeprom(0, &w0) == 0 && read_eeprom(1, &w1) == 0 &&
        read_eeprom(2, &w2) == 0) {
        g_mac[0] = (uint8_t)w0;
        g_mac[1] = (uint8_t)(w0 >> 8);
        g_mac[2] = (uint8_t)w1;
        g_mac[3] = (uint8_t)(w1 >> 8);
        g_mac[4] = (uint8_t)w2;
        g_mac[5] = (uint8_t)(w2 >> 8);
        return;
    }

    /* Some variants preload the station address into RAL/RAH. */
    {
        uint32_t ral = er(R_RAL);
        uint32_t rah = er(R_RAH);

        g_mac[0] = (uint8_t)ral;
        g_mac[1] = (uint8_t)(ral >> 8);
        g_mac[2] = (uint8_t)(ral >> 16);
        g_mac[3] = (uint8_t)(ral >> 24);
        g_mac[4] = (uint8_t)rah;
        g_mac[5] = (uint8_t)(rah >> 8);
    }
}

static int setup_rx(void)
{
    volatile struct rx_desc *rx;

    g_rx_phys = pmm_alloc_frame();
    if (!g_rx_phys) {
        return -ENOMEM;
    }
    rx = (volatile struct rx_desc *)p2v(g_rx_phys);
    memset((void *)rx, 0, PAGE_SIZE);

    for (int i = 0; i < RX_COUNT; i++) {
        g_rx_buf[i] = pmm_alloc_frame();
        if (!g_rx_buf[i]) {
            return -ENOMEM;
        }
        rx[i].addr = g_rx_buf[i];
        rx[i].status = 0;
    }
    g_rx_cur = 0;

    ew(R_RDBAL, (uint32_t)g_rx_phys);
    ew(R_RDBAH, (uint32_t)(g_rx_phys >> 32));
    ew(R_RDLEN, RX_COUNT * sizeof(struct rx_desc));
    ew(R_RDH, 0);
    ew(R_RCTL, RCTL_EN | RCTL_SBP | RCTL_UPE | RCTL_MPE | RCTL_BAM |
                   RCTL_SECRC);
    ew(R_RDT, RX_COUNT - 1);
    return 0;
}

static int setup_tx(void)
{
    volatile struct tx_desc *tx;

    g_tx_phys = pmm_alloc_frame();
    if (!g_tx_phys) {
        return -ENOMEM;
    }
    tx = (volatile struct tx_desc *)p2v(g_tx_phys);
    memset((void *)tx, 0, PAGE_SIZE);

    for (int i = 0; i < TX_COUNT; i++) {
        g_tx_buf[i] = pmm_alloc_frame();
        if (!g_tx_buf[i]) {
            return -ENOMEM;
        }
        tx[i].addr = g_tx_buf[i];
        tx[i].status = TXD_DD; /* free */
    }
    g_tx_cur = 0;

    ew(R_TDBAL, (uint32_t)g_tx_phys);
    ew(R_TDBAH, (uint32_t)(g_tx_phys >> 32));
    ew(R_TDLEN, TX_COUNT * sizeof(struct tx_desc));
    ew(R_TDH, 0);
    ew(R_TCTL, TCTL_EN | TCTL_PSP | TCTL_CT | TCTL_COLD);
    ew(R_TIPG, 10 | (8u << 10) | (6u << 20));
    ew(R_TDT, 0);
    return 0;
}

int e1000_init(void)
{
    struct pci_dev dev;
    uint64_t bar;
    uint64_t bar_size;

    if (pci_find_class(0x02, 0x00, 0xFF, &dev) != 0 || dev.vendor != 0x8086 ||
        !is_e1000(dev.device)) {
        return -ENODEV;
    }
    if (pci_bar(&dev, 0, &bar, &bar_size) != 1) {
        kprintf("e1000: BAR0 is not a 32-bit memory BAR\n");
        return -ENODEV;
    }
    pci_enable_device(&dev);
    g_mmio = (volatile uint8_t *)(uintptr_t)(PHYS_MAP_BASE + bar);

    /* Reset the controller and wait for it to come back. */
    ew(R_CTRL, er(R_CTRL) | CTRL_RST);
    for (int i = 0; i < 1000000; i++) {
        if (!(er(R_CTRL) & CTRL_RST)) {
            break;
        }
    }
    ew(R_IMC, 0xFFFFFFFFu);
    (void)er(R_ICR);
    ew(R_IMS, 0x1F6DCu); /* enable RX/TX/link interrupt causes */

    read_mac();
    ew(R_CTRL, er(R_CTRL) | CTRL_SLU);

    /* Program the receive address filter from the station address. */
    ew(R_RAL, (uint32_t)g_mac[0] | ((uint32_t)g_mac[1] << 8) |
                  ((uint32_t)g_mac[2] << 16) | ((uint32_t)g_mac[3] << 24));
    ew(R_RAH, (uint32_t)g_mac[4] | ((uint32_t)g_mac[5] << 8) | 0x80000000u);

    if (setup_rx() != 0 || setup_tx() != 0) {
        kprintf("e1000: out of DMA frames\n");
        return -ENOMEM;
    }

    g_ready = true;
    kprintf("e1000: %02x:%02x:%02x:%02x:%02x:%02x up\n", g_mac[0], g_mac[1],
            g_mac[2], g_mac[3], g_mac[4], g_mac[5]);
    return 0;
}

bool e1000_ready(void)
{
    return g_ready;
}

void e1000_get_mac(uint8_t out[6])
{
    memcpy(out, g_mac, 6);
}

int e1000_send(const void *frame, uint16_t len)
{
    volatile struct tx_desc *tx;
    uint32_t slot;

    if (!g_ready || len == 0 || len > BUF_SIZE) {
        return -EINVAL;
    }
    slot = g_tx_cur;
    tx = (volatile struct tx_desc *)p2v(g_tx_phys);
    for (int i = 0; i < 1000000 && !(tx[slot].status & TXD_DD); i++) {
        fence();
    }
    memcpy(p2v(g_tx_buf[slot]), frame, len);
    tx[slot].length = len;
    tx[slot].cso = 0;
    tx[slot].cmd = TXD_EOP | TXD_IFCS | TXD_RS;
    tx[slot].status = 0;
    fence();

    g_tx_cur = (slot + 1) % TX_COUNT;
    ew(R_TDT, g_tx_cur);
    return 0;
}

int e1000_receive(void *buf, uint16_t cap)
{
    volatile struct rx_desc *rx;
    uint32_t head;
    uint16_t len;

    if (!g_ready) {
        return 0;
    }
    head = er(R_RDH);
    if (g_rx_cur == head) {
        return 0;
    }
    rx = (volatile struct rx_desc *)p2v(g_rx_phys);
    if (!(rx[g_rx_cur].status & RXD_DD)) {
        return 0;
    }
    len = rx[g_rx_cur].length;
    if (len > cap) {
        len = cap;
    }
    memcpy(buf, p2v(rx[g_rx_cur].addr), len);
    rx[g_rx_cur].status = 0;
    g_rx_cur = (g_rx_cur + 1) % RX_COUNT;
    /* RDT is the last descriptor available to the hardware, not the next free
     * one: setting it to g_rx_cur would leave RDH == RDT and stall receive. */
    ew(R_RDT, (g_rx_cur + RX_COUNT - 1) % RX_COUNT);
    return (int)len;
}
