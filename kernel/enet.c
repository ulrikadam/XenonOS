#include "enet.h"
#include "usb.h"                        /* Register, delay and DMA hooks. */

/* Register values and their order are those of libxenon enet.c (commit
 * 1334a0ff). That driver writes some registers as raw big-endian words and
 * others byte-swapped; both forms are kept as written there: raw() marks the
 * former. The meaning of most bits is not documented anywhere I could read,
 * so nothing here is "improved": it is the known-working sequence.
 */
#define ENET 0xea001400u
enum {
    TX_CONTROL = 0x00, TX_QUEUE = 0x04, RX_CONTROL = 0x10, RX_QUEUE = 0x14,
    INTERRUPT_STATUS = 0x20,                /* V1.9.0, Linux's xenon_net.c. */
    INTERRUPTS = 0x24, CONFIG = 0x28, PHY_CONFIG = 0x40, PHY_ACCESS = 0x44,
    CONFIG2 = 0x50, ADDRESS_HIGH = 0x60, ADDRESS_LOW = 0x64,
    HASH_LOW = 0x68, HASH_HIGH = 0x6c, FILTER_HIGH = 0x78, FILTER_LOW = 0x7c
};
#define DESCRIPTORS 16u
#define OWNED 0x80000000u               /* Descriptor belongs to the controller. */
#define LAST 0x80000000u                /* Last descriptor of its ring. */
#define AT_TX_RING 0x0000u
#define AT_TX_BUFFERS 0x0100u
#define AT_RX_RING 0x8000u
#define AT_RX_BUFFERS 0x8100u

u8 xo_enet_memory[XO_ENET_MEMORY_BYTES] __attribute__((aligned(0x1000)));

static struct {
    u32 started, tx_next, rx_next, phy_bits, mac_is_real, found;
    u8 mac[6];
} nic;

static u32 raw(u32 v) {                 /* A word libxenon writes without swapping. */
    return (v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24);
}

static u32 get32(const u8 *p) {
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static u32 bus(const u8 *memory) {
    return xo_bus_address(xo_enet_memory) + (u32)(memory - xo_enet_memory);
}

static void wr(u32 offset, u32 value) { xo_mmio_write32le(ENET + offset, value); }
static u32 rd(u32 offset) { return xo_mmio_read32le(ENET + offset); }

/* Transceiver registers, through the controller. Returns 0xffff on timeout. */
static u32 phy_read(u32 address) {
    wr(PHY_ACCESS, (address << 11) | nic.phy_bits | 0x10u);
    for (u32 ms = 0; ms < 20u; ++ms) {
        xo_delay_ms(1);
        u32 value = rd(PHY_ACCESS);
        if (!(value & 0x10u)) return value >> 16;
    }
    return 0xffffu;
}

static void phy_write(u32 address, u32 data) {
    wr(PHY_ACCESS, (address << 11) | nic.phy_bits | 0x30u | (data << 16));
    for (u32 ms = 0; ms < 20u && (rd(PHY_ACCESS) & 0x10u); ++ms) xo_delay_ms(1);
}

const u8 *xo_enet_mac(void) { return nic.mac; }
u32 xo_enet_mac_is_real(void) { return nic.mac_is_real; }
u32 xo_enet_started(void) { return nic.started; }
u32 xo_enet_found(void) { return nic.found; }

u32 xo_enet_start(void) {
    static const u8 fallback[6] = {0x02, 'X', 'E', 'N', 'O', 'S'};   /* Locally administered. */
    nic.started = nic.found = 0;
    /* XeLL programmed the console's own address; it survives until the reset
     * below, so it is read first. A value that cannot be an address (all
     * zeros, all ones, multicast) is replaced by a made-up local one. */
    u32 high = raw(rd(ADDRESS_HIGH)), low = raw(rd(ADDRESS_LOW));
    nic.mac[0] = (u8)(high >> 8);
    nic.mac[1] = (u8)high;
    nic.mac[2] = (u8)(low >> 24);
    nic.mac[3] = (u8)(low >> 16);
    nic.mac[4] = (u8)(low >> 8);
    nic.mac[5] = (u8)low;
    u32 any = 0, all = 0xffu;
    for (u32 i = 0; i < 6u; ++i) { any |= nic.mac[i]; all &= nic.mac[i]; }
    nic.mac_is_real = any && all != 0xffu && !(nic.mac[0] & 1u);
    if (!nic.mac_is_real)
        for (u32 i = 0; i < 6u; ++i) nic.mac[i] = fallback[i];
    else
        nic.found |= XO_ENET_ADDRESS;   /* M115: said, never written to the journal. */
    u32 mac_high = ((u32)nic.mac[0] << 8) | nic.mac[1];
    u32 mac_low = ((u32)nic.mac[2] << 24) | ((u32)nic.mac[3] << 16) | ((u32)nic.mac[4] << 8) | nic.mac[5];

    wr(INTERRUPTS, 0);
    wr(CONFIG, raw(0x01805508u));       /* Reset. */
    xo_delay_ms(1);
    wr(CONFIG, raw(0x01005508u));
    wr(PHY_ACCESS, 4);
    xo_delay_ms(1);
    wr(PHY_ACCESS, 0);
    wr(FILTER_HIGH, raw(0xf2050000u));
    wr(CONFIG2, raw(0x60230000u));
    wr(FILTER_HIGH, raw(0xf2050000u | mac_high));
    wr(FILTER_LOW, raw(mac_low));
    wr(ADDRESS_HIGH, raw(0x380e0000u | mac_high));
    wr(ADDRESS_LOW, raw(mac_low));
    wr(HASH_LOW, 0);
    wr(HASH_HIGH, 0);
    wr(TX_CONTROL, raw(0x001c0000u));
    wr(RX_CONTROL, 0x00101c00u);
    wr(PHY_CONFIG, raw(0x01190004u));

    /* Transmit ring: all descriptors free, the last one marked. */
    u8 *tx = xo_enet_memory + AT_TX_RING, *rx = xo_enet_memory + AT_RX_RING;
    for (u32 i = 0; i < XO_ENET_MEMORY_BYTES; ++i) xo_enet_memory[i] = 0;
    put32(tx + (DESCRIPTORS - 1u) * 16u + 12u, LAST);
    /* Receive ring: every descriptor handed to the controller with a buffer. */
    for (u32 i = 0; i < DESCRIPTORS; ++i) {
        put32(rx + i * 16u + 4u, 0xc0000000u);
        put32(rx + i * 16u + 8u, bus(xo_enet_memory + AT_RX_BUFFERS + i * XO_ENET_BUFFER));
        put32(rx + i * 16u + 12u, XO_ENET_BUFFER | (i == DESCRIPTORS - 1u ? LAST : 0));
    }
    xo_dma_sync(xo_enet_memory, XO_ENET_MEMORY_BYTES);
    nic.tx_next = nic.rx_next = 0;
    wr(TX_CONTROL, 0x00001c00u);
    wr(TX_QUEUE, bus(tx));
    wr(TX_CONTROL, 0x00011c00u);
    wr(TX_QUEUE, bus(tx));
    wr(TX_CONTROL, 0x00001c00u);
    wr(RX_QUEUE, bus(rx));
    wr(PHY_CONFIG, raw(0x01100004u));
    wr(CONFIG2, 0);
    wr(PHY_CONFIG, raw(0x01100004u));

    /* The transceiver answers at one of two addresses depending on the
     * console revision: the one that returns a plausible identifier is kept.
     * XeLL already took it out of reset; it is only restarted when no cable
     * is detected, since a restart costs seconds of negotiation. */
    nic.phy_bits = 1u << 6;
    u32 identifier = phy_read(2);
    if (identifier == 0 || identifier == 0xffffu) {
        nic.phy_bits = 0;
        identifier = phy_read(2);
    }
    if (identifier != 0 && identifier != 0xffffu) {
        nic.found |= XO_ENET_TRANSCEIVER | (nic.phy_bits ? XO_ENET_AT_ONE : 0u);
        if (!(phy_read(1) & 4u) && !(phy_read(1) & 4u)) {
            phy_write(0, 0x9000u);      /* Reset and negotiate again. */
            nic.found |= XO_ENET_RESTARTED;
        } else {
            nic.found |= XO_ENET_LINKED;
        }
    }

    wr(CONFIG, raw(0x01005508u));
    wr(RX_CONTROL, 0x00101c11u);        /* Receive on. */
    wr(TX_CONTROL, 0x00001c01u);        /* Transmit on. */
    nic.started = 1;
    return 0;
}

u32 xo_enet_link(void) {
    if (!nic.started) return 0;
    u32 status = phy_read(1);
    return status != 0xffffu && (status & 4u);
}

u32 xo_enet_send(const u8 *frame, u32 length) {
    if (!nic.started || !frame || length < 14u || length > XO_ENET_FRAME_MAX) return 1;
    u8 *descriptor = xo_enet_memory + AT_TX_RING + nic.tx_next * 16u;
    u8 *buffer = xo_enet_memory + AT_TX_BUFFERS + nic.tx_next * XO_ENET_BUFFER;
    /* The ring is used in order: the next descriptor is free as soon as the
     * frame sent 16 frames ago has left. */
    for (u32 ms = 0;; ++ms) {
        xo_dma_sync(descriptor, 16);
        if (!(get32(descriptor + 4) & OWNED)) break;
        if (ms >= 20u) return 2;
        xo_delay_ms(1);
    }
    u32 padded = length < 60u ? 60u : length;
    for (u32 i = 0; i < padded; ++i) buffer[i] = i < length ? frame[i] : 0;
    xo_dma_sync(buffer, padded);
    put32(descriptor, padded);
    put32(descriptor + 8, bus(buffer));
    put32(descriptor + 12, padded | (nic.tx_next == DESCRIPTORS - 1u ? LAST : 0));
    put32(descriptor + 4, 0xc0230000u); /* Written last: hands it over. */
    xo_dma_sync(descriptor, 16);
    wr(TX_CONTROL, rd(TX_CONTROL) | 0x10u);
    wr(RX_CONTROL, 0x00101c11u);
    nic.tx_next = (nic.tx_next + 1u) % DESCRIPTORS;
    return 0;
}

u32 xo_enet_receive(u8 *out, u32 capacity) {
    if (!nic.started || !out) return 0;
    u8 *descriptor = xo_enet_memory + AT_RX_RING + nic.rx_next * 16u;
    u8 *buffer = xo_enet_memory + AT_RX_BUFFERS + nic.rx_next * XO_ENET_BUFFER;
    xo_dma_sync(descriptor, 16);
    if (get32(descriptor + 4) & OWNED) return 0;        /* Nothing arrived yet. */
    u32 length = get32(descriptor) & 0xffffu;
    u32 usable = length <= XO_ENET_BUFFER && length <= capacity ? length : 0;   /* Else dropped. */
    xo_dma_sync(buffer, XO_ENET_BUFFER);
    for (u32 i = 0; i < usable; ++i) out[i] = buffer[i];
    /* Give the descriptor back to the controller. */
    put32(descriptor + 8, bus(buffer));
    put32(descriptor + 12, XO_ENET_BUFFER | (nic.rx_next == DESCRIPTORS - 1u ? LAST : 0));
    put32(descriptor, 0);
    put32(descriptor + 4, 0xc0000000u);
    xo_dma_sync(descriptor, 16);
    nic.rx_next = (nic.rx_next + 1u) % DESCRIPTORS;
    return usable;
}

/* V1.9.0 (the user's decision of 5 December 2026, "on termine le CPU en 1
 * fois"): its interrupts, as Linux's xenon_net.c (2.6.24) asks for them
 * (0x00010054 in the mask, then in the status) and reads them (the status,
 * read); off: 0 in the mask, what XenonOS (and libxenon) write at start.
 * Nothing else changes: the kernel still looks at its rings every turn. */
#define ENET_IRQS 0x00010054u
void xo_enet_irq(u32 on) {
    if (!nic.started) return;
    if (on) {
        wr(INTERRUPTS, ENET_IRQS);
        wr(INTERRUPT_STATUS, ENET_IRQS);
    } else {
        wr(INTERRUPTS, 0);
    }
}

u32 xo_enet_irq_ack(void) { return nic.started ? rd(INTERRUPT_STATUS) : 0; }
