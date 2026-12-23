#include "usb.h"
#include "console.h"
#include "ehci.h"
#include "hidpad.h"                     /* V1.85.0: pads of other makers. */

/* USB host controllers: detection (M4), device identification and game pad
 * reports (M5). Polling only: every controller interrupt stays disabled.
 * Register and structure layout: OpenHCI 1.0a and EHCI 1.0 specifications;
 * addresses and byte order checked against libxenon (see docs/USB.md).
 * Volatile registers and kernel RAM only: nothing survives a power cycle.
 */
enum {
    OHCI_REVISION = 0x00, OHCI_CONTROL = 0x04, OHCI_CMDSTATUS = 0x08,
    OHCI_INTSTATUS = 0x0c, OHCI_INTENABLE = 0x10, OHCI_INTDISABLE = 0x14, OHCI_HCCA = 0x18,
    OHCI_CONTROLHEAD = 0x20, OHCI_CONTROLCURRENT = 0x24, OHCI_BULKHEAD = 0x28,
    OHCI_BULKCURRENT = 0x2c,
    OHCI_DONEHEAD = 0x30, OHCI_FMINTERVAL = 0x34, OHCI_FMNUMBER = 0x3c,
    OHCI_PERIODICSTART = 0x40,
    OHCI_RHDESCA = 0x48, OHCI_RHSTATUS = 0x50, OHCI_RHPORT = 0x54
};
enum {
    EHCI_CAPBASE = 0x00, EHCI_HCSPARAMS = 0x04, EHCI_USBCMD = 0x00,
    EHCI_USBSTS = 0x04, EHCI_USBINTR = 0x08, EHCI_CONFIGFLAG = 0x40,
    EHCI_PORTSC = 0x44
};
#define OHCI_HCR 1u
#define OHCI_CLF 2u
#define OHCI_BLF 4u
#define OHCI_BULK_LIST 0x20u         /* HcControl: bulk list enable */
#define OHCI_PERIODIC 0x04u          /* HcControl: periodic list enable */
#define OHCI_CONTROL_LIST 0x10u      /* HcControl: control list enable */
#define OHCI_OPERATIONAL 0x80u
#define OHCI_LPSC 0x10000u
#define PORT_CONNECTED 1u
#define PORT_ENABLED 2u
#define PORT_RESET 0x10u
#define PORT_POWER 0x100u
#define PORT_LOW_SPEED 0x200u
#define PORT_CONNECT_CHANGE 0x10000u
#define PORT_ENABLE_CHANGE 0x20000u             /* V1.45.0: the controller switched the plug off by itself. */
#define PORT_RESET_CHANGE 0x100000u
#define PORT_CHANGES 0x1f0000u
#define EHCI_RESET 2u
#define EHCI_HALTED 0x1000u

/* Transfer descriptor word 0. Condition code 15 = not accessed yet. The
 * delay-interrupt field: 7 (never raise an interrupt) in the small loader,
 * as always. Since V1.9.1 the kernel's is 1, libxenon's own value
 * (drivers/usb/ohci.c, V_OHCI_TD_DI(1)): the controller writes its done
 * queue back within a frame and says so (WDH), which is what lets it
 * interrupt. With V1.9.0 it was 7 everywhere: no request ever came from
 * the ordinary controllers, seen on the console. The driver still looks at
 * its transfers itself. */
#ifndef XO_IN_LOADER
#define TD_FRESH 0xf0200000u
#else
#define TD_FRESH 0xf0e00000u
#endif
#define TD_ROUND 0x00040000u         /* A short packet is not an error. */
#define TD_SETUP 0x00000000u
#define TD_OUT 0x00080000u
#define TD_IN 0x00100000u
#define TD_DATA0 0x02000000u
#define TD_DATA1 0x03000000u
#define ED_SKIP 0x4000u
#define ED_DIRECTION_IN 0x1000u
#define ED_DIRECTION_OUT 0x0800u

#define XO_USB_SECTOR 512u
static const u32 ohci_base[2] = {XO_OHCI0, XO_OHCI1};
static const u32 ehci_base[2] = {XO_EHCI0, XO_EHCI1};
/* PCI configuration space of the two OHCI functions, from the addresses
 * libxenon usbmain.c writes during its USB pre-initialisation. */
static const u32 ohci_config[2] = {0xd0120000u, 0xd0128000u};
#define PCI_COMMAND 0x04u
#define PCI_MEMORY_AND_MASTER 0x06u  /* Memory space + bus master enable */
#define PCI_CHECK_POLLS 300u         /* About 15 s after the diagnostic */

/* Everything a controller reads or writes lives in this pool, 1024 bytes per
 * controller. Each 128-byte cache line holds data with a single writer at
 * any time, so publishing one line can never overwrite a controller update:
 *   0 HCCA table (kernel, before start) | 128 HCCA frame number (controller)
 * 256 idle periodic ED, pad OUT ED,     | 384 control ED, 4 TDs, SETUP packet
 *     its 2 TDs and 16-byte packet     |
 * 512 pad ED and its 2 TDs              | 640 two 64-byte pad packet buffers
 * 768 control data stage, 256 bytes
 * 1024 storage bulk IN and OUT EDs, 2 TDs each
 * 1152 storage command (31 bytes) and status (13 bytes at +64)
 * 1280 one 512-byte storage block
 * 1792 Wi-Fi module command pipe: bulk IN and OUT EDs, 2 TDs each
 * 1920 Wi-Fi module: message sent (64 bytes) and message received (64 bytes at +64)
 * 2048 Wi-Fi module data pipe: bulk IN and OUT EDs, 2 TDs each
 * 2176 Wi-Fi module data pipe: packet sent (64 bytes) and received (64 bytes at +64)
 * 2304 keyboard: idle ED of its own periodic list (kernel only)
 * 2432 keyboard ED and its 2 TDs       | 2560 two 64-byte keyboard report buffers
 */
u8 xo_usb_pool[XO_USB_POOL_BYTES] __attribute__((aligned(4096)));
enum {
    AT_HCCA = 0, AT_IDLE_ED = 256, AT_OUT_ED = 272, AT_OUT_TD = 288, AT_OUT_BUFFER = 320,
    AT_CONTROL_ED = 384, AT_CONTROL_TD = 400,
    AT_SETUP = 464, AT_PAD_ED = 512, AT_PAD_TD = 528, AT_PAD_BUFFER = 640,
    AT_DATA = 768, AT_BULK_ED = 1024, AT_BULK_TD = 1056, AT_COMMAND = 1152,
    AT_STATUS = 1216, AT_SECTOR = 1280, AT_WIFI_ED = 1792, AT_WIFI_DATA = 1920,
    AT_WIFI2_ED = 2048, AT_WIFI2_DATA = 2176,
    AT_KBD_IDLE = 2304, AT_KBD_ED = 2432, AT_KBD_TD = 2448, AT_KBD_BUFFER = 2560,
    BLOCK_BYTES = 4096, LINE = 128, DATA_BYTES = 256,
    /* After the two controllers' blocks: where a run of sectors of the key
     * lands. It starts on a page and covers two, the most one transfer
     * descriptor may span. */
    AT_RUN = 8192, RUN_BYTES = 8192,
    /* Then one page for the structures of the high-speed controller. */
    AT_FAST = 16384, FAST_BYTES = 4096
};
_Static_assert(AT_BULK_TD == AT_BULK_ED + 32, "a bulk pipe is one line: 2 EDs then 4 TDs");
#ifdef XO_IN_LOADER
_Static_assert(BLOCK_BYTES * 2 == AT_RUN && AT_RUN + RUN_BYTES == AT_FAST && AT_FAST + FAST_BYTES == XO_USB_POOL_BYTES,
               "pool layout");
#else
/* V1.6.0: then one page for the Wi-Fi module's frames, received and sent; V1.40.1: two pages more, for four
 * frames received more (the data pipe's batch of reads). */
enum { AT_WIFI_FRAMES = AT_FAST + FAST_BYTES, AT_WIFI_RING = AT_WIFI_FRAMES + 4096, WIFI_RX_SLOTS = 6 };
/* V1.41.1: then seven pages, the module's frames at high speed (4 KiB each, as Linux reads them). */
enum { AT_WIFI_FAST = AT_WIFI_RING + (WIFI_RX_SLOTS - 2) * 2048, WIFI_FAST_SLOTS = 7 };
_Static_assert(BLOCK_BYTES * 2 == AT_RUN && AT_RUN + RUN_BYTES == AT_FAST
               && AT_WIFI_FAST + WIFI_FAST_SLOTS * 4096 == XO_USB_POOL_BYTES, "pool layout");
#endif
_Static_assert(XO_USB_RUN_SECTORS * XO_USB_SECTOR == RUN_BYTES, "a run fills its area");
#ifdef XO_IN_LOADER
#define LIST_END(memory) 0u
#else
/* V1.14.0 (M144): after the keyboard's lines, those of five more pipes per
 * controller (more pads, a mouse, a hub), two lines each; the periodic list
 * ends with them (pipes_init), never with 0 as the loader's does. */
enum { AT_PIPES = 2816, PIPES = 5, PIPE_BYTES = 2 * LINE };
_Static_assert(AT_PIPES + PIPES * PIPE_BYTES == BLOCK_BYTES, "the pipes fill the block's end");
#define LIST_END(memory) bus((memory) + AT_PIPES)
static void pipes_init(u32 index, u8 *memory);
static void again_reset(u32 i);              /* V1.46.0. */
#endif

static struct {
    u32 running, ports, next_address;
    u32 control;            /* HcControl value while no control transfer runs. */
    u32 seen[XO_USB_MAX_PORTS];
    struct xo_usb_identity device[XO_USB_MAX_PORTS];
    u8 raw_device[XO_USB_MAX_PORTS][18];
    u8 raw_config[XO_USB_MAX_PORTS][XO_USB_CONFIG_KEPT];
    u32 raw_config_bytes[XO_USB_MAX_PORTS];
    u32 address[XO_USB_MAX_PORTS], packet0[XO_USB_MAX_PORTS];   /* Of identified devices. */
    u32 pci_countdown;      /* Polls left before the PCI check; 0 = none due. */
    u32 pci_checked;
    u32 last_interrupts;    /* HcInterruptStatus before the last acknowledge. */
} hc[2];
static u32 diagnosed;       /* The long diagnostic is printed only once. */

static struct {
    u32 bound, controller, port, wireless, packet_bytes;
    u32 tail;               /* Index of the TD currently used as queue tail. */
    u32 out_endpoint, out_tail;     /* 0: the pad has no OUT endpoint. */
    u32 packets, errors;
    struct xo_pad_state state;
#ifndef XO_IN_LOADER
    u32 rumble_big, rumble_small, rumble_due;   /* V1.85.0: what its motors should do, not sent yet. */
#endif
} pad;

struct target { u32 address, low_speed, packet_bytes; };

#ifndef XO_IN_LOADER
/* V1.85.0: the two motors, libxenon's usbctrl_set_rumble: `big` the left (heavy) one, `small` the right. */
static u32 rumble_bytes(u32 wireless, u32 big, u32 small, u8 *out) {
    for (u32 k = 0; k < 12u; ++k) out[k] = 0;
    if (wireless) {
        out[1] = 0x01; out[2] = 0x0f; out[3] = 0xc0; out[5] = (u8)big; out[6] = (u8)small;
        return 12u;
    }
    out[1] = 0x08; out[3] = (u8)big; out[4] = (u8)small;
    return 8u;
}
#endif


/* One USB keyboard, read like the pad. Its endpoint hangs behind an idle ED
 * of its own (AT_KBD_IDLE), which closes the periodic list for good: the
 * pad's EDs point to it from the moment they are prepared, so that neither
 * device's line is ever rewritten to link or unlink the other. */
static struct {
    u32 bound, controller, port, packet_bytes, tail, errors;
    u8 held[6];                         /* Keys down in the last report. */
    u32 queue[8][2], head, count;       /* Keys newly pressed: usage, modifiers. */
    u32 last, modifiers;                /* The newest key still down, for the repeat. */
} kbd;

/* One read-only USB key (bulk-only transport, SCSI transparent commands). */
static struct {
    u32 bound, ready, controller, port;
    struct target to;
    u32 endpoint[2];        /* [0] OUT, [1] IN endpoint numbers. */
    u32 tail[2];            /* Queue tail index of each bulk ED. */
    u32 tag, blocks, generation;
    /* At high speed (include/ehci.h): the plug of the other controller,
     * the packet size there, and the data toggle of each direction. */
    u32 fast, fast_port, fast_packet, toggle[2];
} disk;

/* The command pipe of the internal Wi-Fi module, once opened by a probe. */
static struct {
    u32 open, controller, port, packet;
    u32 data;               /* 1: the data pipe (endpoint 2) is open too. */
    u32 armed, armed_td, armed_end;     /* A read left pending on the data pipe. */
    u32 tail[2][2];         /* [pipe][direction]. */
#ifndef XO_IN_LOADER
    u32 rx_first, rx_next, rx_left;     /* V1.40.1: the data pipe's batch of reads: its first TD place, the
                                         * next to come, how many are left. */
    u32 part_at, part_left;             /* V1.40.1: a frame handed over by packets (wifi_part). */
    u32 fast;                           /* V1.41.0: open on the high-speed controller (wfast). */
#endif
} wifi;
static void wifi_close(void);
#ifndef XO_IN_LOADER
/* V1.41.0 (the user's "Oui, prépare-le"): the module at high speed. When the key goes fast, the module, a
 * high-speed device too (seen on the console with M43B), stays on that controller instead of going back to
 * the ordinary one: 512-byte packets, its data read by a queue that stays (xo_ehci_stay_*), its messages and
 * frames sent and read whole, then handed to the readers 64 bytes at a time as before (they were written for
 * the ordinary controller's packets). */
static struct {
    u32 kept, controller, port, address, configuration, packet;
    u32 toggle[2][2];                       /* [pipe][in]. */
    u32 stage_at, stage_left, stage_empty;  /* An answer of the command pipe, being handed over. */
    u32 part_empty;                         /* The frame being handed over ends with an empty packet. */
    struct xo_usb_wifi_stats stats;         /* V1.41.1: for the journal. */
    u32 restarts_seen, told;                /* V1.41.2: the queue's restarts counted so far; its state told once. */
    u32 full_seen;                          /* V1.43.0: the times its reads were all full, counted so far. */
    u32 held_first, held_count;             /* V1.43.0: the frames kept while a transfer waited (wifi_held). */
} wfast;
#define WIFI_FAST_ADDRESS 2u                /* The key is 1. */
#endif

static u8 *block(u32 controller) { return xo_usb_pool + controller * BLOCK_BYTES; }

static u32 bus(const u8 *memory) {
    return xo_bus_address(xo_usb_pool) + (u32)(memory - xo_usb_pool);
}

/* Controller structures are little-endian whatever the CPU is. */
static u32 get32(const u8 *p) {
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static void td_fill(u8 *td, u32 flags, u32 buffer, u32 bytes, u32 next) {
    put32(td, TD_FRESH | flags);
    put32(td + 4, bytes ? buffer : 0);
    put32(td + 8, next);
    put32(td + 12, bytes ? buffer + bytes - 1u : 0);
}

static u32 ohci_present(u32 base) {
    /* OpenHCI 1.0 or 1.1; anything else is left strictly alone. */
    u32 revision = xo_mmio_read32le(base + OHCI_REVISION) & 0xffu;
    return revision == 0x10u || revision == 0x11u;
}

static u32 port_count(u32 base) {
    u32 ports = xo_mmio_read32le(base + OHCI_RHDESCA) & 0xffu;
    return ports > XO_USB_MAX_PORTS ? XO_USB_MAX_PORTS : ports;
}

/* 0 when the capability block does not look like EHCI 1.0. */
static u32 ehci_operational(u32 base) {
    u32 caps = xo_mmio_read32le(base + EHCI_CAPBASE);
    u32 length = caps & 0xffu;
    if ((caps >> 16) != 0x0100u || length < 0x10u || length > 0x40u || (length & 3u))
        return 0;
    return base + length;
}

static void label(const char *name, u32 index, const char *text) {
    xo_console_puts(name);
    xo_console_dec(index);
    xo_console_puts(text);
}

static void field(const char *name, u32 value) {
    xo_console_puts(name);
    xo_console_hex(value);
}

static void port_dump(u32 address, u32 ports) {
    for (u32 p = 0; p < ports; ++p) {
        xo_console_puts(p % 4u ? " " : "  ");
        xo_console_putc('P');
        xo_console_dec(p + 1u);
        xo_console_putc(' ');
        xo_console_hex(xo_mmio_read32le(address + p * 4u));
        if (p % 4u == 3u || p + 1u == ports) xo_console_putc('\n');
    }
}

u32 xo_usb_probe(void) {
    u32 found = 0;
    xo_console_color(XO_GREY);
    for (u32 i = 0; i < 2; ++i) {
        u32 base = ohci_base[i];
        if (!ohci_present(base)) {
            label("OHCI", i, " ABSENT : REV ");
            xo_console_hex(xo_mmio_read32le(base + OHCI_REVISION));
            xo_console_putc('\n');
        } else {
            u32 ports = port_count(base);
            found++;
            label("OHCI", i, "");
            field(" CTL ", xo_mmio_read32le(base + OHCI_CONTROL));
            field(" RH ", xo_mmio_read32le(base + OHCI_RHDESCA));
            xo_console_putc('\n');
            port_dump(base + OHCI_RHPORT, ports);
        }
        u32 op = ehci_operational(ehci_base[i]);
        if (!op) {
            label("EHCI", i, " ABSENT : CAP ");
            xo_console_hex(xo_mmio_read32le(ehci_base[i] + EHCI_CAPBASE));
            xo_console_putc('\n');
        } else {
            u32 ports = xo_mmio_read32le(ehci_base[i] + EHCI_HCSPARAMS) & 0xfu;
            if (ports > XO_USB_MAX_PORTS) ports = XO_USB_MAX_PORTS;
            label("EHCI", i, "");
            field(" CMD ", xo_mmio_read32le(op + EHCI_USBCMD));
            field(" STS ", xo_mmio_read32le(op + EHCI_USBSTS));
            xo_console_puts(" CFG ");
            xo_console_dec(xo_mmio_read32le(op + EHCI_CONFIGFLAG) & 1u);
            xo_console_putc('\n');
            port_dump(op + EHCI_PORTSC, ports);
        }
    }
    xo_console_color(XO_WHITE);
    return found;
}

/* Waits until (register & mask) == 0. Returns 1 on success. */
static u32 wait_clear(u32 address, u32 mask, u32 limit_ms) {
    /* Usually a few microseconds: look again at once before sleeping. */
    for (u32 i = 0; i < 64u; ++i)
        if (!(xo_mmio_read32le(address) & mask)) return 1;
    for (u32 elapsed = 0;; ++elapsed) {
        if (!(xo_mmio_read32le(address) & mask)) return 1;
        if (elapsed >= limit_ms) return 0;
        xo_delay_ms(1);
    }
}

/* 0 = absent, 1 = reset done and ports routed to OHCI, 2 = failed. */
static u32 ehci_reset(u32 base) {
    u32 op = ehci_operational(base);
    if (!op) return 0;
    xo_mmio_write32le(op + EHCI_USBINTR, 0);
    xo_mmio_write32le(op + EHCI_USBCMD, 0);          /* Stop, as XeLL already did. */
    for (u32 ms = 0; !(xo_mmio_read32le(op + EHCI_USBSTS) & EHCI_HALTED); ++ms) {
        if (ms >= 50u) return 2;
        xo_delay_ms(1);
    }
    xo_mmio_write32le(op + EHCI_USBCMD, EHCI_RESET);
    if (!wait_clear(op + EHCI_USBCMD, EHCI_RESET, 250)) return 2;
    /* Reset clears the configure flag: every port now belongs to OHCI. */
    return (xo_mmio_read32le(op + EHCI_CONFIGFLAG) & 1u) ? 2u : 1u;
}

/* 0 = absent, 1 = running with frames counting, 2 = reset failed,
 * 3 = started but the frame counter does not move, 4 = started but the
 * controller does not write the frame number into kernel memory. */
static u32 ohci_start(u32 index) {
    u32 base = ohci_base[index];
    hc[index].running = 0;
    if (!ohci_present(base)) return 0;
    u32 old = xo_mmio_read32le(base + OHCI_FMINTERVAL);
    u32 interval = old & 0x3fffu;
    if (interval < 0x2000u) interval = 0x2edfu;      /* 12000 bit times - 1 */
    /* Prepared before the reset: the 2 ms that follow it are for registers. */
    u8 *memory = block(index);
    for (u32 i = 0; i < BLOCK_BYTES; ++i) memory[i] = 0;
    put32(memory + AT_IDLE_ED, ED_SKIP);
    /* The periodic list always ends with the keyboard's own idle ED: the
     * pad's EDs are slipped in before it, never after. */
    put32(memory + AT_KBD_IDLE, ED_SKIP);
    put32(memory + AT_IDLE_ED + 12, bus(memory + AT_KBD_IDLE));
#ifndef XO_IN_LOADER
    pipes_init(index, memory);
    again_reset(index);                         /* V1.46.0: what was tried again on it, counted afresh. */
#endif
    for (u32 i = 0; i < 32u; ++i) put32(memory + AT_HCCA + i * 4u, bus(memory + AT_IDLE_ED));
    xo_dma_sync(memory, BLOCK_BYTES);
    hc[index].next_address = 1;
    hc[index].control = OHCI_OPERATIONAL | OHCI_PERIODIC;
    if (pad.bound && pad.controller == index) pad.bound = 0;
    if (kbd.bound && kbd.controller == index) kbd.bound = 0;
    if (disk.bound && disk.controller == index) disk.bound = disk.ready = 0;
    if (wifi.open && wifi.controller == index) wifi.open = 0;
    xo_mmio_write32le(base + OHCI_INTDISABLE, 0xffffffffu);
    xo_mmio_write32le(base + OHCI_CMDSTATUS, OHCI_HCR);
    if (!wait_clear(base + OHCI_CMDSTATUS, OHCI_HCR, 30)) return 2;
    /* The specification allows 2 ms from here to the operational state:
     * no console output and no delay until OHCI_CONTROL is written. */
    xo_mmio_write32le(base + OHCI_HCCA, bus(block(index) + AT_HCCA));
    xo_mmio_write32le(base + OHCI_CONTROLHEAD, 0);
    xo_mmio_write32le(base + OHCI_BULKHEAD, 0);
    xo_mmio_write32le(base + OHCI_FMINTERVAL, ((old ^ 0x80000000u) & 0x80000000u)
                      | ((((interval - 210u) * 6u) / 7u) << 16) | interval);
    xo_mmio_write32le(base + OHCI_PERIODICSTART, interval * 9u / 10u);
    /* Periodic list on: it only holds the idle ED until a pad is attached. */
    xo_mmio_write32le(base + OHCI_CONTROL, OHCI_OPERATIONAL | OHCI_PERIODIC);
    /* libxenon programs the frame timing after this point; some controllers
     * may drop values written while suspended, so they are written again. */
    xo_mmio_write32le(base + OHCI_FMINTERVAL, (xo_mmio_read32le(base + OHCI_FMINTERVAL) & 0x80000000u)
                      | ((((interval - 210u) * 6u) / 7u) << 16) | interval);
    xo_mmio_write32le(base + OHCI_PERIODICSTART, interval * 9u / 10u);
    xo_mmio_write32le(base + OHCI_INTDISABLE, 0xffffffffu);
    xo_mmio_write32le(base + OHCI_RHSTATUS, OHCI_LPSC);         /* Port power on. */
    u32 ports = port_count(base);
    for (u32 p = 0; p < ports; ++p) {
        xo_mmio_write32le(base + OHCI_RHPORT + p * 4u, PORT_POWER);
        hc[index].seen[p] = 0;
        hc[index].device[p].kind = XO_USB_NONE;
    }
    hc[index].ports = ports;
    u32 settle = (xo_mmio_read32le(base + OHCI_RHDESCA) >> 24) * 2u;
    xo_delay_ms(settle > 100u ? 100u : settle < 20u ? 20u : settle);
    u32 first = xo_mmio_read32le(base + OHCI_FMNUMBER) & 0xffffu;
    xo_delay_ms(5);
    u32 second = xo_mmio_read32le(base + OHCI_FMNUMBER) & 0xffffu;
    hc[index].running = 1;
    hc[index].pci_countdown = hc[index].pci_checked = 0;
    if (first == second) return 3;
    /* The controller must also be writing its frame number into our memory. */
    xo_dma_sync(memory + AT_HCCA + LINE, LINE);
    first = memory[AT_HCCA + 0x80] | ((u32)memory[AT_HCCA + 0x81] << 8);
    xo_delay_ms(5);
    xo_dma_sync(memory + AT_HCCA + LINE, LINE);
    second = memory[AT_HCCA + 0x80] | ((u32)memory[AT_HCCA + 0x81] << 8);
    return first == second ? 4u : 1u;
}

u32 xo_usb_start(void) {
    u32 running = 0;
    diagnosed = 0;
    /* The high-speed controllers are reset below: a key that was theirs
     * is found again by the ordinary ones. */
    if (disk.fast) disk.bound = disk.ready = disk.fast = 0;
#ifndef XO_IN_LOADER
    if (wifi.fast) wifi_close();            /* V1.41.0: the module comes back to the ordinary controller. */
    wfast.kept = 0;
#endif
    for (u32 i = 0; i < 2; ++i) {
        u32 result = ehci_reset(ehci_base[i]);
        xo_console_color(result == 1u ? XO_WHITE : XO_AMBER);
        label("EHCI", i, result == 1u ? " REMIS A ZERO, PORTS RENDUS A OHCI\n"
                         : result ? " ECHEC DE LA REMISE A ZERO\n" : " ABSENT\n");
    }
    for (u32 i = 0; i < 2; ++i) {
        u32 result = ohci_start(i);
        xo_console_color(result == 1u ? XO_GREEN : XO_AMBER);
        if (result == 1u || result == 3u || result == 4u) {
            running++;
            label("OHCI", i, result == 1u ? " DEMARRE, " : result == 3u
                  ? " DEMARRE MAIS TRAMES FIGEES, " : " DEMARRE MAIS MEMOIRE NON ECRITE, ");
            xo_console_dec(hc[i].ports);
            xo_console_puts(" PORTS\n");
        } else {
            label("OHCI", i, result ? " ECHEC DE LA REMISE A ZERO\n" : " ABSENT\n");
        }
    }
    xo_console_color(XO_WHITE);
    return running;
}

static void hex2(u32 value) {
    xo_console_putc("0123456789ABCDEF"[(value >> 4) & 15u]);
    xo_console_putc("0123456789ABCDEF"[value & 15u]);
}

static void hex4(u32 value) {
    hex2(value >> 8);
    hex2(value);
}

/* One control transfer, waited for. Returns 0 on success, 1 on timeout,
 * 2 for a bad argument, 0x100 | condition code when the device or the bus
 * reported an error (4 = stall, 5 = no answer). */
static u32 control(u32 index, const struct target *to, u32 type, u32 request,
                   u32 value, u32 windex, u8 *data, u32 length, u32 *actual) {
    u32 base = ohci_base[index];
    u8 *memory = block(index);
    u8 *ed = memory + AT_CONTROL_ED, *td = memory + AT_CONTROL_TD;
    u8 *setup = memory + AT_SETUP, *buffer = memory + AT_DATA;
    u32 in = type & 0x80u;
    if (actual) *actual = 0;
    if (length > DATA_BYTES || (length && !data)) return 2;
    setup[0] = (u8)type;
    setup[1] = (u8)request;
    setup[2] = (u8)value;
    setup[3] = (u8)(value >> 8);
    setup[4] = (u8)windex;
    setup[5] = (u8)(windex >> 8);
    setup[6] = (u8)length;
    setup[7] = (u8)(length >> 8);
    for (u32 i = 0; i < length; ++i) buffer[i] = in ? 0 : data[i];
    u32 status = bus(td + 32), tail = bus(td + 48);
    td_fill(td, TD_SETUP | TD_DATA0, bus(setup), 8, length ? bus(td + 16) : status);
    td_fill(td + 16, (in ? TD_IN : TD_OUT) | TD_DATA1 | TD_ROUND, bus(buffer), length, status);
    td_fill(td + 32, ((in && length) ? TD_OUT : TD_IN) | TD_DATA1, 0, 0, tail);
    td_fill(td + 48, 0, 0, 0, 0);
    put32(ed, to->address | (to->low_speed ? 0x2000u : 0) | (to->packet_bytes << 16));
    put32(ed + 4, tail);
    put32(ed + 8, bus(td));
    put32(ed + 12, 0);
    xo_dma_sync(ed, LINE);
    xo_dma_sync(buffer, DATA_BYTES);
    xo_mmio_write32le(base + OHCI_CONTROLHEAD, bus(ed));
    xo_mmio_write32le(base + OHCI_CONTROLCURRENT, 0);
    xo_mmio_write32le(base + OHCI_CONTROL, hc[index].control | OHCI_CONTROL_LIST);
    xo_mmio_write32le(base + OHCI_CMDSTATUS, OHCI_CLF);
    u32 outcome = 1;                         /* Timeout unless proven otherwise. */
    for (u32 ms = 0; ms < 1000u; ++ms) {
        xo_delay_ms(1);
        xo_dma_sync(ed, LINE);
        u32 head = get32(ed + 8);
        if (head & 1u) { outcome = 3; break; }               /* Halted. */
        if ((head & ~15u) == tail) { outcome = 0; break; }
    }
    /* List off, then one full frame so the controller has left the ED. */
    xo_mmio_write32le(base + OHCI_CONTROL, hc[index].control);
    xo_delay_ms(2);
    hc[index].last_interrupts = xo_mmio_read32le(base + OHCI_INTSTATUS);
    xo_mmio_write32le(base + OHCI_INTSTATUS, 0x7fu);
    xo_dma_sync(ed, LINE);
    if (outcome) {
        for (u32 i = 0; i < 3u; ++i) {
            u32 code = get32(td + i * 16u) >> 28;
            if ((i != 1u || length) && code && code != 15u) return 0x100u | code;
        }
        return 1;
    }
    if (length) {
        u32 current = get32(td + 16 + 4);
        u32 done = current ? current - bus(buffer) : length;
        if (done > length) return 2;
        xo_dma_sync(buffer, DATA_BYTES);
        if (in) for (u32 i = 0; i < done; ++i) data[i] = buffer[i];
        if (actual) *actual = done;
    }
    return 0;
}

/* Returns 1 when the port ends up enabled with a device still present. */
static u32 port_reset(u32 index, u32 port) {
    u32 address = ohci_base[index] + OHCI_RHPORT + port * 4u;
    xo_mmio_write32le(address, PORT_RESET);
    u32 status = 0;
    for (u32 ms = 0;; ++ms) {
        xo_delay_ms(1);
        status = xo_mmio_read32le(address);
        if (status & PORT_RESET_CHANGE) break;
        if (ms >= 100u) return 0;
    }
    xo_mmio_write32le(address, status & PORT_CHANGES);
    xo_delay_ms(20);                         /* Recovery time before SETUP. */
    status = xo_mmio_read32le(address);
    return (status & (PORT_CONNECTED | PORT_ENABLED)) == (PORT_CONNECTED | PORT_ENABLED);
}

/* First interrupt IN endpoint of an Xbox 360 pad interface (vendor class FF,
 * subclass 5D; protocol 01 = wired pad, 81 = wireless receiver slot). */
static u32 find_pad(const u8 *config, u32 length, u32 *endpoint, u32 *packet,
                    u32 *wireless, u32 *out_endpoint) {
    u32 match = 0, radio = 0, found = 0;
    *out_endpoint = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            if (found) return 1;             /* Next interface: stop looking. */
            match = config[i + 5] == 0xffu && config[i + 6] == 0x5du
                    && (config[i + 7] == 0x01u || config[i + 7] == 0x81u);
            radio = config[i + 7] == 0x81u;
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 3u) {
            if (!(config[i + 2] & 0x80u)) {
                if (!*out_endpoint) *out_endpoint = config[i + 2] & 15u;
            } else if (!found) {
                *endpoint = config[i + 2] & 15u;
                *packet = config[i + 4] | ((u32)config[i + 5] << 8);
                *wireless = radio;
                found = 1;
            }
        }
        i += size;
    }
    return found;
}

/* Queues one IN request. Only called while the pad queue is empty, when the
 * controller does not touch the ED: writing its tail pointer is then safe. */
static void pad_arm(void) {
    u8 *memory = block(pad.controller);
    u8 *ed = memory + AT_PAD_ED, *td = memory + AT_PAD_TD;
    u32 use = pad.tail, next = pad.tail ^ 1u;
    u8 *buffer = memory + AT_PAD_BUFFER + use * 64u;
    xo_dma_sync(buffer, 64);
    td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), pad.packet_bytes, bus(td + next * 16u));
    put32(ed + 4, bus(td + next * 16u));
    pad.tail = next;
    xo_dma_sync(ed, LINE);
}

static void pad_detach(void) {
    u8 *memory = block(pad.controller);
    put32(memory + AT_IDLE_ED + 12, bus(memory + AT_KBD_IDLE));
    xo_dma_sync(memory + AT_IDLE_ED, LINE);
    xo_delay_ms(2);                          /* The controller leaves the ED. */
    pad.bound = 0;
    pad.state.connected = 0;
    pad.state.buttons = 0;
}

static void pad_attach(u32 index, u32 port, const struct target *to, u32 endpoint,
                       u32 packet, u32 wireless, u32 out_endpoint) {
    u8 *memory = block(index);
    u8 *ed = memory + AT_PAD_ED, *td = memory + AT_PAD_TD;
    pad.controller = index;
    pad.port = port;
    pad.wireless = wireless;
    pad.packet_bytes = packet;
    pad.tail = 0;
    pad.packets = pad.errors = 0;
    pad.state.connected = wireless ? 0u : 1u;
    pad.state.buttons = pad.state.lt = pad.state.rt = 0;
    pad.state.lx = pad.state.ly = pad.state.rx = pad.state.ry = 0;
    put32(ed, to->address | (endpoint << 7) | ED_DIRECTION_IN
              | (to->low_speed ? 0x2000u : 0) | (packet << 16));
    put32(ed + 4, bus(td));
    put32(ed + 8, bus(td));
    /* The OUT endpoint follows the IN endpoint in the periodic list. It is
     * prepared here, while the controller cannot reach either of them. */
    u8 *out = memory + AT_OUT_ED;
    pad.out_endpoint = out_endpoint;
    pad.out_tail = 0;
    put32(out, to->address | (out_endpoint << 7) | ED_DIRECTION_OUT
               | (to->low_speed ? 0x2000u : 0) | (packet << 16));
    put32(out + 4, bus(memory + AT_OUT_TD));
    put32(out + 8, bus(memory + AT_OUT_TD));
    put32(out + 12, bus(memory + AT_KBD_IDLE));
    put32(ed + 12, out_endpoint ? bus(out) : bus(memory + AT_KBD_IDLE));
    pad.bound = 1;
#ifndef XO_IN_LOADER
    pad.rumble_big = pad.rumble_small = pad.rumble_due = 0;      /* V1.85.0: a new pad starts still. */
#endif
    pad_arm();
    put32(memory + AT_IDLE_ED + 12, bus(ed));
    xo_dma_sync(memory + AT_IDLE_ED, LINE);
}

/* ---- USB keyboard ------------------------------------------------------ */

/* First interrupt IN endpoint of a boot keyboard interface (class 03,
 * subclass 01, protocol 01). */
static u32 find_keyboard(const u8 *config, u32 length, u32 *endpoint, u32 *packet, u32 *interface) {
    u32 match = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            match = config[i + 5] == 0x03u && config[i + 6] == 0x01u && config[i + 7] == 0x01u;
            *interface = config[i + 2];
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 3u && (config[i + 2] & 0x80u)) {
            *endpoint = config[i + 2] & 15u;
            *packet = config[i + 4] | ((u32)config[i + 5] << 8);
            return 1;
        }
        i += size;
    }
    return 0;
}

static void kbd_arm(void) {
    u8 *memory = block(kbd.controller);
    u8 *ed = memory + AT_KBD_ED, *td = memory + AT_KBD_TD;
    u32 use = kbd.tail, next = kbd.tail ^ 1u;
    u8 *buffer = memory + AT_KBD_BUFFER + use * 64u;
    xo_dma_sync(buffer, 64);
    td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), kbd.packet_bytes, bus(td + next * 16u));
    put32(ed + 4, bus(td + next * 16u));
    kbd.tail = next;
    xo_dma_sync(ed, LINE);
}

static void kbd_detach(void) {
    u8 *memory = block(kbd.controller);
    put32(memory + AT_KBD_IDLE + 12, LIST_END(memory));
    xo_dma_sync(memory + AT_KBD_IDLE, LINE);
    xo_delay_ms(2);                          /* The controller leaves the ED. */
    kbd.bound = kbd.count = kbd.last = kbd.modifiers = 0;
}

static void kbd_attach(u32 index, u32 port, const struct target *to, u32 endpoint, u32 packet) {
    u8 *memory = block(index);
    u8 *ed = memory + AT_KBD_ED, *td = memory + AT_KBD_TD;
    kbd.controller = index;
    kbd.port = port;
    kbd.packet_bytes = packet > 8u ? 8u : packet;
    kbd.tail = kbd.errors = kbd.head = kbd.count = kbd.last = kbd.modifiers = 0;
    for (u32 i = 0; i < 6u; ++i) kbd.held[i] = 0;
    put32(ed, to->address | (endpoint << 7) | ED_DIRECTION_IN
              | (to->low_speed ? 0x2000u : 0) | (packet << 16));
    put32(ed + 4, bus(td));
    put32(ed + 8, bus(td));
    put32(ed + 12, LIST_END(memory));
    kbd.bound = 1;
    kbd_arm();
    put32(memory + AT_KBD_IDLE + 12, bus(ed));
    xo_dma_sync(memory + AT_KBD_IDLE, LINE);
}

void xo_usb_poll_keyboard(void) {
    if (!kbd.bound) return;
    u8 *memory = block(kbd.controller);
    u8 *ed = memory + AT_KBD_ED;
    xo_dma_sync(ed, LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if (!(head & 1u) && (head & ~15u) != tail) return;                  /* Waiting. */
    u32 used = kbd.tail ^ 1u;
    u8 *td = memory + AT_KBD_TD + used * 16u;
    u8 *buffer = memory + AT_KBD_BUFFER + used * 64u;
    if (head & 1u) {
        kbd.errors++;
        put32(ed + 8, tail | (head & 2u));                              /* Halted: clear, keep the toggle. */
    } else {
        u32 current = get32(td + 4);
        u32 bytes = current ? current - bus(buffer) : kbd.packet_bytes;
        xo_dma_sync(buffer, 64);
        /* A report: modifiers, a reserved byte, six keys down. Codes 0 to
         * 3 mean "nothing" or "too many keys at once". */
        if (bytes >= 8u && bytes <= 64u) {
            for (u32 i = 2; i < 8u; ++i) {
                u32 usage = buffer[i], before = 0;
                if (usage < 4u) continue;
                for (u32 k = 0; k < 6u; ++k) before |= kbd.held[k] == usage;
                if (before || kbd.count >= 8u) continue;
                u32 at = (kbd.head + kbd.count++) % 8u;
                kbd.queue[at][0] = usage;
                kbd.queue[at][1] = buffer[0];
                kbd.last = usage;
            }
            u32 still = 0;
            for (u32 k = 0; k < 6u; ++k) {
                kbd.held[k] = buffer[2u + k];
                still |= kbd.held[k] == kbd.last;
            }
            if (!still) kbd.last = 0;
            kbd.modifiers = buffer[0];
        }
        for (u32 i = 0; i < 8u; ++i) buffer[i] = 0;                     /* What was typed does not stay. */
    }
    kbd_arm();
}

u32 xo_usb_key_take(u32 *usage, u32 *modifiers) {
    if (!kbd.count || !usage || !modifiers) return 0;
    *usage = kbd.queue[kbd.head][0];
    *modifiers = kbd.queue[kbd.head][1];
    kbd.queue[kbd.head][0] = kbd.queue[kbd.head][1] = 0;
    kbd.head = (kbd.head + 1u) % 8u;
    kbd.count--;
    return 1;
}

u32 xo_usb_keyboard(void) { return kbd.bound; }

u32 xo_usb_key_held(u32 *modifiers) {
    if (!kbd.bound || !kbd.last) return 0;
    if (modifiers) *modifiers = kbd.modifiers;
    return kbd.last;
}

/* ---- USB storage, read-only ------------------------------------------- */

/* First storage interface (class 08, SCSI 06, bulk-only 50) with both bulk
 * endpoints of at most `largest` bytes: 64 as any full-speed key reports,
 * 512 at high speed. */
static u32 find_storage_sized(const u8 *config, u32 length, u32 *in, u32 *out, u32 *packet, u32 largest);
static u32 find_storage(const u8 *config, u32 length, u32 *in, u32 *out, u32 *packet) {
    return find_storage_sized(config, length, in, out, packet, 64);
}

static u32 find_storage_sized(const u8 *config, u32 length, u32 *in, u32 *out, u32 *packet, u32 largest) {
    u32 match = 0;
    *in = *out = *packet = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            if (*in && *out) return 1;
            *in = *out = 0;
            match = config[i + 5] == 0x08u && config[i + 6] == 0x06u && config[i + 7] == 0x50u;
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 2u) {
            u32 bytes = config[i + 4] | ((u32)config[i + 5] << 8);
            if (bytes && bytes <= largest) {
                *packet = bytes;
                if (config[i + 2] & 0x80u) { if (!*in) *in = config[i + 2] & 15u; }
                else if (!*out) *out = config[i + 2] & 15u;
            }
        }
        i += size;
    }
    return *in && *out;
}

/* One bulk transfer, waited for, on the pipe whose line (IN ED, OUT ED, two
 * TDs each) is at offset `at` of the controller's block. `in` selects the
 * direction; `tails` holds the queue tail index of each ED; `buffer` is
 * inside the pool. Returns 0 on success, 1 on timeout, 2 when the
 * endpoint was not idle, 0x100 | condition code on error (4 = stall). */
static u32 bulk_on(u32 controller, u32 at, u32 *tails, u32 in, u8 *buffer, u32 length,
                   u32 *actual, u32 limit_ms) {
    u32 base = ohci_base[controller];
    u8 *line = block(controller) + at;
    u8 *ed = line + (in ? 0u : 16u);
    u8 *td = line + 32u + (in ? 0u : 32u);
    if (actual) *actual = 0;
    xo_dma_sync(line, LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if ((head & 1u) || (head & ~15u) != tail) return 2;
    u32 use = tails[in], next = use ^ 1u;
    u32 end = bus(td + next * 16u);
    xo_dma_sync(buffer, length);
    td_fill(td + use * 16u, in ? (TD_IN | TD_ROUND) : TD_OUT, bus(buffer), length, end);
    put32(ed + 4, end);
    tails[in] = next;
    xo_dma_sync(line, LINE);
    xo_mmio_write32le(base + OHCI_CMDSTATUS, OHCI_BLF);
    for (u32 ms = 0; ms < limit_ms; ++ms) {
        xo_delay_ms(1);
        xo_dma_sync(line, LINE);
        head = get32(ed + 8);
        if (head & 1u) return 0x100u | (get32(td + use * 16u) >> 28);
        if ((head & ~15u) != end) continue;
        u32 current = get32(td + use * 16u + 4);
        u32 done = current ? current - bus(buffer) : length;
        if (done > length) return 2;
        xo_dma_sync(buffer, length);
        if (actual) *actual = done;
        return 0;
    }
    /* Give up: make the controller skip the ED, wait for it to leave, drop
     * the request while keeping the data toggle, then release the ED. */
    u32 flags = get32(ed);
    put32(ed, flags | ED_SKIP);
    xo_dma_sync(line, LINE);
    xo_delay_ms(2);
    xo_dma_sync(line, LINE);
    put32(ed + 8, end | (get32(ed + 8) & 2u));
    put32(ed, flags);
    xo_dma_sync(line, LINE);
    return 1;
}

/* The same on the key, through whichever controller has it. */
static u32 bulk(u32 in, u8 *buffer, u32 length, u32 *actual, u32 limit_ms) {
    if (disk.fast)
        return xo_ehci_bulk(disk.fast_port, disk.to.address, disk.endpoint[in], in, disk.fast_packet, buffer,
                            bus(buffer), length, actual, limit_ms, &disk.toggle[in]);
    return bulk_on(disk.controller, AT_BULK_ED, disk.tail, in, buffer, length, actual, limit_ms);
}

/* After a stall: the standard request, then data toggle back to DATA0. */
static void clear_halt(u32 in) {
    if (disk.fast) {
        xo_ehci_control(disk.fast_port, disk.to.address, 0x02, 1, 0, disk.endpoint[in] | (in ? 0x80u : 0), 0, 0, 0);
        disk.toggle[in] = 0;
        return;
    }
    u8 *memory = block(disk.controller);
    u8 *ed = memory + AT_BULK_ED + (in ? 0u : 16u);
    control(disk.controller, &disk.to, 0x02, 1, 0, disk.endpoint[in] | (in ? 0x80u : 0), 0, 0, 0);
    xo_dma_sync(memory + AT_BULK_ED, LINE);
    put32(ed + 8, get32(ed + 4));
    xo_dma_sync(memory + AT_BULK_ED, LINE);
}

/* One SCSI command. With `out` zero the data comes from the key and lands at
 * `area` (inside the pool, `room` bytes); otherwise the `length` bytes
 * already there are sent.
 * Returns 0 = done, 1 = the key refused the command, other = link failure. */
#ifndef XO_IN_LOADER
static u32 scsi_at_one(const u8 *command, u32 command_bytes, u32 length, u32 *actual, u32 out, u8 *area, u32 room);
static void (*storage_turn)(void);   /* V1.6.0: the kernel's hook (xo_usb_storage_on_turn). */
/* V1.46.0 (lot 4): two commands in a row whose link failed (no answer in time, a status that is not one): the
 * key and the console no longer agree on where they are, and every command after that failed until the key
 * was plugged again. Noted here; xo_usb_poll finds the key again as if it had just been plugged in, never in
 * the middle of a command. `key_revived`: how often since it was last plugged in. */
static u32 key_strikes, key_sick, key_revived;
static u32 scsi_at(const u8 *command, u32 command_bytes, u32 length, u32 *actual, u32 out, u8 *area, u32 room) {
    u32 code = scsi_at_one(command, command_bytes, length, actual, out, area, room);
    if (code < 0x200u) key_strikes = 0;
    else if (++key_strikes >= 2u) key_sick = 1;
    if (storage_turn) storage_turn();       /* V1.6.0: the Wi-Fi drained between two commands. */
    return code;
}
#define SCSI_AT scsi_at_one
#else
#define SCSI_AT scsi_at                     /* The loader keeps its own name and code. */
#endif
static u32 SCSI_AT(const u8 *command, u32 command_bytes, u32 length, u32 *actual, u32 out, u8 *area, u32 room) {
    u8 *memory = block(disk.controller);
    u8 *cbw = memory + AT_COMMAND, *csw = memory + AT_STATUS;
    u32 got = 0, code;
    if (actual) *actual = 0;
    if (length > room || command_bytes > 16u) return 2;
    for (u32 i = 0; i < 31u; ++i) cbw[i] = 0;
    put32(cbw, 0x43425355u);                 /* "USBC" */
    put32(cbw + 4, ++disk.tag);
    put32(cbw + 8, length);
    cbw[12] = out ? 0x00 : 0x80;             /* Direction of the data phase. */
    cbw[14] = (u8)command_bytes;
    for (u32 i = 0; i < command_bytes; ++i) cbw[15 + i] = command[i];
    code = bulk(0, cbw, 31, 0, 2000);
    if (code == 0x104u) clear_halt(0);
    if (code) return 0x200u | (code & 0xffu);
    if (length) {
        code = bulk(out ? 0u : 1u, area, length, &got, 5000);
        if (code == 0x104u) clear_halt(out ? 0u : 1u);   /* Refused: the status follows. */
        else if (code) return 0x300u | (code & 0xffu);
    }
    u32 status_bytes = 0;
    code = bulk(1, csw, 13, &status_bytes, 5000);
    if (code == 0x104u) {
        clear_halt(1);
        code = bulk(1, csw, 13, &status_bytes, 5000);
    }
    if (code) return 0x400u | (code & 0xffu);
    if (status_bytes != 13u || get32(csw) != 0x53425355u || get32(csw + 4) != disk.tag)
        return 0x500u;
    if (csw[12] > 1u) return 0x600u;         /* Phase error. */
    if (actual) *actual = got;
    return csw[12];
}

static u32 scsi_transfer(const u8 *command, u32 command_bytes, u32 length, u32 *actual, u32 out) {
    return scsi_at(command, command_bytes, length, actual, out, block(disk.controller) + AT_SECTOR, XO_USB_SECTOR);
}

static u32 scsi(const u8 *command, u32 command_bytes, u32 length, u32 *actual) {
    return scsi_transfer(command, command_bytes, length, actual, 0);
}

static void sense(void) {
    static const u8 request_sense[6] = {0x03, 0, 0, 0, 18, 0};
    scsi(request_sense, 6, 18, 0);
}

static void storage_detach(void) {
    u32 index = disk.controller;
    u8 *memory = block(index);
    disk.bound = disk.ready = 0;
    /* The list is stopped while it is changed. */
    hc[index].control &= ~OHCI_BULK_LIST;
    xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
    xo_delay_ms(2);
    if (wifi.open && wifi.controller == index) {
        /* The Wi-Fi pipes came after the key's endpoints: the list now
         * starts at them, and the connection does not notice (until M43 the
         * whole list stopped here, and unplugging the key cut the Wi-Fi). */
        xo_mmio_write32le(ohci_base[index] + OHCI_BULKHEAD, bus(memory + AT_WIFI_ED));
        xo_mmio_write32le(ohci_base[index] + OHCI_BULKCURRENT, 0);
        hc[index].control |= OHCI_BULK_LIST;
        xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
    }
}

/* Returns 0 when the key answers and has 512-byte blocks. */
static u32 storage_start(void) {
    static const u8 inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    static const u8 test_ready[6] = {0x00};
    static const u8 capacity[10] = {0x25};
    u8 *data = block(disk.controller) + AT_SECTOR;
    u32 got = 0, code = scsi(inquiry, 6, 36, &got);
    if (code) return 0x1000u | code;
    /* Vendor (8 characters) and product (16), single-spaced and trimmed. */
    char name[26];
    u32 count = 0;
    for (u32 i = 8; i < 32u && got >= 32u; ++i) {
        char ch = (data[i] >= 0x20 && data[i] <= 0x7e) ? (char)data[i] : ' ';
        if (i == 16u && count && name[count - 1] != ' ') name[count++] = ' ';
        if (ch == ' ' && (!count || name[count - 1] == ' ')) continue;
        name[count++] = ch;
    }
    if (count && name[count - 1] == ' ') count--;
    name[count] = 0;
    for (u32 attempt = 0;; ++attempt) {
        code = scsi(test_ready, 6, 0, 0);
        if (!code) break;
        if (code != 1u || attempt >= 30u) return 0x2000u | code;
        sense();                             /* Clears "just plugged in". */
        xo_delay_ms(100);
    }
    code = scsi(capacity, 10, 8, &got);
    if (code || got < 8u) return 0x3000u | code;
    u32 last = ((u32)data[0] << 24) | ((u32)data[1] << 16) | ((u32)data[2] << 8) | data[3];
    u32 size = ((u32)data[4] << 24) | ((u32)data[5] << 16) | ((u32)data[6] << 8) | data[7];
    if (size != XO_USB_SECTOR || last == 0xffffffffu) return 0x4000u;
    disk.blocks = last + 1u;
    disk.generation++;
    if (!disk.generation) disk.generation = 1;
    disk.ready = 1;
    xo_console_color(XO_GREEN);
    xo_console_puts("  CLE USB ");
    xo_console_puts(name);
    xo_console_puts(" : ");
    xo_console_dec(disk.blocks / 2048u);
    xo_console_puts(" MO\n");
    xo_console_color(XO_WHITE);
    return 0;
}

static void storage_attach(u32 index, u32 port, const struct target *to,
                           u32 in, u32 out, u32 packet) {
    u8 *memory = block(index);
    u8 *ed = memory + AT_BULK_ED, *td = memory + AT_BULK_TD;
    /* The Wi-Fi pipes, when they are open on this controller, stay in the
     * list, after the key's endpoints: the list is stopped while it is
     * rebuilt. */
    u32 keep = wifi.open && wifi.controller == index;
    if (keep) {
        hc[index].control &= ~OHCI_BULK_LIST;
        xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
        xo_delay_ms(2);
    }
    disk.controller = index;
    disk.port = port;
    disk.to.address = to->address;
    disk.to.low_speed = to->low_speed;
    disk.to.packet_bytes = to->packet_bytes;
    disk.endpoint[0] = out;
    disk.endpoint[1] = in;
    disk.tail[0] = disk.tail[1] = 0;
    disk.ready = 0;
    put32(ed, to->address | (in << 7) | ED_DIRECTION_IN | (packet << 16));
    put32(ed + 4, bus(td));
    put32(ed + 8, bus(td));
    put32(ed + 12, bus(ed + 16));
    put32(ed + 16, to->address | (out << 7) | ED_DIRECTION_OUT | (packet << 16));
    put32(ed + 20, bus(td + 32));
    put32(ed + 24, bus(td + 32));
    put32(ed + 28, keep ? bus(memory + AT_WIFI_ED) : 0);
    xo_dma_sync(memory + AT_BULK_ED, LINE);
    xo_mmio_write32le(ohci_base[index] + OHCI_BULKHEAD, bus(ed));
    xo_mmio_write32le(ohci_base[index] + OHCI_BULKCURRENT, 0);
    hc[index].control |= OHCI_BULK_LIST;
    xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
    disk.bound = 1;
}

/* ---- Command pipe of the internal Wi-Fi module (docs/WIFI.md) ----
 * In the Linux mwifiex driver, commands and events travel on endpoint 1. */
#define WIFI_VENDOR 0x045eu
#define WIFI_PRODUCT 0x0765u
#define WIFI_COMMAND_ENDPOINT 1u
#define WIFI_DATA_ENDPOINT 2u

/* A vendor interface (FF/FF/FF) whose endpoint 1 is bulk in both directions
 * with the same packet size of at most 64 bytes. */
static u32 find_wifi_pipe(const u8 *config, u32 length, u32 endpoint, u32 *packet) {
    u32 match = 0, in = 0, out = 0;
    *packet = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            if (in && out) break;
            in = out = 0;
            match = config[i + 5] == 0xffu && config[i + 6] == 0xffu && config[i + 7] == 0xffu;
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 2u
                   && (config[i + 2] & 15u) == endpoint) {
            u32 bytes = config[i + 4] | ((u32)config[i + 5] << 8);
            if (bytes && bytes <= 64u) {
                if (config[i + 2] & 0x80u) in = bytes;
                else out = bytes;
            }
        }
        i += size;
    }
    if (!in || in != out) return 0;
    *packet = in;
    return 1;
}

#ifndef XO_IN_LOADER
/* V1.41.0: the same, packets up to `largest` bytes (512 at high speed). */
static u32 find_wifi_pipe_sized(const u8 *config, u32 length, u32 endpoint, u32 *packet, u32 largest) {
    u32 match = 0, in = 0, out = 0;
    *packet = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            if (in && out) break;
            in = out = 0;
            match = config[i + 5] == 0xffu && config[i + 6] == 0xffu && config[i + 7] == 0xffu;
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 2u
                   && (config[i + 2] & 15u) == endpoint) {
            u32 bytes = config[i + 4] | ((u32)config[i + 5] << 8);
            if (bytes && bytes <= largest) {
                if (config[i + 2] & 0x80u) in = bytes;
                else out = bytes;
            }
        }
        i += size;
    }
    if (!in || in != out) return 0;
    *packet = in;
    return 1;
}
#endif

#ifndef XO_IN_LOADER
/* V1.7.0: the key's EDs head this controller's bulk list only while the key
 * is at ordinary speed. Taken at high speed, the key is the other
 * controller's: V1.6.0 took it so at power-on with the Wi-Fi module beside
 * it, the Wi-Fi was then appended after EDs that were no longer in service,
 * the bulk list stayed off, and every message to the module timed out (seen
 * on the console: "MODULE WIFI : ECHEC ENVOI 00000001"). */
#define KEY_ON_LIST(index) (disk.bound && !disk.fast && disk.controller == (index))
#else
#define KEY_ON_LIST(index) (disk.bound && disk.controller == (index))     /* The loader's, unchanged. */
#endif

/* Takes the pipe out of the bulk list. The key's EDs, when there are any on
 * the same controller, stay in service. */
static void wifi_close(void) {
    if (!wifi.open) return;
#ifndef XO_IN_LOADER
    if (wifi.fast) {                        /* V1.41.0: its queue let go; the controller goes on for the key. */
        xo_ehci_waiting(0);                 /* V1.43.0: and nothing kept of it. */
        wfast.held_first = wfast.held_count = 0;
        xo_ehci_stay_close();
        wifi.open = wifi.armed = wifi.fast = 0;
        wifi.part_left = 0;
        wfast.stage_left = wfast.stage_empty = wfast.part_empty = 0;
        return;
    }
#endif
    u32 index = wifi.controller;
    u8 *memory = block(index);
    wifi.open = wifi.armed = 0;
#ifndef XO_IN_LOADER
    wifi.part_left = 0;
#endif
    if (KEY_ON_LIST(index)) {
        xo_dma_sync(memory + AT_BULK_ED, LINE);
        put32(memory + AT_BULK_ED + 28, 0);
        xo_dma_sync(memory + AT_BULK_ED, LINE);
    } else {
        hc[index].control &= ~OHCI_BULK_LIST;
        xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
    }
    xo_delay_ms(2);                         /* The controller has left the EDs. */
}

#ifndef XO_IN_LOADER
/* V1.6.0 (the user's decision, 5 December 2026: "il faut avoir le contrôle
 * des ports usb à 100 %", step 1). Until V1.5.4 the module's data came in 64
 * bytes at a time, one packet armed for each of the kernel's turns, and the
 * data pipe's IN and OUT shared one line, so that every send withdrew the
 * pending read. With the kernel busy (the backup, a big copy) the module
 * could hand nothing over, filled up, refused what was sent ("ENVOIS SANS
 * REPONSE") and stayed deaf. Now: the IN transfer takes a whole frame (the
 * controller gathers its packets by itself), a send is one transfer, the
 * data pipe's OUT ED has a line of its own (no read withdrawn any more),
 * and the kernel's loop may drain the module between two commands of the
 * key (xo_usb_storage_on_turn). Kept out of the small loader. Its two
 * buffers are the pool's last page (AT_WIFI_FRAMES), one writer each (the
 * controller for the frame received, the processor for the frame sent). */
enum { AT_WIFI3_ED = 2688, WIFI_FRAME_TD = XO_USB_WIFI_FRAME + 64u };
_Static_assert(AT_WIFI3_ED >= AT_KBD_BUFFER + 128 && AT_WIFI3_ED + LINE <= BLOCK_BYTES, "the OUT line, its own");
#define WIFI_RX (xo_usb_pool + AT_WIFI_FRAMES)
#define WIFI_TX (xo_usb_pool + AT_WIFI_FRAMES + 2048u)
#define WIFI_RING (xo_usb_pool + AT_WIFI_RING)  /* V1.40.1: the batch's reads 1 to 4, a half page each. */
_Static_assert(WIFI_FRAME_TD <= 2048u, "a frame fits its half page");
/* V1.40.1: six TD places fill the IN line; bulk_on's pairs (use ^ 1) never leave them. */
_Static_assert(32 + WIFI_RX_SLOTS * 16 == LINE && WIFI_RX_SLOTS % 2 == 0, "the data pipe's TDs on its IN line");
static u8 wifi_part[WIFI_FRAME_TD];         /* V1.40.1: a frame of the batch, read packet by packet. */

/* ---- V1.41.0 to V1.41.2: the module at high speed ---- */
/* Its data: seven reads of 4 KiB, six armed (Linux's mwifiex: MWIFIEX_RX_DATA_URB 6 of MWIFIEX_RX_DATA_BUF_SIZE
 * 4 KiB), in the pool's last seven pages. Its commands' answers and its events are read when asked for, 1 KiB at
 * a time, as on the ordinary controller: V1.41.1 kept reads armed on that endpoint too and asked the module its
 * status, and the whole fast controller stopped 25 s after the start on the console; V1.41.0's way had run. */
#define WIFI_STAGE (xo_usb_pool + AT_FAST + XO_EHCI_FREE_AT)    /* An answer of the command pipe. */
enum { WIFI_STAGE_BYTES = 1024, WIFI_FAST_FRAME = 4096 };
#define WIFI_FAST_BUFFER(k) (xo_usb_pool + AT_WIFI_FAST + (k) * 4096u)
_Static_assert(XO_EHCI_FREE_AT + WIFI_STAGE_BYTES <= FAST_BYTES, "the answer's buffer in the fast page");
_Static_assert(WIFI_FAST_SLOTS <= XO_EHCI_STAY_MOST, "the frames' reads");

/* What a transfer brought, handed over 64 bytes at a time as the ordinary controller's packets came, then the
 * empty packet that ended a message of whole packets, once. */
static u32 wifi_hand(const u8 *from, u32 *at, u32 *left, u32 *empty, u8 *out, u32 capacity, u32 *bytes) {
    u32 n = *left < 64u ? *left : 64u;
    if (n > capacity) n = capacity;
    for (u32 i = 0; i < n; ++i) out[i] = from[*at + i];
    *at += n;
    *left -= n;
    if (!n) *empty = 0;
    *bytes = n;
    return 0;
}

/* V1.43.0 (lot 3 of the review of 10 December 2026): the module's frames taken while a transfer of the fast
 * controller waits. A send could wait a whole second for the module to take a frame while the six armed reads
 * were full and nothing read them (on the console: five of six full when the controller stopped, sends of a
 * second in the journal): the module, with nowhere to put what it had received, took nothing either. Now
 * kernel/ehci.c calls wifi_fast_keep while it waits: the frames read are kept here, in their order, WIFI_HELD
 * at most, and given before any other (wifi_fast_frame). */
enum { WIFI_HELD = 12, WIFI_HELD_STRIDE = WIFI_FRAME_TD + 8 };      /* A frame's place: its length, then it. */
static u8 wifi_held[WIFI_HELD * WIFI_HELD_STRIDE];
static u8 *held_room = wifi_held;           /* Twelve of its own, until the kernel lends more (xo_usb_wifi_room). */
static u32 held_most = WIFI_HELD;
static u8 *held_at(u32 index) { return held_room + index * WIFI_HELD_STRIDE; }

/* A larger room for the frames kept, lent for good (kernel/main.c: 128 KiB of the distributor, more than a
 * whole window of the network drive): taken while none is kept; 1 when it was. The memory is the processor's
 * only: no controller reads or writes it. */
u32 xo_usb_wifi_room(u8 *memory, u32 bytes) {
    if (wfast.held_count) return 0;
    u32 most = memory ? bytes / WIFI_HELD_STRIDE : 0;
    held_room = most > WIFI_HELD ? memory : wifi_held;
    held_most = most > WIFI_HELD ? most : (u32)WIFI_HELD;
    wfast.held_first = 0;
    return 1;
}

/* V1.56.0 (the user's "Oui, derrière le menu"): the kernel's turn while the Wi-Fi waits at high speed
 * (xo_usb_on_wait); never inside itself. */
static void (*wait_turn)(void);
static u32 wait_turn_inside;

static void wifi_wait_turn(void) {
    if (!wait_turn || wait_turn_inside) return;
    wait_turn_inside = 1;
    wait_turn();
    wait_turn_inside = 0;
}

static void wifi_fast_keep(void) {
    wifi_wait_turn();                       /* V1.56.0: before, so that what came meanwhile is kept below. */
    while (wfast.held_count < held_most) {
        u32 at = (wfast.held_first + wfast.held_count) % held_most, got = 0;
        u32 code = xo_ehci_stay_poll(held_at(at) + 8, WIFI_FRAME_TD, &got);
        if (code == 2u) {                   /* Too big: dropped, counted, the next one. */
            wfast.stats.too_big++;
            continue;
        }
        if (code) return;                   /* None now; or an error, which the next reader meets again. */
        put32(held_at(at), got);
        wfast.held_count++;
        wfast.stats.kept++;
    }
}

/* The module's next frame at high speed: one that was kept, else from the queue. xo_ehci_stay_poll's codes. */
static u32 wifi_fast_frame(u8 *out, u32 capacity, u32 *bytes) {
    if (!wfast.held_count) return xo_ehci_stay_poll(out, capacity, bytes);
    const u8 *held = held_at(wfast.held_first);
    u32 got = get32(held);
    wfast.held_first = (wfast.held_first + 1u) % held_most;
    wfast.held_count--;
    if (got > capacity) return 2;
    for (u32 i = 0; i < got; ++i) out[i] = held[8u + i];
    *bytes = got;
    return 0;
}

/* Its configuration taken again (the data toggles back to DATA0, as wifi_open does), then its data read by a
 * queue that stays. */
static u32 wifi_fast_open(void) {
    u32 code = xo_ehci_control(wfast.port, wfast.address, 0x00, 9, wfast.configuration, 0, 0, 0, 0);
    if (code) return code;
    u8 *buffers[WIFI_FAST_SLOTS];
    u32 buses[WIFI_FAST_SLOTS];
    for (u32 k = 0; k < WIFI_FAST_SLOTS; ++k) {
        buffers[k] = WIFI_FAST_BUFFER(k);
        buses[k] = bus(buffers[k]);
    }
    code = xo_ehci_stay_open(wfast.port, wfast.address, WIFI_DATA_ENDPOINT, wfast.packet, buffers, buses,
                             WIFI_FAST_SLOTS, WIFI_FAST_FRAME);
    if (code) return code;
    wfast.held_first = wfast.held_count = wfast.full_seen = 0;      /* V1.43.0. */
    xo_ehci_waiting(wifi_fast_keep);
    wfast.toggle[0][0] = wfast.toggle[0][1] = wfast.toggle[1][0] = wfast.toggle[1][1] = 0;
    wfast.stage_left = wfast.stage_empty = wfast.part_empty = 0;
    wfast.restarts_seen = wfast.told = 0;
    wifi.controller = wfast.controller;
    wifi.port = wfast.port;
    wifi.packet = wfast.packet;
    wifi.data = 1;
    wifi.armed = 0;
    wifi.part_left = 0;
    wifi.fast = wifi.open = 1;
    return 0;
}

/* V1.41.3: a hard error on one of the module's pipes at high speed (seen on the console with V1.41.2 after
 * 1 min 30 of a film: the link lost, the controller still running, the module's plug still in service). What
 * failed is written first: the error's code, its pipe (1 the queue of reads, 2 an answer, 3 a command sent,
 * 4 a frame sent), then the controller's and the queue's state, taken BEFORE anything is closed. Then the pipes
 * are taken up again in place: the configuration selected again (which clears a refused endpoint and puts the
 * data toggles back, as at every opening) and the queue opened again. The link goes on; what was in flight is
 * sent again by the connections. Three times in a row at most: WIFI_GOOD frames received forget them. Returns
 * 1 when the pipes are up again. */
enum { WIFI_FAIL_QUEUE = 1, WIFI_FAIL_ANSWER, WIFI_FAIL_COMMAND, WIFI_FAIL_FRAME, WIFI_STRIKES = 3, WIFI_GOOD = 200 };
static struct {
    u32 strikes, good;
    struct xo_ehci_state state;
} wfail;

static void tell_words(const char *label, const u32 *words, u32 count) {
    xo_console_puts(label);
    for (u32 i = 0; i < count; ++i) {
        xo_console_putc(' ');
        xo_console_hex(words[i]);
    }
    xo_console_putc('\n');
}

/* The controller's command, status and list registers, its plugs, the queue of reads (its head's current and
 * next descriptors and its token, its first and last reads, its restarts) and each read's token. */
static void tell_state(const struct xo_ehci_state *s) {
    u32 words[5] = {s->command, s->status, s->list, s->on, s->stays};
    tell_words("USB RAPIDE : ETAT", words, 5);
    tell_words("USB RAPIDE : PRISES", s->port, s->ports < 5u ? s->ports : 5u);
    words[0] = s->current;
    words[1] = s->onward;
    words[2] = s->token;
    words[3] = (s->first << 16) | s->last;
    words[4] = s->restarts;
    tell_words("USB RAPIDE : FILE", words, 5);
    tell_words("USB RAPIDE : LECTURES", s->slot, 4);
    tell_words("USB RAPIDE : LECTURES", s->slot + 4, 3);
    /* V1.42.1 (V1.42.0 on the console: the controller stopped on a host system error, its list register
     * holding an address that is no queue of ours): what tells where that address came from. Its PCI state;
     * where each queue leads, as the memory holds it (the head, the two working queues, the queue that
     * stays); the working queue in turn; and the first words of the memory, which a link of zero would have
     * made it take for a queue. */
    words[0] = s->pci;
    tell_words("USB RAPIDE : PCI", words, 1);
    tell_words("USB RAPIDE : TETES", s->link, 4);
    tell_words("USB RAPIDE : TRAVAIL", s->work, 5);
    xo_ram_low(words);
    tell_words("USB RAPIDE : BAS", words, 4);
}

static u32 wifi_fast_fail(u32 where, u32 code) {
    u32 words[3] = {code, where, wfail.strikes + 1u};
    xo_ehci_state(&wfail.state);
    wifi_close();
    xo_console_color(XO_AMBER);
    tell_words("USB RAPIDE : ERREUR", words, 3);
    tell_state(&wfail.state);
    xo_console_color(XO_WHITE);
    wfast.told = 1;                         /* Said: not again when the link is called lost. */
    if (++wfail.strikes > WIFI_STRIKES || wifi_fast_open()) return 0;
    wfail.good = 0;
    wfast.stats.recovered++;
    xo_console_puts("MODULE WIFI : VOIES REPRISES\n");
    return 1;
}

/* One message or frame, one transfer; an empty one after it when it fills its last packet. */
static u32 wifi_fast_send(u32 pipe, const u8 *data, u32 bytes, u32 limit_ms) {
    u32 endpoint = pipe ? WIFI_DATA_ENDPOINT : WIFI_COMMAND_ENDPOINT;
    for (u32 i = 0; i < bytes; ++i) WIFI_TX[i] = data[i];
    u32 code = xo_ehci_bulk(wfast.port, wfast.address, endpoint, 0, wfast.packet, WIFI_TX, bus(WIFI_TX), bytes, 0,
                            limit_ms, &wfast.toggle[pipe][0]);
    if (!code && bytes % wfast.packet == 0u)
        code = xo_ehci_bulk(wfast.port, wfast.address, endpoint, 0, wfast.packet, WIFI_TX, bus(WIFI_TX), 0, 0,
                            limit_ms, &wfast.toggle[pipe][0]);
    /* V1.41.3: taken up again: this one is not sent (1: nothing happened), the pipes are there for the next. */
    if (code > 1u && wifi_fast_fail(pipe ? WIFI_FAIL_FRAME : WIFI_FAIL_COMMAND, code)) return 1;
    return code;
}

/* The command pipe: an answer read whole (1 KiB at a time), then handed over by packets. The data pipe: a
 * frame from the queue that stays, `limit_ms` at most, then handed over the same way. */
static u32 wifi_fast_receive(u32 pipe, u8 *out, u32 capacity, u32 *bytes, u32 limit_ms) {
    u32 got = 0, code = 0;
    if (pipe) {
        if (!wifi.part_left && !wfast.part_empty) {
            for (u32 ms = 0;; ++ms) {
                code = wifi_fast_frame(wifi_part, sizeof(wifi_part), &got);      /* V1.43.0: a kept one first. */
                if (code != 1u || ms >= limit_ms) break;
                xo_delay_ms(1);
                wifi_wait_turn();                   /* V1.56.0. */
            }
            if (code > 2u && wifi_fast_fail(WIFI_FAIL_QUEUE, code)) return 1;      /* V1.41.3. */
            if (code) return code;
            wifi.part_at = 0;
            wifi.part_left = got;
            wfast.part_empty = got % 64u == 0u;
        }
        return wifi_hand(wifi_part, &wifi.part_at, &wifi.part_left, &wfast.part_empty, out, capacity, bytes);
    }
    if (!wfast.stage_left && !wfast.stage_empty) {
        code = xo_ehci_take(wfast.port, wfast.address, WIFI_COMMAND_ENDPOINT, wfast.packet, WIFI_STAGE,
                            bus(WIFI_STAGE), WIFI_STAGE_BYTES, &got, limit_ms, &wfast.toggle[0][1]);
        if (code > 1u && wifi_fast_fail(WIFI_FAIL_ANSWER, code)) return 1;         /* V1.41.3. */
        if (code) return code;
        wfast.stage_at = 0;
        wfast.stage_left = got;
        wfast.stage_empty = got < WIFI_STAGE_BYTES && got % 64u == 0u;
    }
    return wifi_hand(WIFI_STAGE, &wfast.stage_at, &wfast.stage_left, &wfast.stage_empty, out, capacity, bytes);
}
void xo_usb_storage_on_turn(void (*hook)(void)) { storage_turn = hook; }
void xo_usb_on_wait(void (*hook)(void)) { wait_turn = hook; }

/* bulk_on, the ED and its TDs given (the data pipe's OUT line). */
static u32 bulk_line(u32 controller, u8 *line, u32 *tail, u32 in, u8 *buffer, u32 length, u32 limit_ms) {
    u32 base = ohci_base[controller];
    u8 *ed = line, *td = line + 32u;
    xo_dma_sync(line, LINE);
    u32 head = get32(ed + 8), end_now = get32(ed + 4);
    if ((head & 1u) || (head & ~15u) != end_now) return 2;
    u32 use = *tail, next = use ^ 1u;
    u32 end = bus(td + next * 16u);
    if (length) xo_dma_sync(buffer, length);
    td_fill(td + use * 16u, in ? (TD_IN | TD_ROUND) : TD_OUT, bus(buffer), length, end);
    put32(ed + 4, end);
    *tail = next;
    xo_dma_sync(line, LINE);
    xo_mmio_write32le(base + OHCI_CMDSTATUS, OHCI_BLF);
    for (u32 ms = 0; ms < limit_ms; ++ms) {
        xo_delay_ms(1);
        xo_dma_sync(line, LINE);
        head = get32(ed + 8);
        if (head & 1u) return 0x100u | (get32(td + use * 16u) >> 28);
        if ((head & ~15u) == end) return 0;
    }
    u32 flags = get32(ed);                  /* Given up, as bulk_on does. */
    put32(ed, flags | ED_SKIP);
    xo_dma_sync(line, LINE);
    xo_delay_ms(2);
    xo_dma_sync(line, LINE);
    put32(ed + 8, end | (get32(ed + 8) & 2u));
    put32(ed, flags);
    xo_dma_sync(line, LINE);
    return 1;
}

/* The data pipe: its IN ED and TDs on one line, its OUT ED and TDs on another. */
static void wifi_data_pipe(u8 *in_line, u8 *out_line, u32 address, u32 endpoint, u32 packet, u32 next) {
    put32(in_line, address | (endpoint << 7) | ED_DIRECTION_IN | (packet << 16));
    put32(in_line + 4, bus(in_line + 32));
    put32(in_line + 8, bus(in_line + 32));
    put32(in_line + 12, bus(out_line));
    xo_dma_sync(in_line, LINE);
    put32(out_line, address | (endpoint << 7) | ED_DIRECTION_OUT | (packet << 16));
    put32(out_line + 4, bus(out_line + 32));
    put32(out_line + 8, bus(out_line + 32));
    put32(out_line + 12, next);
    xo_dma_sync(out_line, LINE);
}
#endif

/* One pipe's line: IN ED, OUT ED, their TDs. `next` continues the list. */
static void wifi_pipe(u8 *ed, u32 address, u32 endpoint, u32 packet, u32 next) {
    u8 *td = ed + 32u;
    put32(ed, address | (endpoint << 7) | ED_DIRECTION_IN | (packet << 16));
    put32(ed + 4, bus(td));
    put32(ed + 8, bus(td));
    put32(ed + 12, bus(ed + 16));
    put32(ed + 16, address | (endpoint << 7) | ED_DIRECTION_OUT | (packet << 16));
    put32(ed + 20, bus(td + 32));
    put32(ed + 24, bus(td + 32));
    put32(ed + 28, next);
    xo_dma_sync(ed, LINE);
}

/* Selects the module's configuration (which also puts its data toggles back
 * to DATA0) and adds its pipes to the bulk list: commands, then data when
 * the module offers bulk endpoint 2 with the same packet size. */
static u32 wifi_open(u32 index, u32 port, u32 configuration, u32 packet) {
    struct target to = {hc[index].address[port], 0, hc[index].packet0[port]};
    u8 *memory = block(index);
    u8 *ed = memory + AT_WIFI_ED, *data = memory + AT_WIFI2_ED;
    u32 data_packet = 0;
    u32 code = control(index, &to, 0x00, 9, configuration, 0, 0, 0, 0);
    if (code) return code;
    wifi.data = find_wifi_pipe(hc[index].raw_config[port], hc[index].raw_config_bytes[port],
                               WIFI_DATA_ENDPOINT, &data_packet) && data_packet == packet;
#ifdef XO_IN_LOADER
    if (wifi.data) wifi_pipe(data, to.address, WIFI_DATA_ENDPOINT, packet, 0);
#else
    if (wifi.data) wifi_data_pipe(data, memory + AT_WIFI3_ED, to.address, WIFI_DATA_ENDPOINT, packet, 0);
#endif
    wifi_pipe(ed, to.address, WIFI_COMMAND_ENDPOINT, packet, wifi.data ? bus(data) : 0);
    if (KEY_ON_LIST(index)) {
        /* The list already runs for the key, whose endpoints are idle between
         * two commands: the pipes are appended after the key's last ED. */
        xo_dma_sync(memory + AT_BULK_ED, LINE);
        put32(memory + AT_BULK_ED + 28, bus(ed));
        xo_dma_sync(memory + AT_BULK_ED, LINE);
    } else {
        xo_mmio_write32le(ohci_base[index] + OHCI_BULKHEAD, bus(ed));
        xo_mmio_write32le(ohci_base[index] + OHCI_BULKCURRENT, 0);
        hc[index].control |= OHCI_BULK_LIST;
        xo_mmio_write32le(ohci_base[index] + OHCI_CONTROL, hc[index].control);
    }
    wifi.controller = index;
    wifi.port = port;
    wifi.packet = packet;
    wifi.tail[0][0] = wifi.tail[0][1] = wifi.tail[1][0] = wifi.tail[1][1] = 0;
    wifi.armed = 0;
    wifi.open = 1;
    return 0;
}

u32 xo_usb_wifi_open(u32 *controller, u32 *port, u32 *code) {
    u32 index = 0, at = 0, found = 0, packet = 0;
    if (code) *code = 0;
#ifndef XO_IN_LOADER
    if (wfast.kept) {                       /* V1.41.0: the module at high speed. */
        if (controller) *controller = wfast.controller;
        if (port) *port = wfast.port;
        if (!wifi.open) {
            u32 failure = wifi_fast_open();
            if (failure) {
                if (code) *code = failure;
                return XO_USB_WIFI_REFUSED;
            }
        }
        return XO_USB_WIFI_OPEN;
    }
#endif
    for (u32 c = 0; c < 2u && !found; ++c)
        for (u32 p = 0; p < xo_usb_ports(c) && !found; ++p)
            if (hc[c].device[p].kind != XO_USB_NONE && hc[c].device[p].vendor == WIFI_VENDOR
                && hc[c].device[p].product == WIFI_PRODUCT) {
                index = c;
                at = p;
                found = 1;
            }
    if (!found) return XO_USB_WIFI_ABSENT;
    if (controller) *controller = index;
    if (port) *port = at;
    u32 kept = hc[index].raw_config_bytes[at];
    if (kept < 9u || !find_wifi_pipe(hc[index].raw_config[at], kept, WIFI_COMMAND_ENDPOINT, &packet))
        return XO_USB_WIFI_NO_PIPE;
    if (!wifi.open || wifi.controller != index || wifi.port != at) {
        wifi_close();
        u32 failure = wifi_open(index, at, hc[index].raw_config[at][5], packet);
        if (failure) {
            if (code) *code = failure;
            return XO_USB_WIFI_REFUSED;
        }
    }
    return XO_USB_WIFI_OPEN;
}

/* `pipe` 0: commands (endpoint 1); 1: data (endpoint 2). */
static u32 wifi_data_cancel(void);

static u32 wifi_send(u32 pipe, const u8 *data, u32 bytes, u32 limit_ms) {
#ifndef XO_IN_LOADER
    if (wifi.fast) return wifi_fast_send(pipe, data, bytes, limit_ms);     /* V1.41.0. */
    if (pipe) {                             /* V1.6.0: one transfer, on the OUT line of its own. */
        u8 *out_line = block(wifi.controller) + AT_WIFI3_ED;
        for (u32 i = 0; i < bytes; ++i) WIFI_TX[i] = data[i];
        u32 code = bulk_line(wifi.controller, out_line, &wifi.tail[1][0], 0, WIFI_TX, bytes, limit_ms);
        if (!code && bytes % wifi.packet == 0u)     /* Whole packets only: an empty one ends the message. */
            code = bulk_line(wifi.controller, out_line, &wifi.tail[1][0], 0, WIFI_TX, 0, limit_ms);
        if (code > 1u) wifi_close();
        return code;
    }
#endif
    u32 at = pipe ? AT_WIFI2_ED : AT_WIFI_ED;
    /* The pending read and the transfer about to be queued live on the same
     * line of the pool: the controller must not be writing there while it
     * is rewritten. The read is withdrawn first (it is armed again by the
     * next poll), unless its packet has already arrived, in which case the
     * controller is done with that line. */
    if (pipe) wifi_data_cancel();
    u8 *message = block(wifi.controller) + (pipe ? AT_WIFI2_DATA : AT_WIFI_DATA);
    /* One packet per transfer, each waited for: the endpoint is idle again
     * before the buffer is reused. */
    for (u32 sent = 0;;) {
        u32 chunk = bytes - sent < wifi.packet ? bytes - sent : wifi.packet;
        for (u32 i = 0; i < 64u; ++i) message[i] = i < chunk ? data[sent + i] : 0;
        u32 code = bulk_on(wifi.controller, at, wifi.tail[pipe], 0, message, chunk, 0, limit_ms);
        if (code > 1u) wifi_close();        /* Reopened, toggles reset, on the next open. */
        if (code) return code;
        sent += chunk;
        if (chunk < wifi.packet) return 0;  /* Short or empty packet: end of message. */
    }
}

#ifdef XO_IN_LOADER
/* Withdraws the read left pending on the data pipe, the way a timed-out
 * transfer is given up: skip the ED, let the controller leave it, drop the
 * request while keeping the data toggle. A packet that arrived in the
 * meantime is lost; callers only cancel when they are about to leave. */
/* Returns 1 when a packet had already arrived for it: the read then stays
 * recorded, for the next poll to collect, and nothing is touched. */
static u32 wifi_data_cancel(void) {
    if (!wifi.armed) return 0;
    u8 *ed = block(wifi.controller) + AT_WIFI2_ED;
    xo_dma_sync(ed, LINE);
    if ((get32(ed + 8) & ~15u) == wifi.armed_end) return 1;
    u32 flags = get32(ed);
    put32(ed, flags | ED_SKIP);
    xo_dma_sync(ed, LINE);
    xo_delay_ms(2);                         /* The controller has left the ED. */
    xo_dma_sync(ed, LINE);
    if ((get32(ed + 8) & ~15u) == wifi.armed_end) {     /* A packet came in just before. */
        put32(ed, flags);
        xo_dma_sync(ed, LINE);
        return 1;
    }
    put32(ed + 8, wifi.armed_end | (get32(ed + 8) & 2u));
    put32(ed, flags);
    xo_dma_sync(ed, LINE);
    wifi.armed = 0;
    return 0;
}
#else
/* V1.40.1, the kernel's: the batch armed on the data pipe withdrawn, as a timed-out transfer is given up:
 * skip the ED, let the controller leave it, drop the requests while keeping the data toggle. Returns 1 when a
 * frame had already come for the next one to be taken: then nothing is touched, for the next poll. */
static u32 wifi_data_cancel(void) {
    if (!wifi.armed) return 0;
    u8 *ed = block(wifi.controller) + AT_WIFI2_ED, *td = ed + 32u;
    xo_dma_sync(ed, LINE);
    if ((get32(ed + 8) & ~15u) != bus(td + wifi.rx_next * 16u)) return 1;
    u32 flags = get32(ed);
    put32(ed, flags | ED_SKIP);
    xo_dma_sync(ed, LINE);
    xo_delay_ms(2);                         /* The controller has left the ED. */
    xo_dma_sync(ed, LINE);
    if ((get32(ed + 8) & ~15u) != bus(td + wifi.rx_next * 16u)) {      /* A frame came in just before. */
        put32(ed, flags);
        xo_dma_sync(ed, LINE);
        return 1;
    }
    put32(ed + 8, wifi.armed_end | (get32(ed + 8) & 2u));
    put32(ed, flags);
    xo_dma_sync(ed, LINE);
    wifi.armed = 0;
    return 0;
}
#endif

#ifdef XO_IN_LOADER
u32 xo_usb_wifi_data_poll(u8 *out, u32 capacity, u32 *bytes) {
    if (bytes) *bytes = 0;
    if (!wifi.open || !wifi.data || !out || !bytes || capacity < 64u) return 3;
    u8 *line = block(wifi.controller) + AT_WIFI2_ED, *td = line + 32u;
    u8 *buffer = block(wifi.controller) + AT_WIFI2_DATA + 64u;
    const u32 room = 64u;
    xo_dma_sync(line, LINE);
    u32 head = get32(line + 8);
    if (!wifi.armed) {
        if ((head & 1u) || (head & ~15u) != get32(line + 4)) return 2;
        u32 use = wifi.tail[1][1], next = use ^ 1u;
        u32 end = bus(td + next * 16u);
        xo_dma_sync(buffer, room);
        td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), room, end);
        put32(line + 4, end);
        wifi.tail[1][1] = next;
        wifi.armed = 1;
        wifi.armed_td = use;
        wifi.armed_end = end;
        xo_dma_sync(line, LINE);
        xo_mmio_write32le(ohci_base[wifi.controller] + OHCI_CMDSTATUS, OHCI_BLF);
        return 1;
    }
    if (head & 1u) {                        /* The endpoint halted on an error. */
        u32 code = 0x100u | (get32(td + wifi.armed_td * 16u) >> 28);
        wifi_close();
        return code;
    }
    if ((head & ~15u) != wifi.armed_end) return 1;
    u32 current = get32(td + wifi.armed_td * 16u + 4);
    u32 done = current ? current - bus(buffer) : room;
    wifi.armed = 0;
    if (done > 64u) return 2;
    xo_dma_sync(buffer, room);
    for (u32 i = 0; i < done; ++i) out[i] = buffer[i];
    *bytes = done;
    return 0;
}
#else
/* V1.40.1: the buffer of the batch's read of rank `rank`: the first page's, then the two pages after it. */
static u8 *wifi_rx_buffer(u32 rank) { return rank ? WIFI_RING + (rank - 1u) * 2048u : WIFI_RX; }

/* The batch's rank of TD place `place`. */
static u32 wifi_rx_rank(u32 place) { return (place + WIFI_RX_SLOTS - wifi.rx_first) % WIFI_RX_SLOTS; }

/* Five reads armed at once, from the ED's tail on (where its head is: the controller has none of them, so that
 * the line may be written whole), each to the next TD place, the last one's next the new tail. */
static void wifi_rx_arm(u8 *line) {
    u8 *td = line + 32u;
    u32 first = wifi.tail[1][1];
    for (u32 rank = 0; rank + 1u < WIFI_RX_SLOTS; ++rank) {
        u32 use = (first + rank) % WIFI_RX_SLOTS, next = (use + 1u) % WIFI_RX_SLOTS;
        u8 *buffer = wifi_rx_buffer(rank);
        xo_dma_sync(buffer, WIFI_FRAME_TD);
        td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), WIFI_FRAME_TD, bus(td + next * 16u));
    }
    u32 tail = (first + WIFI_RX_SLOTS - 1u) % WIFI_RX_SLOTS;
    put32(line + 4, bus(td + tail * 16u));
    wifi.tail[1][1] = tail;
    wifi.rx_first = wifi.rx_next = first;
    wifi.rx_left = WIFI_RX_SLOTS - 1u;
    wifi.armed = 1;
    wifi.armed_end = bus(td + tail * 16u);
    xo_dma_sync(line, LINE);
    xo_mmio_write32le(ohci_base[wifi.controller] + OHCI_CMDSTATUS, OHCI_BLF);
}

/* V1.40.1, the kernel's: the batch's next frame, once the controller is past its read (the ED's head no longer
 * on its TD); the batch armed again once its last one is taken, the ED idle then. Returns 0 with a frame, 1
 * while none has come, 2 for a frame too big (dropped), 3 when nothing is open, 0x100 | the controller's code
 * when the ED halted on this read (the module is closed). */
u32 xo_usb_wifi_data_poll(u8 *out, u32 capacity, u32 *bytes) {
    if (bytes) *bytes = 0;
    if (!wifi.open || !wifi.data || !out || !bytes || capacity < 64u) return 3;
    if (wifi.fast) {                        /* V1.41.0: the queue that stays. V1.43.0: a kept frame first. */
        u32 code = wifi_fast_frame(out, capacity, bytes);
        if (code == 2u) {                   /* V1.41.1: too big for the caller: dropped, counted, nothing else. */
            wfast.stats.too_big++;
            return 1;
        }
        if (code > 2u) {                    /* V1.41.3: written, then taken up again when it can be. */
            if (wifi_fast_fail(WIFI_FAIL_QUEUE, code)) return 1;
            return 0x100u | (code & 0xffu);
        }
        if (!code) {
            wfast.stats.frames++;
            if (++wfail.good >= WIFI_GOOD) wfail.strikes = wfail.good = 0;
        }
        return code;
    }
    u8 *line = block(wifi.controller) + AT_WIFI2_ED, *td = line + 32u;
    xo_dma_sync(line, LINE);
    u32 head = get32(line + 8);
    if (!wifi.armed) {
        if ((head & 1u) || (head & ~15u) != get32(line + 4)) return 2;
        wifi_rx_arm(line);
        return 1;
    }
    u32 slot = wifi.rx_next;
    u8 *mine = td + slot * 16u;
    u32 code = get32(mine) >> 28;
    if ((head & ~15u) == bus(mine)) {       /* The controller is not past it. */
        if (!(head & 1u)) return 1;         /* Not yet. */
        wifi_close();                       /* Halted, nothing more to come. */
        return 0x100u | code;
    }
    if (code && (head & 1u)) {              /* This read is the one that failed. */
        wifi_close();
        return 0x100u | code;
    }
    u8 *buffer = wifi_rx_buffer(wifi_rx_rank(slot));
    u32 current = get32(mine + 4);
    u32 done = current ? current - bus(buffer) : WIFI_FRAME_TD;
    u32 wrong = done > WIFI_FRAME_TD || done > capacity;
    if (!wrong) {
        xo_dma_sync(buffer, WIFI_FRAME_TD);
        for (u32 i = 0; i < done; ++i) out[i] = buffer[i];
        *bytes = done;
    }
    wifi.rx_next = (slot + 1u) % WIFI_RX_SLOTS;
    if (--wifi.rx_left == 0u) {             /* The batch's last: the ED idle, all of them armed again. */
        wifi.armed = 0;
        if (!(head & 1u) && (head & ~15u) == get32(line + 4)) wifi_rx_arm(line);
    }
    return wrong ? 2u : 0u;
}
#endif

static u32 wifi_receive(u32 pipe, u8 *out, u32 capacity, u32 *bytes, u32 limit_ms) {
    u32 got = 0;
#ifndef XO_IN_LOADER
    if (wifi.fast) return wifi_fast_receive(pipe, out, capacity, bytes, limit_ms);     /* V1.41.0. */
    if (pipe) {
        /* V1.40.1: a frame the batch already holds, handed over as the module would, 64 bytes at a time. */
        if (!wifi.part_left && wifi_data_cancel()) {
            u32 code = xo_usb_wifi_data_poll(wifi_part, sizeof(wifi_part), &got);
            if (code) return code;
            wifi.part_at = 0;
            wifi.part_left = got;
            if (!got) return 0;             /* An empty one: the end of a message. */
        }
        if (wifi.part_left) {
            u32 n = wifi.part_left < 64u ? wifi.part_left : 64u;
            if (n > capacity) n = capacity;
            for (u32 i = 0; i < n; ++i) out[i] = wifi_part[wifi.part_at + i];
            wifi.part_at += n;
            wifi.part_left -= n;
            *bytes = n;
            return 0;
        }
    }
#endif
    if (pipe && wifi_data_cancel()) {
        /* The pending read already holds the packet asked for. */
        return xo_usb_wifi_data_poll(out, 64, bytes);
    }
    if (capacity > 64u) capacity = 64u;
    u8 *answer = block(wifi.controller) + (pipe ? AT_WIFI2_DATA : AT_WIFI_DATA) + 64u;
    u32 code = bulk_on(wifi.controller, pipe ? AT_WIFI2_ED : AT_WIFI_ED, wifi.tail[pipe], 1, answer,
                       capacity, &got, limit_ms);
    if (code > 1u) wifi_close();
    if (code) return code;
    for (u32 i = 0; i < got; ++i) out[i] = answer[i];
    *bytes = got;
    return 0;
}

#ifndef XO_IN_LOADER
u32 xo_usb_wifi_is_fast(void) { return wfast.kept; }

void xo_usb_wifi_take_stats(struct xo_usb_wifi_stats *out) {
    if (!out) return;
    u32 restarts = wifi.fast ? xo_ehci_stay_restarts() : wfast.restarts_seen;
    out->fast = wifi.fast;
    out->frames = wfast.stats.frames;
    out->too_big = wfast.stats.too_big;
    out->restarts = restarts - wfast.restarts_seen;
    out->recovered = wfast.stats.recovered;
    u32 full = wifi.fast ? xo_ehci_stay_full() : wfast.full_seen;       /* V1.43.0. */
    out->kept = wfast.stats.kept;
    out->full = full - wfast.full_seen;
    wfast.full_seen = full;
    wfast.restarts_seen = restarts;
    wfast.stats.frames = wfast.stats.too_big = wfast.stats.recovered = wfast.stats.kept = 0;
}

/* V1.41.2: the fast controller as it stands, once for each time the module is opened at high speed, when the
 * link is called lost and nothing was written yet (V1.41.3: a hard error writes it itself, before closing). */
void xo_usb_wifi_tell(void) {
    struct xo_ehci_state s;
    if (!wfast.kept || wfast.told) return;
    wfast.told = 1;
    xo_ehci_state(&s);
    xo_console_color(XO_AMBER);
    tell_state(&s);
    xo_console_color(XO_WHITE);
}

u32 xo_usb_wifi_slow(void) {
    if (!wfast.kept) return 0;
    if (wifi.fast) wifi_close();
    xo_ehci_release(wfast.port);
    wfast.kept = 0;
    if (!(disk.bound && disk.fast)) xo_ehci_stop();
    xo_console_color(XO_AMBER);
    xo_console_puts("MODULE WIFI : RIEN A HAUTE VITESSE, RETOUR A 12 MBIT/S\n");
    xo_console_color(XO_WHITE);
    return 1;
}
#endif

u32 xo_usb_wifi_send(const u8 *data, u32 bytes, u32 limit_ms) {
    if (!wifi.open || !data || !bytes || bytes > XO_USB_WIFI_MESSAGE) return 3;
    return wifi_send(0, data, bytes, limit_ms);
}

u32 xo_usb_wifi_receive(u8 *out, u32 capacity, u32 *bytes, u32 limit_ms) {
    if (bytes) *bytes = 0;
    if (!wifi.open || !out || !bytes || !capacity) return 3;
    return wifi_receive(0, out, capacity, bytes, limit_ms);
}

u32 xo_usb_wifi_data_send(const u8 *data, u32 bytes, u32 limit_ms) {
    if (!wifi.open || !wifi.data || !data || !bytes || bytes > XO_USB_WIFI_FRAME) return 3;
    return wifi_send(1, data, bytes, limit_ms);
}

u32 xo_usb_wifi_data_receive(u8 *out, u32 capacity, u32 *bytes, u32 limit_ms) {
    if (bytes) *bytes = 0;
    if (!wifi.open || !wifi.data || !out || !bytes || !capacity) return 3;
    return wifi_receive(1, out, capacity, bytes, limit_ms);
}

u32 xo_usb_controllers(void) { return 2; }

u32 xo_usb_ports(u32 controller) {
    return (controller < 2u && hc[controller].running) ? hc[controller].ports : 0;
}

u32 xo_usb_identity(u32 controller, u32 port, struct xo_usb_identity *out) {
    if (!out || port >= xo_usb_ports(controller) || !hc[controller].device[port].kind) return 0;
    out->kind = hc[controller].device[port].kind;
    out->vendor = hc[controller].device[port].vendor;
    out->product = hc[controller].device[port].product;
    out->device_class = hc[controller].device[port].device_class;
    return 1;
}

u32 xo_usb_descriptors(u32 controller, u32 port, const u8 **device, const u8 **config,
                       u32 *config_bytes) {
    if (!device || !config || !config_bytes || port >= xo_usb_ports(controller)
        || !hc[controller].device[port].kind) return 0;
    *device = hc[controller].raw_device[port];
    *config = hc[controller].raw_config[port];
    *config_bytes = hc[controller].raw_config_bytes[port];
    return 1;
}

u32 xo_usb_storage_generation(void) { return disk.ready ? disk.generation : 0; }
u32 xo_usb_storage_blocks(void) { return disk.ready ? disk.blocks : 0; }

u32 xo_usb_storage_read(u32 number, u8 *out) {
    if (!disk.ready || !out || number >= disk.blocks) return 1;
    u8 read10[10] = {0x28, 0, (u8)(number >> 24), (u8)(number >> 16), (u8)(number >> 8),
                     (u8)number, 0, 0, 1, 0};
    u32 got = 0, code = scsi(read10, 10, XO_USB_SECTOR, &got);
    if (code == 1u) {                        /* Refused once: ask why, retry. */
        sense();
        code = scsi(read10, 10, XO_USB_SECTOR, &got);
    }
    if (code || got != XO_USB_SECTOR) return code ? code : 2u;
    const u8 *data = block(disk.controller) + AT_SECTOR;
    for (u32 i = 0; i < XO_USB_SECTOR; ++i) out[i] = data[i];
    return 0;
}

u32 xo_usb_storage_read_many(u32 number, u32 count, u8 *out) {
    if (!disk.ready || !out || !count || count > XO_USB_RUN_SECTORS || number >= disk.blocks
        || count > disk.blocks - number) return 1;
    u8 read10[10] = {0x28, 0, (u8)(number >> 24), (u8)(number >> 16), (u8)(number >> 8),
                     (u8)number, 0, 0, (u8)count, 0};
    u8 *area = xo_usb_pool + AT_RUN;
    u32 bytes = count * XO_USB_SECTOR, got = 0;
    u32 code = scsi_at(read10, 10, bytes, &got, 0, area, RUN_BYTES);
    if (code == 1u) {                        /* Refused once: ask why, retry. */
        sense();
        code = scsi_at(read10, 10, bytes, &got, 0, area, RUN_BYTES);
    }
    if (code || got != bytes) return code ? code : 2u;
    for (u32 i = 0; i < bytes; ++i) out[i] = area[i];
    return 0;
}

u32 xo_usb_storage_write(u32 number, const u8 *data) {
    if (!disk.ready || !data || number >= disk.blocks) return 1;
    u8 write10[10] = {0x2a, 0, (u8)(number >> 24), (u8)(number >> 16), (u8)(number >> 8),
                      (u8)number, 0, 0, 1, 0};
    static const u8 commit[10] = {0x35};     /* SYNCHRONIZE CACHE */
    u8 *block_data = block(disk.controller) + AT_SECTOR;
    u32 sent = 0, code = 1;
    for (u32 attempt = 0; attempt < 2u && code; ++attempt) {
        /* Copied again on each attempt: sense() reuses the same buffer. */
        for (u32 i = 0; i < XO_USB_SECTOR; ++i) block_data[i] = data[i];
        code = scsi_transfer(write10, 10, XO_USB_SECTOR, &sent, 1);
        if (code == 1u) sense();             /* Refused once: ask why, retry. */
        else if (code) return code;
    }
    if (code || sent != XO_USB_SECTOR) return code ? code : 2u;
    /* Many keys have no cache and refuse this: a refusal is not an error. */
    if (scsi(commit, 10, 0, 0) == 1u) sense();
    return 0;
}

#ifndef XO_IN_LOADER                   /* V1.5.3: the kernel's only; the loader stays as it is. */
/* V1.5.3 (the user's decision): `count` sectors (1 to XO_USB_RUN_SECTORS) by
 * one WRITE (10), the same command as xo_usb_storage_write with a larger
 * count, through the run's area; for the backup's files only (kernel/disk.c,
 * xo_disk_write_many). One command instead of sixteen: the controller the
 * key shares with the Wi-Fi module at the front is busy far less. */
/* V1.31.1: SYNCHRONIZE CACHE after the run (`commit`), or later, by
 * xo_usb_storage_commit (the key's writer: once a piece, not once a run). */
static u32 write_run(u32 number, u32 count, const u8 *data, u32 commit_now) {
    if (!disk.ready || !data || !count || count > XO_USB_RUN_SECTORS || number >= disk.blocks
        || count > disk.blocks - number) return 1;
    u8 write10[10] = {0x2a, 0, (u8)(number >> 24), (u8)(number >> 16), (u8)(number >> 8),
                      (u8)number, 0, 0, (u8)count, 0};
    u8 *area = xo_usb_pool + AT_RUN;
    u32 bytes = count * XO_USB_SECTOR, sent = 0, code = 1;
    for (u32 attempt = 0; attempt < 2u && code; ++attempt) {
        for (u32 i = 0; i < bytes; ++i) area[i] = data[i];      /* Again on each attempt. */
        code = scsi_at(write10, 10, bytes, &sent, 1, area, RUN_BYTES);
        if (code == 1u) sense();             /* Refused once: ask why, retry. */
        else if (code) return code;
    }
    if (code || sent != bytes) return code ? code : 2u;
    return commit_now ? xo_usb_storage_commit() : 0u;
}

u32 xo_usb_storage_commit(void) {
    static const u8 commit[10] = {0x35};     /* SYNCHRONIZE CACHE */
    if (!disk.ready) return 1;
    if (scsi(commit, 10, 0, 0) == 1u) sense();  /* Many keys have no cache and refuse it: not an error. */
    return 0;
}

u32 xo_usb_storage_write_many(u32 number, u32 count, const u8 *data) { return write_run(number, count, data, 1); }
u32 xo_usb_storage_write_cached(u32 number, u32 count, const u8 *data) { return write_run(number, count, data, 0); }
#endif

/* Printed once, after the first failed control transfer: everything needed
 * to tell whether the controller ran the transfer and what it wrote back. */
static void diagnose(u32 index) {
    if (diagnosed) return;
    diagnosed = 1;
    u32 base = ohci_base[index];
    u8 *memory = block(index);
    u8 *ed = memory + AT_CONTROL_ED, *td = memory + AT_CONTROL_TD;
    xo_dma_sync(memory, BLOCK_BYTES);
    xo_console_color(XO_GREY);
    field("  CTL ", xo_mmio_read32le(base + OHCI_CONTROL));
    field(" CMD ", xo_mmio_read32le(base + OHCI_CMDSTATUS));
    field(" INT ", hc[index].last_interrupts);
    xo_console_puts("\n  TRAME ");
    hex4(xo_mmio_read32le(base + OHCI_FMNUMBER));
    xo_console_puts(" HCCA ");
    hex4(memory[AT_HCCA + 0x80] | ((u32)memory[AT_HCCA + 0x81] << 8));
    field(" FAIT ", xo_mmio_read32le(base + OHCI_DONEHEAD));
    field(" COUR ", xo_mmio_read32le(base + OHCI_CONTROLCURRENT));
    field("\n  ED ", bus(ed));
    field(" : ", get32(ed));
    field(" ", get32(ed + 4));
    field(" ", get32(ed + 8));
    field("\n  TD ", get32(td));
    field(" ", get32(td + 16));
    field(" ", get32(td + 32));
    field("\n  CBP ", get32(td + 16 + 4));
    field(" TETE ", get32(memory + AT_HCCA + 0x84));
    field(" FI ", xo_mmio_read32le(base + OHCI_FMINTERVAL));
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    if (!hc[index].pci_checked) {
        hc[index].pci_countdown = PCI_CHECK_POLLS;
        xo_console_puts("  CONTROLE PCI DANS 15 SECONDES\n");
    }
}

/* A controller that may not read memory cannot run any transfer. Done later
 * than the diagnostic so that it can be read first, and only once. */
static void pci_check(u32 index) {
    u32 config = ohci_config[index];
    hc[index].pci_checked = 1;
    u32 identity = xo_mmio_read32le(config);
    u32 command = xo_mmio_read32le(config + PCI_COMMAND);
    xo_console_color(XO_GREY);
    label("PCI OHCI", index, "");
    field(" ID ", identity);
    field(" CMD ", command);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    if (identity == 0xffffffffu || identity == 0) return;
    if ((command & PCI_MEMORY_AND_MASTER) == PCI_MEMORY_AND_MASTER) return;
    /* Low half only: the high half holds status bits cleared by writing 1. */
    xo_mmio_write32le(config + PCI_COMMAND, (command & 0xffffu) | PCI_MEMORY_AND_MASTER);
    xo_console_color(XO_AMBER);
    xo_console_puts("  ACCES MEMOIRE DU CONTROLEUR ACTIVE, NOUVEL ESSAI\n");
    xo_console_color(XO_WHITE);
    for (u32 p = 0; p < hc[index].ports; ++p) hc[index].seen[p] = 0;
}

#ifndef XO_IN_LOADER
/* V1.46.0 (lot 4): the failures said while a device on a controller's own plug is identified, counted: that
 * device is tried again (xo_usb_poll). Not those of a device behind the hub (`failures_off`). */
static u32 failures, failures_off;
#endif

static void failure(const char *step, u32 code) {
#ifndef XO_IN_LOADER
    if (!failures_off) ++failures;
#endif
    xo_console_color(XO_AMBER);
    xo_console_puts("  ECHEC ");
    xo_console_puts(step);
    xo_console_puts(" : ");
    xo_console_hex(code);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
}

static void pad_ask(void);

#ifndef XO_IN_LOADER
/* ---- V1.14.0 (M144, the user's decision of 6 December 2026: "Le hub, la
 * souris, plusieurs manettes"): more devices, the kernel only ----
 *
 * Each controller keeps five more pipes at the end of its block, two lines
 * each (AT_PIPES): the first line holds an idle ED that is always in the
 * periodic list, the pipe's IN ED, its two TDs and their two 32-byte
 * buffers; the second its OUT ED, two TDs and a 16-byte packet (pads only).
 * A pipe is linked by its own idle ED's pointer, never by rewriting another
 * pipe's line, and each line is written by the kernel only while its queue
 * is empty, as the pad's and the keyboard's.
 *
 * Followed the way libxenon's drivers/usb does (usbctrl.c, usbhid.c,
 * usbhub.c): the wireless receiver's four places (its interfaces 0, 2, 4, 6,
 * each with an IN and an OUT endpoint), the pads' lights (wired 01 03 n,
 * wireless 00 00 08 40+n, n = 2 + player - 1), a boot mouse (SET_PROTOCOL
 * 0 to its interface; its report: buttons, x, y, wheel), one hub (its
 * descriptor, each port powered, then reset and identified on a change its
 * interrupt endpoint reports). One hub, on a console's plug: no hub behind
 * a hub, no USB key behind one (the key stays on the console's plugs, the
 * small loader's and the fast switch's). Player 1 is the pad the loader's
 * code follows (`pad`); the others take 2 to 4 when they are linked. */
enum { PIPE_FREE, PIPE_PAD, PIPE_MOUSE, PIPE_HUB, PIPE_HIDPAD };
#define PIPE_BUFFER 32u
/* V1.85.0: a pad of another maker (kernel/hidpad.c) sends up to 64 bytes: its two buffers fill the pipe's
 * second line, which it does not use otherwise (it has no OUT endpoint here). */
#define HIDPAD_BUFFER 64u
#define HIDPADS 3u
#define HUB_PORTS 7u
static struct pipe {
    u32 kind, port, hub_port;               /* The console's plug; the hub's port, 1 to 7 (0: none). */
    u32 address, low_speed, packet, endpoint, out_endpoint;
    u32 tail, out_tail, errors, packets;
    u32 wireless, slot, player, light_due;  /* Pads: player 2 to 4, 0 while not linked. */
    u32 rumble_big, rumble_small, rumble_due;   /* V1.85.0. */
    struct xo_pad_state state;
} pipes[2][PIPES];
static u32 players_taken;                   /* Bit n - 1: player n has a pad (bit 0: `pad`'s). */
static u32 kbd_hub_port, pad_hub_port;      /* Where the keyboard and the first pad are on the hub; 0: not on it. */

static struct {
    u32 bound, controller, pipe, buttons, changed;
    int dx, dy, wheel;
} mouse;

static struct {
    u32 bound, controller, port, pipe, ports, delay, pending, first;
    struct target to;
    u32 seen[HUB_PORTS + 1u];
} hub;

static u8 *pipe_line(u32 c, u32 i) { return block(c) + AT_PIPES + i * PIPE_BYTES; }
static struct xo_hidpad hidpads[HIDPADS];   /* V1.85.0: what each pad of another maker's reports say. */
static u32 hidpads_used;                    /* Bit k: hidpads[k] belongs to a pipe. */

/* The buffer `use` (0 or 1) of a pipe, and how big it is. */
static u8 *pipe_buffer(u32 c, u32 i, u32 use, u32 *room) {
    u8 *line = pipe_line(c, i);
    if (pipes[c][i].kind == PIPE_HIDPAD) {
        *room = HIDPAD_BUFFER;
        return line + LINE + use * HIDPAD_BUFFER;
    }
    *room = PIPE_BUFFER;
    return line + 64 + use * PIPE_BUFFER;
}
static u32 pipe_next(u32 c, u32 i) { return i + 1u < PIPES ? bus(pipe_line(c, i + 1u)) : 0u; }

static void pipes_init(u32 index, u8 *memory) {
    for (u32 i = 0; i < PIPES; ++i) {
        u8 *idle = memory + AT_PIPES + i * PIPE_BYTES;
        put32(idle, ED_SKIP);
        put32(idle + 12, i + 1u < PIPES ? bus(idle + PIPE_BYTES) : 0u);
        struct pipe *p = &pipes[index][i];
        if ((p->kind == PIPE_PAD || p->kind == PIPE_HIDPAD) && p->player) players_taken &= ~(1u << (p->player - 1u));
        if (p->kind == PIPE_HIDPAD && p->slot < HIDPADS) hidpads_used &= ~(1u << p->slot);
        p->kind = PIPE_FREE;
        p->player = 0;
    }
    put32(memory + AT_KBD_IDLE + 12, LIST_END(memory));
    if (mouse.bound && mouse.controller == index) mouse.bound = 0;
    if (hub.bound && hub.controller == index) hub.bound = 0;
}

/* Queues one IN request; the pipe's queue is empty. */
static void pipe_arm(u32 c, u32 i) {
    struct pipe *p = &pipes[c][i];
    u8 *line = pipe_line(c, i), *ed = line + 16, *td = line + 32;
    u32 use = p->tail, next = use ^ 1u, room = 0;
    u8 *buffer = pipe_buffer(c, i, use, &room);
    td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), p->packet < room ? p->packet : room, bus(td + next * 16u));
    put32(ed + 4, bus(td + next * 16u));
    p->tail = next;
    xo_dma_sync(line, p->kind == PIPE_HIDPAD ? PIPE_BYTES : LINE);
}

static u32 pipe_take(u32 c) {
    for (u32 i = 0; i < PIPES; ++i)
        if (pipes[c][i].kind == PIPE_FREE) return i;
    return PIPES;
}

/* Prepared while the controller cannot reach it, then linked. */
static void pipe_attach(u32 c, u32 i, u32 kind, u32 port, u32 hub_port, const struct target *to, u32 endpoint,
                        u32 packet, u32 out_endpoint) {
    struct pipe *p = &pipes[c][i];
    u8 *line = pipe_line(c, i), *ed = line + 16, *td = line + 32, *out = line + LINE;
    p->kind = kind;
    p->port = port;
    p->hub_port = hub_port;
    p->address = to->address;
    p->low_speed = to->low_speed;
    p->packet = packet;
    p->endpoint = endpoint;
    p->out_endpoint = out_endpoint;
    p->tail = p->out_tail = p->errors = p->packets = 0;
    p->wireless = p->slot = p->player = p->light_due = 0;
    p->state.connected = p->state.buttons = p->state.lt = p->state.rt = 0;
    p->state.lx = p->state.ly = p->state.rx = p->state.ry = 0;
    u32 speed = to->low_speed ? 0x2000u : 0;
    put32(ed, to->address | (endpoint << 7) | ED_DIRECTION_IN | speed | (packet << 16));
    put32(ed + 4, bus(td));
    put32(ed + 8, bus(td));
    put32(ed + 12, out_endpoint ? bus(out) : pipe_next(c, i));
    if (out_endpoint) {
        put32(out, to->address | (out_endpoint << 7) | ED_DIRECTION_OUT | speed | (packet << 16));
        put32(out + 4, bus(out + 16));
        put32(out + 8, bus(out + 16));
        put32(out + 12, pipe_next(c, i));
        xo_dma_sync(out, LINE);
    }
    pipe_arm(c, i);
    put32(line + 12, bus(ed));
    xo_dma_sync(line, LINE);
}

static void pipe_detach(u32 c, u32 i) {
    struct pipe *p = &pipes[c][i];
    u8 *line = pipe_line(c, i);
    put32(line + 12, pipe_next(c, i));
    xo_dma_sync(line, LINE);
    xo_delay_ms(2);                          /* The controller leaves the EDs. */
    if ((p->kind == PIPE_PAD || p->kind == PIPE_HIDPAD) && p->player) players_taken &= ~(1u << (p->player - 1u));
    if (p->kind == PIPE_HIDPAD && p->slot < HIDPADS) hidpads_used &= ~(1u << p->slot);
    if (p->kind == PIPE_MOUSE && mouse.bound && mouse.controller == c && mouse.pipe == i) mouse.bound = 0;
    if (p->kind == PIPE_HUB && hub.bound && hub.controller == c && hub.pipe == i) hub.bound = 0;
    p->kind = PIPE_FREE;
    p->player = 0;
}

/* One finished IN request: 1 and its bytes, 2 after an error (cleared),
 * 0 while it waits. Armed again either way. */
static u32 pipe_poll(u32 c, u32 i, u8 *out, u32 *bytes) {
    struct pipe *p = &pipes[c][i];
    u8 *line = pipe_line(c, i), *ed = line + 16;
    xo_dma_sync(line, p->kind == PIPE_HIDPAD ? PIPE_BYTES : LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if (!(head & 1u) && (head & ~15u) != tail) return 0;
    u32 used = p->tail ^ 1u, result = 1, room = 0;
    u8 *td = line + 32 + used * 16u, *buffer = pipe_buffer(c, i, used, &room);
    *bytes = 0;
    if (head & 1u) {
        p->errors++;
        put32(ed + 8, tail | (head & 2u));   /* Halted: cleared, the toggle kept. */
        result = 2;
    } else {
        u32 current = get32(td + 4), size = p->packet < room ? p->packet : room;
        u32 n = current ? current - bus(buffer) : size;
        if (n > room) n = 0;
        for (u32 k = 0; k < n; ++k) out[k] = buffer[k];
        *bytes = n;
        p->packets++;
    }
    pipe_arm(c, i);
    return result;
}

/* One short packet on the pipe's OUT endpoint; 0 when it could not be
 * queued now (the last one still waits). */
static u32 pipe_send(u32 c, u32 i, const u8 *bytes, u32 count) {
    struct pipe *p = &pipes[c][i];
    if (!p->out_endpoint || count > 16u) return 0;
    u8 *out = pipe_line(c, i) + LINE, *td = out + 16;
    xo_dma_sync(out, LINE);
    u32 head = get32(out + 8), tail = get32(out + 4);
    if (head & 1u) {
        head = tail | (head & 2u);
        put32(out + 8, head);
    }
    if ((head & ~15u) != tail) return 0;
    u32 use = p->out_tail, next = use ^ 1u;
    for (u32 k = 0; k < count; ++k) out[48 + k] = bytes[k];
    td_fill(td + use * 16u, TD_OUT, bus(out + 48), count, bus(td + next * 16u));
    put32(out + 4, bus(td + next * 16u));
    p->out_tail = next;
    xo_dma_sync(out, LINE);
    return 1;
}

/* ---- more pads ---- */

static void say_player(u32 player, const char *what) {
    xo_console_color(XO_GREEN);
    xo_console_puts("MANETTE ");
    xo_console_dec(player);
    xo_console_puts(what);
    xo_console_color(XO_WHITE);
}

/* Its light, libxenon's command 2 + its index (player - 1). */
static void pipe_light(u32 c, u32 i) {
    struct pipe *p = &pipes[c][i];
    u8 wired[3] = {0x01, 0x03, (u8)(0x02u + p->player - 1u)};
    u8 radio[12] = {0x00, 0x00, 0x08, (u8)(0x40u + 0x02u + p->player - 1u)};
    if (!p->player) return;
    p->light_due = !(p->wireless ? pipe_send(c, i, radio, sizeof(radio)) : pipe_send(c, i, wired, sizeof(wired)));
}

static void pipe_rumble(u32 c, u32 i) {
    struct pipe *p = &pipes[c][i];
    u8 bytes[12];
    u32 count = rumble_bytes(p->wireless, p->rumble_big, p->rumble_small, bytes);
    if (pipe_send(c, i, bytes, count)) p->rumble_due = 0;
}

static void pipe_linked(u32 c, u32 i, u32 linked) {
    struct pipe *p = &pipes[c][i];
    if (linked && !p->player) {
        for (u32 n = 2; n <= 4u && !p->player; ++n)
            if (!(players_taken & (1u << (n - 1u)))) p->player = n;
        if (!p->player) return;              /* Four pads already. */
        players_taken |= 1u << (p->player - 1u);
        say_player(p->player, " CONNECTEE\n");
        pipe_light(c, i);
    } else if (!linked && p->player) {
        say_player(p->player, " ETEINTE\n");
        players_taken &= ~(1u << (p->player - 1u));
        p->player = 0;
        p->rumble_big = p->rumble_small = p->rumble_due = 0;
    }
}

/* The n-th Xbox 360 pad interface (vendor FF, 5D, wired 01 or receiver 81)
 * of a configuration: its IN and OUT interrupt endpoints. */
static u32 find_pad_place(const u8 *config, u32 length, u32 n, u32 *endpoint, u32 *packet, u32 *out_endpoint,
                          u32 *wireless) {
    u32 match = 0, seen = 0, found = 0;
    *endpoint = *out_endpoint = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            if (found) break;
            match = config[i + 5] == 0xffu && config[i + 6] == 0x5du && (config[i + 7] == 0x01u || config[i + 7] == 0x81u);
            if (match) {
                *wireless = config[i + 7] == 0x81u;
                match = seen++ == n;
            }
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 3u) {
            if (config[i + 2] & 0x80u) {
                if (!*endpoint) {
                    *endpoint = config[i + 2] & 15u;
                    *packet = config[i + 4] | ((u32)config[i + 5] << 8);
                    found = 1;
                }
            } else if (!*out_endpoint) {
                *out_endpoint = config[i + 2] & 15u;
            }
        }
        i += size;
    }
    return found && *packet && *packet <= 64u;
}

/* A pad (or a receiver's places) beyond the first: places `first` to 3. */
static void pads_more(u32 c, u32 port, u32 hub_port, const struct target *to, const u8 *config, u32 length, u32 first,
                      u32 configured, u32 configuration) {
    u32 radio = 0, e0 = 0, p0 = 0, o0 = 0;
    find_pad_place(config, length, 0, &e0, &p0, &o0, &radio);
    for (u32 n = first; n < 4u; ++n) {
        u32 endpoint = 0, packet = 0, out_endpoint = 0, wireless = 0;
        if (!find_pad_place(config, length, n, &endpoint, &packet, &out_endpoint, &wireless)) {
            /* The receiver's descriptor can be longer than what is kept:
             * its later places as libxenon finds them (endpoints 1 + 2n). */
            if (!radio || !n) return;
            endpoint = out_endpoint = 1u + 2u * n;
            packet = 32;
            wireless = 1;
        }
        u32 i = pipe_take(c);
        if (i == PIPES) {
            xo_console_puts("  PLUS DE PLACE POUR UNE MANETTE\n");
            return;
        }
        if (!configured) {
            if (control(c, to, 0x00, 9, configuration, 0, 0, 0, 0)) { failure("ACTIVATION", 0); return; }
            configured = 1;
        }
        pipe_attach(c, i, PIPE_PAD, port, hub_port, to, endpoint, packet, out_endpoint);
        struct pipe *p = &pipes[c][i];
        p->wireless = wireless;
        p->slot = n;
        if (wireless) {
            static const u8 poll[12] = {0x00, 0x00, 0x00, 0x40};
            pipe_send(c, i, poll, sizeof(poll));             /* Who is there (libxenon's usbctrl_poll). */
        } else {
            p->state.connected = 1;
            pipe_linked(c, i, 1);
            return;                                          /* A wired pad has one place. */
        }
    }
}

/* ---- the mouse ---- */

/* A boot mouse interface (class 03, subclass 01, protocol 02). */
static u32 find_mouse(const u8 *config, u32 length, u32 *endpoint, u32 *packet, u32 *interface) {
    u32 match = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            match = config[i + 5] == 0x03u && config[i + 6] == 0x01u && config[i + 7] == 0x02u;
            *interface = config[i + 2];
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 3u && (config[i + 2] & 0x80u)) {
            *endpoint = config[i + 2] & 15u;
            *packet = config[i + 4] | ((u32)config[i + 5] << 8);
            return *packet && *packet <= 64u;
        }
        i += size;
    }
    return 0;
}

static u32 mouse_attach(u32 c, u32 port, u32 hub_port, const struct target *to, u32 configuration, u32 endpoint,
                        u32 packet, u32 interface) {
    if (mouse.bound) {
        xo_console_puts("  UNE SOURIS EST DEJA SUIVIE\n");
        return 1;
    }
    u32 i = pipe_take(c);
    if (i == PIPES) {
        xo_console_puts("  PLUS DE PLACE POUR LA SOURIS\n");
        return 1;
    }
    u32 code = control(c, to, 0x00, 9, configuration, 0, 0, 0, 0);
    if (code) { failure("ACTIVATION", code); return 1; }
    control(c, to, 0x21, 0x0b, 0, interface, 0, 0, 0);     /* The boot protocol (libxenon's usbhid). */
    pipe_attach(c, i, PIPE_MOUSE, port, hub_port, to, endpoint, packet, 0);
    mouse.bound = 1;
    mouse.controller = c;
    mouse.pipe = i;
    mouse.buttons = 0;
    mouse.dx = mouse.dy = mouse.wheel = 0;
    xo_console_color(XO_GREEN);
    xo_console_puts("  SOURIS USB\n");
    xo_console_color(XO_WHITE);
    return 1;
}

/* ---- V1.85.0 (the user's "Manettes d'abord"): pads of other makers (kernel/hidpad.c) ---- */

/* An HID interface that is neither a boot keyboard nor a boot mouse (class 03, protocol 00), its interrupt IN
 * endpoint and its report descriptor's length (its HID descriptor, type 21). */
static u32 find_hidpad(const u8 *config, u32 length, u32 *endpoint, u32 *packet, u32 *interface, u32 *report_bytes) {
    u32 match = 0;
    *report_bytes = 0;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) {
            match = config[i + 5] == 0x03u && config[i + 7] == 0x00u;
            *interface = config[i + 2];
            *report_bytes = 0;
        } else if (kind == 0x21u && size >= 9u && match && config[i + 6] == 0x22u) {
            *report_bytes = config[i + 7] | ((u32)config[i + 8] << 8);
        } else if (kind == 5u && size >= 7u && match && (config[i + 3] & 3u) == 3u && (config[i + 2] & 0x80u)) {
            *endpoint = config[i + 2] & 15u;
            *packet = config[i + 4] | ((u32)config[i + 5] << 8);
            return *packet && *packet <= HIDPAD_BUFFER && *report_bytes;
        }
        i += size;
    }
    return 0;
}

/* 1 when the device was a pad of another maker (taken, or refused for want of room); 0 to look further. */
static u32 hidpad_attach(u32 c, u32 port, u32 hub_port, const struct target *to, u32 configuration, u32 endpoint,
                         u32 packet, u32 interface, u32 vendor, u32 product, u32 report_bytes) {
    u8 data[DATA_BYTES];
    u32 got = 0, slot = 0;
    while (slot < HIDPADS && (hidpads_used & (1u << slot))) ++slot;
    if (slot == HIDPADS) return 0;
    if (control(c, to, 0x00, 9, configuration, 0, 0, 0, 0)) return 0;
    /* Its report descriptor, the first 256 bytes of it at most (the pad's report is described first). */
    u32 code = control(c, to, 0x81, 6, 0x2200, interface, data, report_bytes < DATA_BYTES ? report_bytes : DATA_BYTES, &got);
    if (code || !xo_hidpad_parse(data, got, vendor, &hidpads[slot])) return 0;
    if ((players_taken & 14u) == 14u) {
        xo_console_puts("  QUATRE MANETTES DEJA SUIVIES\n");
        return 1;
    }
    u32 i = pipe_take(c);
    if (i == PIPES) {
        xo_console_puts("  PLUS DE PLACE POUR LA MANETTE\n");
        return 1;
    }
    control(c, to, 0x21, 0x0a, 0, interface, 0, 0, 0);     /* Its report when something changes (it may refuse). */
    if (vendor == 0x054cu && product == 0x0268u) {          /* The PlayStation 3's pad starts once asked to. */
        static const u8 start[4] = {0x42, 0x0c, 0x00, 0x00};
        u8 copy[4];
        for (u32 k = 0; k < 4u; ++k) copy[k] = start[k];
        control(c, to, 0x21, 0x09, 0x03f4, interface, copy, 4, 0);
    }
    pipes[c][i].kind = PIPE_HIDPAD;                          /* Before pipe_attach: its buffers are the HID ones. */
    pipe_attach(c, i, PIPE_HIDPAD, port, hub_port, to, endpoint, packet, 0);
    struct pipe *p = &pipes[c][i];
    p->slot = slot;
    hidpads_used |= 1u << slot;
    for (u32 n = 2; n <= 4u && !p->player; ++n)               /* 2 to 4, as the other pads beside the first; */
        if (!(players_taken & (1u << (n - 1u)))) p->player = n;   /* the menu and player 1 hear every pad. */
    if (p->player) players_taken |= 1u << (p->player - 1u);
    xo_console_color(XO_GREEN);
    xo_console_puts("  MANETTE USB ");
    hex4(vendor);
    xo_console_putc(':');
    hex4(product);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
    if (p->player) say_player(p->player, " CONNECTEE\n");
    return 1;
}

/* ---- the hub ---- */

static u32 is_hub(const u8 *device, const u8 *config, u32 length) {
    if (device[4] == 9u) return 1;
    for (u32 i = 0; i + 2u <= length;) {
        u32 size = config[i];
        if (size < 2u || i + size > length) break;
        if (config[i + 1] == 4u && size >= 9u && config[i + 5] == 9u) return 1;
        i += size;
    }
    return 0;
}

static u32 hub_request(u32 type, u32 request, u32 feature, u32 port) {
    return control(hub.controller, &hub.to, type, request, feature, port, 0, 0, 0);
}

static u32 hub_status(u32 port, u32 *status, u32 *change) {
    u8 data[4];
    u32 got = 0, code = control(hub.controller, &hub.to, 0xa3, 0, 0, port, data, 4, &got);
    if (code || got < 4u) return 1;
    *status = data[0] | ((u32)data[1] << 8);
    *change = data[2] | ((u32)data[3] << 8);
    return 0;
}

static void hub_attach(u32 c, u32 port, const struct target *to, u32 configuration, const u8 *config, u32 length) {
    if (hub.bound) {
        xo_console_puts("  UN HUB EST DEJA SUIVI\n");
        return;
    }
    u32 endpoint = 0, packet = 0;
    for (u32 i = 0, in_hub = 0; i + 2u <= length && !endpoint;) {
        u32 size = config[i], kind = config[i + 1];
        if (size < 2u || i + size > length) break;
        if (kind == 4u && size >= 9u) in_hub = config[i + 5] == 9u;
        else if (kind == 5u && size >= 7u && in_hub && (config[i + 3] & 3u) == 3u && (config[i + 2] & 0x80u)) {
            endpoint = config[i + 2] & 15u;
            packet = config[i + 4] | ((u32)config[i + 5] << 8);
        }
        i += size;
    }
    u32 i = pipe_take(c);
    if (!endpoint || !packet || packet > 8u || i == PIPES) {
        xo_console_puts(i == PIPES ? "  PLUS DE PLACE POUR LE HUB\n" : "  HUB SANS POINT D'INTERRUPTION\n");
        return;
    }
    u32 code = control(c, to, 0x00, 9, configuration, 0, 0, 0, 0);
    if (code) { failure("ACTIVATION", code); return; }
    u8 data[16];
    u32 got = 0;
    code = control(c, to, 0xa0, 6, 0x2900, 0, data, 9, &got);      /* Its descriptor. */
    if (code || got < 7u || data[1] != 0x29u || !data[2]) { failure("DESCRIPTEUR DU HUB", code); return; }
    hub.controller = c;
    hub.port = port;
    hub.to.address = to->address;                           /* Field by field: no structure copy. */
    hub.to.low_speed = to->low_speed;
    hub.to.packet_bytes = to->packet_bytes;
    hub.ports = data[2] < HUB_PORTS ? data[2] : HUB_PORTS;
    hub.delay = (u32)data[5] * 2u + 20u;                    /* libxenon's: bPwrOn2PwrGood * 2 + 20 ms. */
    if (hub.delay > 520u) hub.delay = 520u;
    for (u32 k = 0; k <= HUB_PORTS; ++k) hub.seen[k] = 0;
    hub.bound = 1;
    /* Each port's power on, as libxenon's usbhub_scan_ports, then its wait. */
    for (u32 k = 1; k <= hub.ports; ++k) {
        u32 status = 0, change = 0;
        if (!hub_status(k, &status, &change) && !(status & 0x100u)) hub_request(0x23, 3, 8, k);
    }
    xo_delay_ms(hub.delay);
    pipe_attach(c, i, PIPE_HUB, port, 0, to, endpoint, packet, 0);
    hub.pipe = i;
    hub.pending = 0xfeu;                                    /* Every port looked at once. */
    hub.first = 1;
    xo_console_color(XO_GREEN);
    xo_console_puts("  HUB USB, ");
    xo_console_dec(hub.ports);
    xo_console_puts(" PORTS\n");
    xo_console_color(XO_WHITE);
}

/* Everything on a port of the hub let go of (k), or on all of them (0). */
/* V1.46.0 (lot 4): an address for a new device of controller `c`: the next one in turn that no device still
 * there holds, from 1 to 127 and round again (they were given once each: after 126 plug-ins on a controller
 * nothing was recognised any more). 0: every one is held. */
static u32 hub_address[HUB_PORTS + 1u];        /* Of the devices behind the hub, by its ports; 0: none. */

static u32 address_held(u32 c, u32 address) {
    for (u32 p = 0; p < hc[c].ports; ++p)
        if (hc[c].seen[p] && hc[c].address[p] == address) return 1;
    if (hub.bound && hub.controller == c)
        for (u32 k = 1; k <= HUB_PORTS; ++k)
            if (hub_address[k] == address) return 1;
    return 0;
}

static u32 address_take(u32 c) {
    for (u32 tries = 0; tries < 127u; ++tries) {
        u32 address = hc[c].next_address;
        if (address < 1u || address > 127u) address = 1;
        hc[c].next_address = address >= 127u ? 1u : address + 1u;
        if (!address_held(c, address)) return address;
    }
    return 0;
}

static void hub_gone(u32 k) {
    u32 c = hub.controller;
    for (u32 j = 1; j <= HUB_PORTS; ++j)
        if (!k || j == k) hub_address[j] = 0;      /* V1.46.0: their addresses are free again. */
    if (kbd.bound && kbd.controller == c && kbd.port == hub.port && kbd_hub_port && (!k || kbd_hub_port == k)) {
        kbd_detach();
        xo_console_puts("CLAVIER DEBRANCHE\n");
    }
    if (pad.bound && pad.controller == c && pad.port == hub.port && pad_hub_port && (!k || pad_hub_port == k)) {
        pad_detach();
        xo_console_puts("MANETTE DEBRANCHEE\n");
    }
    for (u32 i = 0; i < PIPES; ++i) {
        struct pipe *p = &pipes[c][i];
        if (p->kind == PIPE_FREE || p->kind == PIPE_HUB || p->port != hub.port || !p->hub_port) continue;
        if (k && p->hub_port != k) continue;
        if ((p->kind == PIPE_PAD || p->kind == PIPE_HIDPAD) && p->player) say_player(p->player, " DEBRANCHEE\n");
        if (p->kind == PIPE_MOUSE) xo_console_puts("SOURIS DEBRANCHEE\n");
        pipe_detach(c, i);
    }
    if (k) hub.seen[k] = 0;
}

/* A device on port k of the hub, just reset: given an address, identified,
 * and followed when it is a keyboard, a pad or a mouse. */
static void hub_enumerate(u32 k, u32 low_speed) {
    u8 data[DATA_BYTES];
    u32 c = hub.controller, got = 0, code;
    struct target to = {0, low_speed, 8};
    code = control(c, &to, 0x80, 6, 0x0100, 0, data, 8, &got);
    if (code || got < 8u) { failure("DESCRIPTEUR", code); return; }
    u32 packet0 = data[7];
    if (packet0 != 8u && packet0 != 16u && packet0 != 32u && packet0 != 64u) packet0 = 8;
    u32 address = address_take(c);              /* V1.46.0: one that is free, not the next one for ever. */
    if (!address) { failure("PLUS D'ADRESSE", 0); return; }
    code = control(c, &to, 0x00, 5, address, 0, 0, 0, 0);
    if (code) { failure("ADRESSE", code); return; }
    hub_address[k] = address;
    xo_delay_ms(5);
    to.address = address;
    to.packet_bytes = packet0;
    u8 device[18];
    code = control(c, &to, 0x80, 6, 0x0100, 0, device, 18, &got);
    if (code || got < 18u) { failure("IDENTITE", code); return; }
    hub.seen[k] = 1;
    xo_console_color(XO_WHITE);
    xo_console_puts("  IDENTITE ");
    hex4(device[8] | ((u32)device[9] << 8));
    xo_console_putc(':');
    hex4(device[10] | ((u32)device[11] << 8));
    xo_console_puts(" CLASSE ");
    hex2(device[4]);
    xo_console_putc('\n');
    code = control(c, &to, 0x80, 6, 0x0200, 0, data, 9, &got);
    if (code || got < 9u) { failure("CONFIGURATION", code); return; }
    u32 total = data[2] | ((u32)data[3] << 8), configuration = data[5];
    if (total > DATA_BYTES) total = DATA_BYTES;
    code = control(c, &to, 0x80, 6, 0x0200, 0, data, total, &got);
    if (code) { failure("CONFIGURATION", code); return; }
    u32 endpoint = 0, packet = 0, interface = 0, wireless = 0, out_endpoint = 0, in = 0, out = 0;
    if (is_hub(device, data, got)) {
        xo_console_puts("  UN HUB SUR UN HUB N'EST PAS SUIVI\n");
    } else if (find_mouse(data, got, &endpoint, &packet, &interface)) {
        mouse_attach(c, hub.port, k, &to, configuration, endpoint, packet, interface);
    } else if (find_keyboard(data, got, &endpoint, &packet, &interface)) {
        if (kbd.bound) { xo_console_puts("  UN CLAVIER EST DEJA SUIVI\n"); return; }
        code = control(c, &to, 0x00, 9, configuration, 0, 0, 0, 0);
        if (code) { failure("ACTIVATION", code); return; }
        control(c, &to, 0x21, 0x0b, 0, interface, 0, 0, 0);
        control(c, &to, 0x21, 0x0a, 0, interface, 0, 0, 0);
        if (!packet || packet > 64u) { failure("TAILLE DE PAQUET", packet); return; }
        xo_console_color(XO_GREEN);
        xo_console_puts("  CLAVIER USB\n");
        xo_console_color(XO_WHITE);
        kbd_attach(c, hub.port, &to, endpoint, packet);
        kbd_hub_port = k;
    } else if (find_pad(data, got, &endpoint, &packet, &wireless, &out_endpoint)) {
        if (!packet || packet > 64u) { failure("TAILLE DE PAQUET", packet); return; }
        xo_console_color(XO_GREEN);
        xo_console_puts(wireless ? "  RECEPTEUR DE MANETTES SANS FIL\n" : "  MANETTE FILAIRE\n");
        xo_console_color(XO_WHITE);
        if (pad.bound) {
            pads_more(c, hub.port, k, &to, data, got, 0, 0, configuration);
            return;
        }
        code = control(c, &to, 0x00, 9, configuration, 0, 0, 0, 0);
        if (code) { failure("ACTIVATION", code); return; }
        pad_attach(c, hub.port, &to, endpoint, packet, wireless, out_endpoint);
        pad_hub_port = k;
        if (!wireless) xo_usb_pad_led();
        else pad_ask();
        if (wireless) pads_more(c, hub.port, k, &to, data, got, 1, 1, configuration);
    } else if (find_storage(data, got, &in, &out, &packet)) {
        xo_console_puts("  CLE USB SUR UN HUB : BRANCHEZ-LA SUR LA CONSOLE\n");
    } else {
        u32 report_bytes = 0;                   /* V1.85.0: a pad of another maker. */
        if (find_hidpad(data, got, &endpoint, &packet, &interface, &report_bytes))
            hidpad_attach(c, hub.port, k, &to, configuration, endpoint, packet, interface,
                          device[8] | ((u32)device[9] << 8), device[10] | ((u32)device[11] << 8), report_bytes);
    }
}

/* The ports whose change the hub reported (or all, once attached). */
static void hub_service(void) {
    if (!hub.bound || !hc[hub.controller].running || !hub.pending) return;
    u32 todo = hub.pending, first = hub.first;
    hub.pending = hub.first = 0;
    for (u32 k = 1; k <= hub.ports; ++k) {
        if (!(todo & (1u << k))) continue;
        u32 status = 0, change = 0;
        if (hub_status(k, &status, &change)) continue;
        if (change & 2u) hub_request(0x23, 1, 17, k);                  /* C_PORT_ENABLE. */
        if (!(change & 1u) && !(first && (status & 1u) && !hub.seen[k])) continue;
        if (change & 1u) hub_request(0x23, 1, 16, k);                  /* C_PORT_CONNECTION. */
        if (hub.seen[k]) hub_gone(k);
        xo_console_color(status & 1u ? XO_GREEN : XO_AMBER);
        xo_console_puts("HUB PORT ");
        xo_console_dec(k);
        xo_console_puts(!(status & 1u) ? " : DEBRANCHE\n" : (status & 0x200u) ? " : APPAREIL BASSE VITESSE\n"
                                                                             : " : APPAREIL PLEINE VITESSE\n");
        xo_console_color(XO_WHITE);
        if (!(status & 1u)) continue;
        /* Reset, as libxenon's usbhub_reset_device: until the reset bit
         * falls, then a rest, then its change cleared. */
        hub_request(0x23, 3, 4, k);
        u32 done = 0;
        for (u32 ms = 0; ms < 500u && !done; ms += 10u) {
            xo_delay_ms(10);
            done = !hub_status(k, &status, &change) && !(status & 0x10u);
        }
        xo_delay_ms(50);
        hub_request(0x23, 1, 20, k);                                   /* C_PORT_RESET. */
        if (!done || hub_status(k, &status, &change) || !(status & 2u)) {
            failure("REMISE A ZERO DU PORT DU HUB", status);
            continue;
        }
        failures_off = 1;                       /* V1.46.0: not the hub's own plug: nothing is tried again for it. */
        hub_enumerate(k, (status & 0x200u) != 0);
        failures_off = 0;
    }
}

/* ---- for the console's plugs: enumerate, the poll, the fast switch ---- */

/* A mouse or a hub on a console's plug; 1 when it was one of them. */
static u32 more_root(u32 c, u32 port, const struct target *to, u32 configuration, const u8 *config, u32 length) {
    u32 endpoint = 0, packet = 0, interface = 0;
    if (is_hub(hc[c].raw_device[port], config, length)) {
        hub_attach(c, port, to, configuration, config, length);
        return 1;
    }
    if (find_mouse(config, length, &endpoint, &packet, &interface))
        return mouse_attach(c, port, 0, to, configuration, endpoint, packet, interface);
    u32 report_bytes = 0;                       /* V1.85.0: a pad of another maker. */
    const u8 *device = hc[c].raw_device[port];
    if (find_hidpad(config, length, &endpoint, &packet, &interface, &report_bytes))
        return hidpad_attach(c, port, 0, to, configuration, endpoint, packet, interface,
                             device[8] | ((u32)device[9] << 8), device[10] | ((u32)device[11] << 8), report_bytes);
    return 0;
}

/* A plug of the console emptied, or every plug of a controller (port ~0u). */
static void more_unplugged(u32 c, u32 port) {
    if (hub.bound && hub.controller == c && (port == ~0u || hub.port == port)) hub_gone(0);
    for (u32 i = 0; i < PIPES; ++i) {
        struct pipe *p = &pipes[c][i];
        if (p->kind == PIPE_FREE || (port != ~0u && p->port != port)) continue;
        if ((p->kind == PIPE_PAD || p->kind == PIPE_HIDPAD) && p->player) say_player(p->player, " DEBRANCHEE\n");
        if (p->kind == PIPE_MOUSE) xo_console_puts("SOURIS DEBRANCHEE\n");
        pipe_detach(c, i);
    }
    if (!pad.bound) pad_hub_port = 0;
    if (!kbd.bound) kbd_hub_port = 0;
}

static u32 more_shares(u32 c) {
    u32 shares = 0;
    for (u32 i = 0; i < PIPES; ++i) {
        if (pipes[c][i].kind == PIPE_PAD) shares |= XO_SHARES_PAD;
        else if (pipes[c][i].kind != PIPE_FREE) shares |= XO_SHARES_OTHER;
    }
    return shares;
}

/* ---- for the kernel's loop ---- */

u32 xo_usb_poll_more(void) {
    u32 events = 0;
    u8 data[HIDPAD_BUFFER];
    for (u32 c = 0; c < 2u; ++c) {
        if (!hc[c].running) continue;
        for (u32 i = 0; i < PIPES; ++i) {
            struct pipe *p = &pipes[c][i];
            if (p->kind == PIPE_FREE) continue;
            u32 bytes = 0, got = pipe_poll(c, i, data, &bytes);
            if (p->kind == PIPE_PAD && p->light_due) pipe_light(c, i);
            else if (p->kind == PIPE_PAD && p->rumble_due) pipe_rumble(c, i);     /* V1.85.0: after its light. */
            if (got != 1u) continue;
            if (p->kind == PIPE_PAD) {
                u32 event = xo_pad_decode(data, bytes, p->wireless, &p->state);
                if (event & XO_PAD_LINK) pipe_linked(c, i, p->state.connected);
                if (p->player) events |= event;
            } else if (p->kind == PIPE_MOUSE && bytes >= 3u) {
                mouse.buttons = data[0] & 7u;
                mouse.dx += (int)(signed char)data[1];
                mouse.dy += (int)(signed char)data[2];
                if (bytes >= 4u) mouse.wheel += (int)(signed char)data[3];
                mouse.changed = 1;
            } else if (p->kind == PIPE_HIDPAD && p->slot < HIDPADS) {           /* V1.85.0. */
                if (xo_hidpad_decode(&hidpads[p->slot], data, bytes, &p->state) == XO_PAD_INPUT && p->player)
                    events |= XO_PAD_INPUT;
            } else if (p->kind == PIPE_HUB && bytes) {
                hub.pending |= (data[0] | (bytes > 1u ? (u32)data[1] << 8 : 0u)) & 0xfeu;
            }
        }
    }
    return events;
}

const struct xo_pad_state *xo_usb_player(u32 player) {
    if (player == 1u) return pad.bound && pad.state.connected ? &pad.state : 0;
    for (u32 c = 0; c < 2u; ++c)
        for (u32 i = 0; i < PIPES; ++i)
            if ((pipes[c][i].kind == PIPE_PAD || pipes[c][i].kind == PIPE_HIDPAD) && pipes[c][i].player == player
                && player)
                return &pipes[c][i].state;
    return 0;
}

u32 xo_usb_mouse_take(struct xo_usb_mouse *out) {
    if (!mouse.bound || !out) return 0;
    out->buttons = mouse.buttons;
    out->dx = mouse.dx;
    out->dy = mouse.dy;
    out->wheel = mouse.wheel;
    out->changed = mouse.changed;
    mouse.dx = mouse.dy = mouse.wheel = 0;
    mouse.changed = 0;
    return 1;
}

u32 xo_usb_hub_ports(void) { return hub.bound ? hub.ports : 0u; }

/* V1.34.0: for the top bar, read only: a mouse followed, and how many pads have a player's light. */
u32 xo_usb_mouse_there(void) { return mouse.bound; }

u32 xo_usb_pads(void) {
    u32 count = 0;
    for (u32 player = 1; player <= 4u; ++player) count += xo_usb_player(player) != 0;
    return count;
}
#endif

/* Resets the port, gives the device an address and reads who it is. */
static void enumerate(u32 index, u32 port, u32 low_speed) {
    u8 data[DATA_BYTES];
    u32 got = 0, code;
    struct target to = {0, low_speed, 8};
    if (!port_reset(index, port)) { failure("REMISE A ZERO DU PORT", 0); return; }
    code = control(index, &to, 0x80, 6, 0x0100, 0, data, 8, &got);
    if (code || got < 8u) { failure("DESCRIPTEUR", code); diagnose(index); return; }
    u32 packet0 = data[7];
    if (packet0 != 8u && packet0 != 16u && packet0 != 32u && packet0 != 64u) packet0 = 8;
#ifdef XO_IN_LOADER
    if (hc[index].next_address > 127u) { failure("PLUS D'ADRESSE", 0); return; }
    u32 address = hc[index].next_address++;
#else
    u32 address = address_take(index);          /* V1.46.0: one that is free, not the next one for ever. */
    if (!address) { failure("PLUS D'ADRESSE", 0); return; }
#endif
    code = control(index, &to, 0x00, 5, address, 0, 0, 0, 0);
    if (code) { failure("ADRESSE", code); return; }
    xo_delay_ms(5);
    to.address = address;
    to.packet_bytes = packet0;
    code = control(index, &to, 0x80, 6, 0x0100, 0, data, 18, &got);
    if (code || got < 18u) { failure("IDENTITE", code); return; }
    for (u32 i = 0; i < 18u; ++i) hc[index].raw_device[port][i] = data[i];
    hc[index].raw_config_bytes[port] = 0;
    hc[index].address[port] = address;
    hc[index].packet0[port] = packet0;
    hc[index].device[port].kind = XO_USB_UNKNOWN;
    hc[index].device[port].vendor = data[8] | ((u32)data[9] << 8);
    hc[index].device[port].product = data[10] | ((u32)data[11] << 8);
    hc[index].device[port].device_class = data[4];
    xo_console_color(XO_WHITE);
    xo_console_puts("  IDENTITE ");
    hex4(data[8] | ((u32)data[9] << 8));
    xo_console_putc(':');
    hex4(data[10] | ((u32)data[11] << 8));
    xo_console_puts(" CLASSE ");
    hex2(data[4]);
    xo_console_putc('\n');
    code = control(index, &to, 0x80, 6, 0x0200, 0, data, 9, &got);
    if (code || got < 9u) { failure("CONFIGURATION", code); return; }
    u32 total = data[2] | ((u32)data[3] << 8);
    u32 configuration = data[5];
    if (total > DATA_BYTES) total = DATA_BYTES;
    code = control(index, &to, 0x80, 6, 0x0200, 0, data, total, &got);
    if (code) { failure("CONFIGURATION", code); return; }
    hc[index].raw_config_bytes[port] = got < XO_USB_CONFIG_KEPT ? got : XO_USB_CONFIG_KEPT;
    for (u32 i = 0; i < hc[index].raw_config_bytes[port]; ++i) hc[index].raw_config[port][i] = data[i];
    u32 endpoint = 0, packet = 0, wireless = 0, out_endpoint = 0;
    u32 interface = 0;
#ifndef XO_IN_LOADER
    if (more_root(index, port, &to, configuration, data, got)) return;     /* V1.14.0: a hub, a mouse. */
#endif
    if (!kbd.bound && find_keyboard(data, got, &endpoint, &packet, &interface)) {
        code = control(index, &to, 0x00, 9, configuration, 0, 0, 0, 0);
        if (code) { failure("ACTIVATION", code); return; }
        /* The simple report of 8 bytes, and only when a key changes. Some
         * keyboards refuse one or the other and work all the same. */
        control(index, &to, 0x21, 0x0b, 0, interface, 0, 0, 0);
        control(index, &to, 0x21, 0x0a, 0, interface, 0, 0, 0);
        if (!packet || packet > 64u) { failure("TAILLE DE PAQUET", packet); return; }
        hc[index].device[port].kind = XO_USB_KEYBOARD;
        xo_console_color(XO_GREEN);
        xo_console_puts("  CLAVIER USB\n");
        xo_console_color(XO_WHITE);
        kbd_attach(index, port, &to, endpoint, packet);
#ifndef XO_IN_LOADER
        kbd_hub_port = 0;
#endif
        return;
    }
    if (!find_pad(data, got, &endpoint, &packet, &wireless, &out_endpoint)) {
        u32 in = 0, out = 0;
        if (disk.bound || !find_storage(data, got, &in, &out, &packet)) return;
        code = control(index, &to, 0x00, 9, configuration, 0, 0, 0, 0);
        if (code) { failure("ACTIVATION", code); return; }
        storage_attach(index, port, &to, in, out, packet);
        code = storage_start();
        if (code) {
            failure("CLE USB", code);
            storage_detach();
        } else {
            hc[index].device[port].kind = XO_USB_KEY;
        }
        return;
    }
    if (!packet || packet > 64u) { failure("TAILLE DE PAQUET", packet); return; }
    hc[index].device[port].kind = wireless ? XO_USB_PAD_RECEIVER : XO_USB_PAD;
    xo_console_color(XO_GREEN);
    xo_console_puts(wireless ? "  RECEPTEUR DE MANETTES SANS FIL" : "  MANETTE FILAIRE");
    xo_console_puts(", ENTREE ");
    hex2(0x80u | endpoint);
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
#ifdef XO_IN_LOADER
    if (pad.bound) { xo_console_puts("  UNE MANETTE EST DEJA SUIVIE\n"); return; }
#else
    if (pad.bound) {                         /* V1.14.0: another pad, or a receiver's places. */
        pads_more(index, port, 0, &to, data, got, 0, 0, configuration);
        return;
    }
#endif
    code = control(index, &to, 0x00, 9, configuration, 0, 0, 0, 0);
    if (code) { failure("ACTIVATION", code); return; }
    pad_attach(index, port, &to, endpoint, packet, wireless, out_endpoint);
    if (!wireless) xo_usb_pad_led();
    else pad_ask();
#ifndef XO_IN_LOADER
    pad_hub_port = 0;
    if (wireless) pads_more(index, port, 0, &to, data, got, 1, 1, configuration);   /* Its places 2 to 4. */
#endif
}

/* Sends one short packet to the pad. The idle line holding the OUT endpoint
 * is only written while its queue is empty, when the controller leaves it
 * alone; a packet still waiting simply makes this request a no-op. */
static void pad_send(const u8 *bytes, u32 count) {
    if (!pad.bound || !pad.out_endpoint || count > 16u) return;
    u8 *memory = block(pad.controller);
    u8 *ed = memory + AT_OUT_ED, *td = memory + AT_OUT_TD;
    xo_dma_sync(memory + AT_IDLE_ED, LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if (head & 1u) {                         /* Earlier packet failed: restart. */
        head = tail | (head & 2u);
        put32(ed + 8, head);
    }
    if ((head & ~15u) != tail) return;       /* Still busy. */
    u32 use = pad.out_tail, next = pad.out_tail ^ 1u;
    for (u32 i = 0; i < count; ++i) memory[AT_OUT_BUFFER + i] = bytes[i];
    td_fill(td + use * 16u, TD_OUT, bus(memory + AT_OUT_BUFFER), count, bus(td + next * 16u));
    put32(ed + 4, bus(td + next * 16u));
    pad.out_tail = next;
    xo_dma_sync(memory + AT_IDLE_ED, LINE);
}

/* Asks a wireless receiver who is there, as libxenon's usbctrl_poll does
 * each time it takes a receiver ("works as a poll"). Without it a pad that
 * was already linked is not announced again: seen on the console when the
 * receiver was found a second time, the pad stayed "waiting" (M43B, M45). */
static void pad_ask(void) {
    static const u8 poll[12] = {0x00, 0x00, 0x00, 0x40};
    if (pad.wireless) pad_send(poll, sizeof(poll));
}

/* LED commands as sent by libxenon usbctrl.c for the first player. */
#ifndef XO_IN_LOADER
/* V1.85.0: player 1's motors sent when its OUT endpoint is free (pad_send says nothing: looked at first). */
static void pad_rumble_try(void) {
    if (!pad.bound || !pad.out_endpoint) return;
    u8 *memory = block(pad.controller), *ed = memory + AT_OUT_ED, bytes[12];
    xo_dma_sync(memory + AT_IDLE_ED, LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if (!(head & 1u) && (head & ~15u) != tail) return;  /* Still busy: next time. */
    pad_send(bytes, rumble_bytes(pad.wireless, pad.rumble_big, pad.rumble_small, bytes));
    pad.rumble_due = 0;
}

/* V1.85.0 (the user's "Manettes d'abord", 23 December 2026): player 1 to 4's motors, 0 to 255 each; both 0
 * stops them. Kept and sent as soon as the pad can take it (its last packet gone). 0 when that player has
 * no pad with an OUT endpoint. */
u32 xo_usb_pad_rumble(u32 player, u32 big, u32 small) {
    if (big > 255u) big = 255u;
    if (small > 255u) small = 255u;
    if (player == 1u) {
        if (!pad.bound || !pad.out_endpoint) return 0;
        pad.rumble_big = big;
        pad.rumble_small = small;
        pad.rumble_due = 1;
        pad_rumble_try();
        return 1;
    }
    for (u32 c = 0; c < 2u; ++c)
        for (u32 i = 0; i < PIPES; ++i) {
            struct pipe *p = &pipes[c][i];
            if (p->kind != PIPE_PAD || !player || p->player != player || !p->out_endpoint) continue;
            p->rumble_big = big;
            p->rumble_small = small;
            p->rumble_due = 1;
            if (!p->light_due) pipe_rumble(c, i);
            return 1;
        }
    return 0;
}
#endif

void xo_usb_pad_led(void) {
    static const u8 wired[3] = {0x01, 0x03, 0x02};
    static const u8 wireless[12] = {0x00, 0x00, 0x08, 0x42};
    if (pad.wireless) pad_send(wireless, sizeof(wireless));
    else pad_send(wired, sizeof(wired));
}

/* ---- the key at high speed (include/ehci.h, docs/USB.md) ---- */

u32 xo_usb_storage_is_fast(void) { return disk.bound && disk.fast; }

/* Back to how it was before the switch: the high-speed controller is
 * reset, every plug returns to the ordinary one, and the next poll finds
 * the key there as if it had just been plugged in. */
static void fast_drop(void) {
    disk.bound = disk.ready = disk.fast = 0;
#ifndef XO_IN_LOADER
    /* V1.41.0: the Wi-Fi module stays at high speed: only the key's plug goes back. */
    if (wfast.kept && xo_ehci_on()) {
        if (disk.fast_port != wfast.port) xo_ehci_release(disk.fast_port);
        return;
    }
    if (wifi.fast) wifi_close();
    wfast.kept = 0;
#endif
    xo_ehci_stop();
}

#ifndef XO_IN_LOADER
/* V1.41.0: a high-speed device beside the key, at the switch. The Wi-Fi module stays on this controller: reset
 * again (a candidate key may have named it 1), named 2, its two pipes looked for up to 512 bytes; anything
 * else, or a module that does not play along, goes back to the ordinary controller as before. */
static void fast_other(u32 index, u32 port) {
    u8 data[DATA_BYTES];
    u32 got = 0, code = XO_EHCI_ERROR, packet = 0, data_packet = 0;
    if (wfast.kept || xo_ehci_port(port) != XO_EHCI_PORT_FAST) {
        xo_ehci_release(port);
        return;
    }
    xo_delay_ms(50);
    for (u32 attempt = 0; attempt < 3u; ++attempt) {
        code = xo_ehci_control(port, 0, 0x80, 6, 0x0100, 0, data, 18, &got);
        if (!code && got >= 18u) break;
        if (!code) code = XO_EHCI_ERROR;
        xo_delay_ms(100);
    }
    if (code || (data[8] | ((u32)data[9] << 8)) != WIFI_VENDOR || (data[10] | ((u32)data[11] << 8)) != WIFI_PRODUCT) {
        xo_ehci_release(port);
        return;
    }
    xo_delay_ms(50);
    code = xo_ehci_control(port, 0, 0x00, 5, WIFI_FAST_ADDRESS, 0, 0, 0, 0);
    if (!code) {
        xo_delay_ms(5);
        code = xo_ehci_control(port, WIFI_FAST_ADDRESS, 0x80, 6, 0x0200, 0, data, 9, &got);
        if (!code && got < 9u) code = XO_EHCI_ERROR;
    }
    if (!code) {
        u32 total = data[2] | ((u32)data[3] << 8);
        if (total > DATA_BYTES) total = DATA_BYTES;
        code = xo_ehci_control(port, WIFI_FAST_ADDRESS, 0x80, 6, 0x0200, 0, data, total, &got);
    }
    if (code || !find_wifi_pipe_sized(data, got, WIFI_COMMAND_ENDPOINT, &packet, 512u)
        || !find_wifi_pipe_sized(data, got, WIFI_DATA_ENDPOINT, &data_packet, 512u) || data_packet != packet
        || packet < 64u || WIFI_FAST_FRAME % packet || WIFI_STAGE_BYTES % packet) {
        xo_ehci_release(port);
        xo_console_color(XO_AMBER);
        xo_console_puts("MODULE WIFI : RENDU AU CONTROLEUR ORDINAIRE\n");
        xo_console_color(XO_WHITE);
        return;
    }
    wfast.kept = 1;
    wfail.strikes = wfail.good = 0;             /* V1.41.3. */
    wfast.controller = index;
    wfast.port = port;
    wfast.address = WIFI_FAST_ADDRESS;
    wfast.configuration = data[5];
    wfast.packet = packet;
    xo_console_puts("MODULE WIFI : HAUTE VITESSE, PAQUETS DE ");
    xo_console_dec(packet);
    xo_console_puts(" OCTETS\n");
}
#define FAST_OTHER(port) fast_other(index, (port))
#else
#define FAST_OTHER(port) xo_ehci_release(port)
#endif

u32 xo_usb_storage_shares(void) {
    u32 shares = 0;
    if (!disk.bound || disk.fast) return 0;
    u32 index = disk.controller;
    for (u32 p = 0; p < hc[index].ports; ++p) {
        const struct xo_usb_identity *d = &hc[index].device[p];
        if (!hc[index].seen[p] || d->kind == XO_USB_KEY) continue;
        if (d->kind == XO_USB_PAD || d->kind == XO_USB_PAD_RECEIVER) shares |= XO_SHARES_PAD;
        else if (d->kind == XO_USB_KEYBOARD) shares |= XO_SHARES_KEYBOARD;
        else if (d->vendor == WIFI_VENDOR && d->product == WIFI_PRODUCT) shares |= XO_SHARES_WIFI;
        else shares |= XO_SHARES_OTHER;
    }
    if (pad.bound && pad.controller == index) shares |= XO_SHARES_PAD;
    if (wifi.open && wifi.controller == index) shares |= XO_SHARES_WIFI;
#ifndef XO_IN_LOADER
    shares |= more_shares(index);
#endif
    return shares;
}

u32 xo_usb_storage_fast(struct xo_usb_fast *report, u32 shared_allowed) {
    u8 data[DATA_BYTES];
    struct xo_usb_fast unused;
    if (!report) report = &unused;
    report->controller = report->stage_code = report->plugs = report->fast_plugs = report->packet = 0;
    report->shares = 0;
    if (disk.bound && disk.fast) return XO_FAST_ALREADY;
    if (!disk.bound || !disk.ready) return XO_FAST_NO_KEY;
    u32 index = disk.controller;
    report->controller = index;
    report->shares = xo_usb_storage_shares();
    /* Taking the controller unplugs everything on it for an instant. A
     * keyboard comes back by itself and nobody notices; for anything else
     * the caller must have said that it accepts the interruption. */
    if ((report->shares & ~XO_SHARES_KEYBOARD) && !shared_allowed) return XO_FAST_SHARED;
    /* Looked at before anything is undone: a controller that is not as
     * expected leaves the key exactly as it is. */
    u32 code = xo_ehci_check(index);
    if (code) {
        report->stage_code = code;
        return XO_FAST_START;
    }
    /* Everything on this controller is let go of properly before its
     * plugs change hands. Whatever happens below, the ordinary controller
     * must then look at every plug afresh: a device is either gone to the
     * other controller, or there to be found again as if just plugged in. */
    if (pad.bound && pad.controller == index) pad_detach();
    if (kbd.bound && kbd.controller == index) kbd_detach();
    if (wifi.open && wifi.controller == index) wifi_close();
#ifndef XO_IN_LOADER
    more_unplugged(index, ~0u);              /* V1.14.0: found again like the rest. */
#endif
    storage_detach();
    for (u32 p = 0; p < hc[index].ports; ++p) {
        hc[index].seen[p] = 0;
        hc[index].device[p].kind = XO_USB_NONE;
    }
#ifndef XO_IN_LOADER
    wfast.kept = 0;
#endif
    code = xo_ehci_start(index, xo_usb_pool + AT_FAST, bus(xo_usb_pool + AT_FAST));
    if (code) {
        report->stage_code = code;
        xo_ehci_stop();
        return XO_FAST_START;
    }
    report->plugs = xo_ehci_ports();
    u32 found = 0, failure_kind = XO_FAST_NO_DEVICE;
    for (u32 port = 0; port < xo_ehci_ports(); ++port) {
        u32 got = 0, in = 0, out = 0, packet = 0;
        if (xo_ehci_port(port) != XO_EHCI_PORT_FAST) continue;
        report->fast_plugs++;
        if (found) {                            /* One key is enough. */
            FAST_OTHER(port);
            continue;
        }
        /* Who it is, as on the ordinary controller: descriptor at address
         * 0 (three tries, as libxenon does), an address, the configuration. */
        xo_delay_ms(50);
        for (u32 attempt = 0; attempt < 3u; ++attempt) {
            code = xo_ehci_control(port, 0, 0x80, 6, 0x0100, 0, data, 18, &got);
            if (!code && got >= 18u) break;
            if (!code) code = XO_EHCI_ERROR;
            xo_delay_ms(100);
        }
        if (!code) {
            xo_delay_ms(50);
            code = xo_ehci_control(port, 0, 0x00, 5, 1, 0, 0, 0, 0);
        }
        if (!code) {
            xo_delay_ms(5);
            code = xo_ehci_control(port, 1, 0x80, 6, 0x0200, 0, data, 9, &got);
            if (!code && got < 9u) code = XO_EHCI_ERROR;
        }
        u32 total = 0, configuration = 0;
        if (!code) {
            total = data[2] | ((u32)data[3] << 8);
            configuration = data[5];
            if (total > DATA_BYTES) total = DATA_BYTES;
            code = xo_ehci_control(port, 1, 0x80, 6, 0x0200, 0, data, total, &got);
        }
        if (code) {
            report->stage_code = code;
            failure_kind = XO_FAST_REFUSED;
            xo_ehci_release(port);
            continue;
        }
        if (!find_storage_sized(data, got, &in, &out, &packet, 512)) {
            failure_kind = XO_FAST_NOT_A_KEY;   /* A high-speed device that is not a key: the ordinary controller's. */
            FAST_OTHER(port);                   /* V1.41.0: but the Wi-Fi module's. */
            continue;
        }
        code = xo_ehci_control(port, 1, 0x00, 9, configuration, 0, 0, 0, 0);
        if (code) {
            report->stage_code = code;
            failure_kind = XO_FAST_REFUSED;
            xo_ehci_release(port);
            continue;
        }
        found = 1;
        disk.controller = index;
        disk.fast_port = port;
        disk.fast_packet = packet;
        disk.to.address = 1;
        disk.to.low_speed = 0;
        disk.to.packet_bytes = 64;
        disk.endpoint[0] = out;
        disk.endpoint[1] = in;
        disk.toggle[0] = disk.toggle[1] = 0;
        report->packet = packet;
    }
    if (!found) {
        fast_drop();
        return failure_kind;
    }
    disk.fast = disk.bound = 1;
    disk.ready = 0;
    code = storage_start();
    if (code) {
        report->stage_code = code;
        fast_drop();
        return XO_FAST_REFUSED;
    }
    return XO_FAST_OK;
}

#ifndef XO_IN_LOADER
/* V1.17.0: four times a second or so while the key is fast, the other plugs
 * of its controller (xo_ehci_watch); the journal says how each was found
 * the first time, then each plug given back. */
static u32 fast_turns, fast_told;

static void fast_watch(void) {
    u32 states[XO_USB_MAX_PORTS];
    /* V1.41.0: or the Wi-Fi module's, once the key is gone (its own plug in service is never given). */
    u32 keep = (disk.bound && disk.fast) ? disk.fast_port : wfast.kept ? wfast.port : ~0u;
    if (keep == ~0u) {
        fast_told = 0;
        return;
    }
    if (++fast_turns % 5u) return;             /* xo_usb_poll comes 20 times a second. */
    u32 given = xo_ehci_watch(keep, states);
    if (!fast_told) {
        fast_told = 1;
        xo_console_puts("USB RAPIDE : PRISES");
        for (u32 p = 0; p < xo_ehci_ports() && p < XO_USB_MAX_PORTS; ++p) {
            xo_console_putc(' ');
            xo_console_hex(states[p]);
        }
        xo_console_putc('\n');
    }
    for (u32 p = 0; given; ++p, given >>= 1) {
        if (!(given & 1u)) continue;
        xo_console_puts("USB RAPIDE : PRISE ");
        xo_console_dec(p + 1u);
        xo_console_puts(" RENDUE AU CONTROLEUR ORDINAIRE\n");
    }
}
#endif

#ifndef XO_IN_LOADER
/* V1.45.0 (lot 2): a plug the controller switched off with its device still there (an error on the line: the
 * device is dead until it is plugged again) was never seen, and nothing told it. Told once each time, in 64
 * columns at most (the text screen's width). V1.46.0: and put right (fast_recover, port_redo). Registers read only (the ordinary controllers' change bits were already written back
 * every turn, as before). */
static u32 fast_cut_told[2];

static void fast_cut_watch(u32 which, u32 used, u32 port, const char *what) {
    u32 cut = used && xo_ehci_cut(port);
    if (cut && !fast_cut_told[which]) {
        xo_console_color(XO_AMBER);
        xo_console_puts("USB RAPIDE : PRISE ");
        xo_console_dec(port);
        xo_console_puts(" COUPEE, ");
        xo_console_puts(what);
        xo_console_puts(" TOUJOURS BRANCHE\n");
        xo_console_color(XO_WHITE);
    }
    fast_cut_told[which] = cut;
}
#endif

#ifndef XO_IN_LOADER
/* ---- V1.46.0 (lot 4): what was only told is now put right, with what a plug-in already does ---- */
enum { AGAIN_TRIES = 2, AGAIN_POLLS = 10, CUTS_MOST = 3, KEY_REVIVALS = 3 };
static struct {
    u8 tries, wait, cuts;                       /* Identifications tried again; polls until the next; cuts put right. */
} again[2][XO_USB_MAX_PORTS];

static void say(const char *text) {
    xo_console_color(XO_AMBER);
    xo_console_puts(text);
    xo_console_color(XO_WHITE);
}

static void say_plug(u32 i, u32 p, const char *what, u32 count, u32 most) {
    xo_console_color(XO_AMBER);
    xo_console_puts("USB : PRISE ");
    xo_console_dec(p);
    xo_console_puts(" DU CONTROLEUR ");
    xo_console_dec(i);
    xo_console_puts(what);
    if (most) {
        xo_console_putc(' ');
        xo_console_dec(count);
        xo_console_puts(" SUR ");
        xo_console_dec(most);
    }
    xo_console_putc('\n');
    xo_console_color(XO_WHITE);
}

/* The fast controller stopped (a host system error: seen on the console with V1.42.0), or one of its plugs
 * switched off, or a fast key that answers no more: the key and the module go back to the ordinary controller,
 * which finds them again at its next look as if they had just been plugged in. Until now a stopped controller
 * kept the module "at high speed" for ever: its plug still said "connected". */
static void fast_recover(void) {
    u32 key = disk.bound && disk.fast;
    if (!key && !wfast.kept) return;
    if (xo_ehci_stopped()) {
        say("USB RAPIDE : CONTROLEUR ARRETE, RETOUR A LA VITESSE ORDINAIRE\n");
        if (wifi.fast) wifi_close();
        wfast.kept = 0;
        key_sick = key_strikes = 0;
        if (key) fast_drop();
        else xo_ehci_stop();
        return;
    }
    if (key && (key_sick || xo_ehci_cut(disk.fast_port))) {
        key_sick = key_strikes = 0;
        say("CLE USB : NE REPOND PLUS, RENDUE AU CONTROLEUR ORDINAIRE\n");
        fast_drop();
    }
    if (wfast.kept && xo_ehci_cut(wfast.port)) {
        say("MODULE WIFI : PRISE COUPEE, RENDU AU CONTROLEUR ORDINAIRE\n");
        if (wifi.fast) wifi_close();
        wfast.kept = 0;
        if (disk.bound && disk.fast) xo_ehci_release(wfast.port);
        else xo_ehci_stop();
    }
}

/* A device still on its plug of an ordinary controller that must be found again as if it had just been plugged
 * in: its plug was switched off by the controller; its identification failed and its next try is due; it is
 * the key and it answers no more. Each a few times at most since the plug was last empty. */
static u32 port_redo(u32 i, u32 p, u32 status) {
    if ((status & PORT_ENABLE_CHANGE) && (status & PORT_CONNECTED) && !(status & PORT_ENABLED)
        && !(status & PORT_CONNECT_CHANGE)) {
        if (again[i][p].cuts >= CUTS_MOST) {
            say_plug(i, p, ", ABANDON : A REBRANCHER", 0, 0);
            return 0;
        }
        say_plug(i, p, ", REMISE EN ROUTE", ++again[i][p].cuts, CUTS_MOST);
        return 1;
    }
    if (again[i][p].wait && !--again[i][p].wait) {
        say_plug(i, p, ", NOUVEL ESSAI", again[i][p].tries, AGAIN_TRIES);
        return 1;
    }
    if (key_sick && disk.bound && !disk.fast && disk.controller == i && disk.port == p) {
        key_sick = key_strikes = 0;
        if (key_revived >= KEY_REVIVALS) {
            say("CLE USB : NE REPOND PLUS, A REBRANCHER\n");
            return 0;
        }
        ++key_revived;
        xo_console_color(XO_AMBER);
        xo_console_puts("CLE USB : NE REPOND PLUS, REMISE EN ROUTE ");
        xo_console_dec(key_revived);
        xo_console_puts(" SUR 3\n");
        xo_console_color(XO_WHITE);
        return 1;
    }
    return 0;
}

static void again_reset(u32 i) {
    for (u32 p = 0; p < XO_USB_MAX_PORTS; ++p) again[i][p].tries = again[i][p].wait = again[i][p].cuts = 0;
    key_sick = key_strikes = key_revived = 0;
}

/* After an identification: failed, it is tried again in half a second, twice at most. */
static void enumerated(u32 i, u32 p, u32 failed) {
    key_sick = key_strikes = 0;                 /* Whatever was counted against the key before, or meanwhile. */
    if (!failed) {
        again[i][p].tries = again[i][p].wait = 0;
        return;
    }
    if (again[i][p].tries >= AGAIN_TRIES) {
        say_plug(i, p, ", ABANDON : A REBRANCHER", 0, 0);
        return;
    }
    ++again[i][p].tries;
    again[i][p].wait = AGAIN_POLLS;
}
#endif

void xo_usb_poll(void) {
#ifndef XO_IN_LOADER
    fast_cut_watch(0, disk.bound && disk.fast, disk.fast_port, "CLE");
    fast_cut_watch(1, wfast.kept, wfast.port, "MODULE WIFI");
    fast_recover();                             /* V1.46.0. */
    if (key_sick && !disk.bound) key_sick = key_strikes = 0;
#endif
    if (disk.bound && disk.fast && !xo_ehci_connected(disk.fast_port)) {
        fast_drop();
        xo_console_color(XO_AMBER);
        xo_console_puts("CLE USB DEBRANCHEE\n");
        xo_console_color(XO_WHITE);
#ifndef XO_IN_LOADER
        key_revived = 0;                        /* V1.46.0: taken out by hand: counted afresh. */
#endif
    }
#ifndef XO_IN_LOADER
    if (wfast.kept && !xo_ehci_connected(wfast.port)) {     /* V1.41.0: the module left the fast controller. */
        if (wifi.fast) wifi_close();
        wfast.kept = 0;
        if (!(disk.bound && disk.fast)) xo_ehci_stop();
    }
#endif
    for (u32 i = 0; i < 2; ++i) {
        if (!hc[i].running) continue;
        if (hc[i].pci_countdown && !--hc[i].pci_countdown) pci_check(i);
        for (u32 p = 0; p < hc[i].ports; ++p) {
            u32 address = ohci_base[i] + OHCI_RHPORT + p * 4u;
            u32 status = xo_mmio_read32le(address);
            /* Change bits are cleared by writing them back; other bits zero. */
            if (status & PORT_CHANGES) xo_mmio_write32le(address, status & PORT_CHANGES);
#ifndef XO_IN_LOADER
            if ((status & PORT_ENABLE_CHANGE) && (status & PORT_CONNECTED) && !(status & PORT_ENABLED)
                && !(status & PORT_CONNECT_CHANGE) && hc[i].seen[p]) {      /* V1.45.0: see fast_cut_watch. */
                xo_console_color(XO_AMBER);
                xo_console_puts("USB : PRISE ");
                xo_console_dec(p);
                xo_console_puts(" DU CONTROLEUR ");
                xo_console_dec(i);
                xo_console_puts(" COUPEE, APPAREIL TOUJOURS BRANCHE\n");
                xo_console_color(XO_WHITE);
            }
#endif
            u32 state = status & (PORT_CONNECTED | PORT_LOW_SPEED);
            if (!(state & PORT_CONNECTED)) state = 0;
            /* A quick unplug and replug between two polls still counts. */
            u32 replaced = state && hc[i].seen[p] && (status & PORT_CONNECT_CHANGE);
#ifndef XO_IN_LOADER
            if (!state) {                       /* V1.46.0: an empty plug: everything counted afresh. */
                if (hc[i].seen[p] && disk.bound && !disk.fast && disk.controller == i && disk.port == p) key_revived = 0;
                again[i][p].tries = again[i][p].wait = again[i][p].cuts = 0;
            } else if (state == hc[i].seen[p] && !replaced && port_redo(i, p, status)) {
                replaced = 1;                   /* Found again as if it had just been plugged in. */
            }
#endif
            if (state == hc[i].seen[p] && !replaced) continue;
            if (hc[i].seen[p] && disk.bound && !disk.fast && disk.controller == i && disk.port == p) {
                storage_detach();
                xo_console_color(XO_AMBER);
                xo_console_puts("CLE USB DEBRANCHEE\n");
            }
            if (hc[i].seen[p] && wifi.open && wifi.controller == i && wifi.port == p) wifi_close();
            if (hc[i].seen[p] && kbd.bound && kbd.controller == i && kbd.port == p) {
                kbd_detach();
                xo_console_color(XO_AMBER);
                xo_console_puts("CLAVIER DEBRANCHE\n");
            }
            if (hc[i].seen[p] && pad.bound && pad.controller == i && pad.port == p) {
                pad_detach();
                xo_console_color(XO_AMBER);
                xo_console_puts("MANETTE DEBRANCHEE\n");
            }
#ifndef XO_IN_LOADER
            if (hc[i].seen[p]) more_unplugged(i, p);         /* V1.14.0: the other pads, the mouse, the hub. */
#endif
            hc[i].seen[p] = state;
            hc[i].device[p].kind = XO_USB_NONE;      /* Until it is identified again. */
#ifndef XO_IN_LOADER
            hc[i].address[p] = 0;                    /* V1.46.0: its address is free again (address_take). */
#endif
            xo_console_color(state ? XO_GREEN : XO_AMBER);
            label("USB", i, " PORT ");
            xo_console_dec(p + 1u);
            xo_console_puts(!state ? " : DEBRANCHE\n"
                            : (state & PORT_LOW_SPEED) ? " : APPAREIL BASSE VITESSE\n"
                            : " : APPAREIL PLEINE VITESSE\n");
            xo_console_color(XO_WHITE);
            if (state) {
                xo_delay_ms(100);            /* Let the plug settle. */
#ifndef XO_IN_LOADER
                u32 failed_before = failures;
#endif
                enumerate(i, p, state & PORT_LOW_SPEED);
#ifndef XO_IN_LOADER
                enumerated(i, p, failures != failed_before);         /* V1.46.0: tried again when it failed. */
#endif
            }
        }
    }
#ifndef XO_IN_LOADER
    hub_service();                          /* V1.14.0: what the hub said changed. */
    fast_watch();                           /* V1.17.0: a device plugged in later beside the fast key. */
#endif
}

u32 xo_usb_poll_pad(void) {
    if (!pad.bound) return XO_PAD_IGNORED;
#ifndef XO_IN_LOADER
    if (pad.rumble_due) pad_rumble_try();    /* V1.85.0: what could not be sent before, each turn. */
#endif
    u8 *memory = block(pad.controller);
    u8 *ed = memory + AT_PAD_ED;
    xo_dma_sync(ed, LINE);
    u32 head = get32(ed + 8), tail = get32(ed + 4);
    if (!(head & 1u) && (head & ~15u) != tail) return XO_PAD_IGNORED;   /* Waiting. */
    u32 used = pad.tail ^ 1u;
    u8 *td = memory + AT_PAD_TD + used * 16u;
    u8 *buffer = memory + AT_PAD_BUFFER + used * 64u;
    u32 result = XO_PAD_IGNORED;
    if (head & 1u) {
        /* Halted after an error: the controller ignores the ED until the
         * halt bit is cleared; the data toggle bit is kept. */
        if (pad.errors++ < 3u) {
            xo_console_color(XO_AMBER);
            xo_console_puts("MANETTE : ERREUR DE TRANSFERT ");
            xo_console_dec(get32(td) >> 28);
            xo_console_putc('\n');
            xo_console_color(XO_WHITE);
        }
        put32(ed + 8, tail | (head & 2u));
    } else {
        u32 current = get32(td + 4);
        u32 bytes = current ? current - bus(buffer) : pad.packet_bytes;
        if (bytes > 64u) bytes = 0;
        xo_dma_sync(buffer, 64);
        pad.packets++;
        result = xo_pad_decode(buffer, bytes, pad.wireless, &pad.state);
    }
    pad_arm();
    return result;
}

const struct xo_pad_state *xo_usb_pad(void) {
    return pad.bound ? &pad.state : 0;
}

#ifndef XO_IN_LOADER
/* V1.9.0 (the user's decision of 5 December 2026, "on termine le CPU en 1
 * fois"): the controller's interrupts, as the OHCI standard (1.0a, 7.1.4
 * to 7.1.6) and Linux's ohci-hcd ask for them: the master switch, a done
 * queue written back, an unrecoverable error. Not the root hub's change:
 * XenonOS looks at its plugs itself, and Linux's ohci-hcd notes that with
 * some controllers that request stays raised until the plugs' own bits are
 * cleared. Off: everything disabled, what XenonOS (and libxenon) write at
 * start. The driver still looks at its transfers every turn. */
#define OHCI_IRQS 0x80000012u
void xo_usb_irq(u32 index, u32 on) {
    if (index > 1u || !hc[index].running) return;
    u32 base = ohci_base[index];
    if (on) {
        xo_mmio_write32le(base + OHCI_INTSTATUS, 0x7fu);
        xo_mmio_write32le(base + OHCI_INTENABLE, OHCI_IRQS);
    } else {
        xo_mmio_write32le(base + OHCI_INTDISABLE, 0xffffffffu);
    }
}

/* What it asked for, cleared (each bit by writing it). */
u32 xo_usb_irq_ack(u32 index) {
    if (index > 1u || !hc[index].running) return 0;
    u32 base = ohci_base[index], status = xo_mmio_read32le(base + OHCI_INTSTATUS) & 0x7fu;
    if (status) xo_mmio_write32le(base + OHCI_INTSTATUS, status);
    return status;
}

u32 xo_usb_running(u32 index) { return index <= 1u && hc[index].running; }
#endif
