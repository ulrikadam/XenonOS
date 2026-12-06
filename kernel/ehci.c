#include "ehci.h"
#include "usb.h"

/* See include/ehci.h. Registers and structures are little-endian; the
 * structures the controller reads and writes each have a cache line of
 * their own in the page it is given.
 */
enum { CAPBASE = 0x00, HCSPARAMS = 0x04 };
enum { USBCMD = 0x00, USBSTS = 0x04, USBINTR = 0x08, ASYNCLISTADDR = 0x18, CONFIGFLAG = 0x40, PORTSC = 0x44 };
#define CMD_RUN 0x01u
#define CMD_RESET 0x02u
#define CMD_ASYNC 0x20u
#define STS_DONE 0x01u
#define STS_ERROR 0x02u
#define STS_PORT 0x04u
#define STS_FATAL 0x10u
#define STS_ADVANCE 0x20u
#define STS_HALTED 0x1000u
#define PORT_CONNECT 0x0001u
#define PORT_ENABLED 0x0004u
#define PORT_CHANGES 0x002au            /* Connect, enable and over-current changes: cleared by writing 1. */
#define PORT_RESET 0x0100u
#define PORT_POWER 0x1000u
#define PORT_OWNER 0x2000u              /* 1: the ordinary controller has the plug. */

#define QH_TYPE 2u                      /* In a link: the next element is a queue head. */
#define LINK_END 1u
#define QH_IS_HEAD 0x8000u
#define QH_TOGGLE_FROM_TD 0x4000u
#define QH_HIGH_SPEED 0x2000u
#define TD_ACTIVE 0x80u
#define TD_HALTED 0x40u
#define TD_BUFFER_ERROR 0x20u
#define TD_BABBLE 0x10u
#define TD_BAD_ANSWER 0x08u
#define TD_OUT 0x000u
#define TD_IN 0x100u
#define TD_SETUP 0x200u
#define TD_NOTIFY 0x8000u
#define TD_TOGGLE 0x80000000u

/* Layout of the page, 128 bytes a structure. */
enum { AT_HEAD = 0, AT_WORK = 128, AT_TD = 256, AT_SETUP = 640, AT_DATA = 768, LINE = 128, TDS = 3, DATA_BYTES = 256,
       AREA_BYTES = 1024 };

#ifndef XO_IN_LOADER
static u32 irq_wanted;                      /* V1.9.0: its interrupts allowed whenever it runs. */
#define EHCI_IRQS 0x33u                     /* The EHCI standard's, as Linux's ehci-hcd: async advance, fatal,
                                             * error, transfer done; not the plugs' change (looked at by the
                                             * driver itself). */
#endif
static struct {
    u32 on, op, ports;
    u8 *memory;
    u32 bus;
    struct xo_ehci_report last;
} e;

static u32 get32(const u8 *p) { return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static u32 reg(u32 offset) { return xo_mmio_read32le(e.op + offset); }
static void set(u32 offset, u32 value) { xo_mmio_write32le(e.op + offset, value); }

/* Waits until (register & mask) == wanted: at once most of the time, then
 * a millisecond at a time. Returns 1 when it came. */
static u32 wait_for(u32 offset, u32 mask, u32 wanted, u32 limit_ms) {
    for (u32 i = 0; i < 64u; ++i)
        if ((reg(offset) & mask) == wanted) return 1;
    for (u32 ms = 0;; ++ms) {
        if ((reg(offset) & mask) == wanted) return 1;
        if (ms >= limit_ms) return 0;
        xo_delay_ms(1);
    }
}

u32 xo_ehci_on(void) { return e.on; }
u32 xo_ehci_ports(void) { return e.on ? e.ports : 0; }

void xo_ehci_last(struct xo_ehci_report *report) {
    if (!report) return;
    report->command = e.last.command;
    report->status = e.last.status;
    report->port = e.last.port;
    report->token = e.last.token;
    report->ports = e.ports;
}

u32 xo_ehci_check(u32 index) {
    if (index > 1u) return XO_EHCI_BAD_ARGUMENT;
    u32 base = index ? XO_EHCI1 : XO_EHCI0;
    u32 caps = xo_mmio_read32le(base + CAPBASE), length = caps & 0xffu;
    if ((caps >> 16) != 0x0100u || length < 0x10u || length > 0x40u || (length & 3u)) return XO_EHCI_ABSENT;
    u32 command = xo_mmio_read32le(base + length + USBCMD), status = xo_mmio_read32le(base + length + USBSTS);
    e.last.command = command;
    e.last.status = status;
    /* The kernel left it stopped and reset at start: anything else is not
     * the state this code was written for. */
    if (status == 0xffffffffu || !(status & STS_HALTED) || (command & CMD_RUN)) return XO_EHCI_NOT_HALTED;
    return XO_EHCI_OK;
}

u32 xo_ehci_start(u32 index, u8 *memory, u32 bus) {
    if (index > 1u || !memory || (bus & 0xfffu)) return XO_EHCI_BAD_ARGUMENT;
    e.on = 0;
    u32 code = xo_ehci_check(index);
    if (code) return code;
    u32 base = index ? XO_EHCI1 : XO_EHCI0;
    e.op = base + (xo_mmio_read32le(base + CAPBASE) & 0xffu);
    e.ports = xo_mmio_read32le(base + HCSPARAMS) & 0xfu;
    if (e.ports > XO_USB_MAX_PORTS) e.ports = XO_USB_MAX_PORTS;
    e.memory = memory;
    e.bus = bus;
    for (u32 i = 0; i < AREA_BYTES; ++i) memory[i] = 0;
    /* The head of the list: it points to itself, takes part in no
     * transfer, and is never unlinked. */
    u8 *head = memory + AT_HEAD;
    put32(head, (bus + AT_HEAD) | QH_TYPE);
    put32(head + 4, QH_IS_HEAD);
    put32(head + 16, LINK_END);
    put32(head + 20, LINK_END);
    put32(head + 24, TD_HALTED);
    xo_dma_sync(memory, AREA_BYTES);
    /* The order libxenon uses: no interrupt, run, take the plugs, give the
     * list, serve the list. */
    set(USBINTR, 0);
    set(USBCMD, reg(USBCMD) | CMD_RUN);
    set(CONFIGFLAG, 1);
    set(ASYNCLISTADDR, bus + AT_HEAD);
    set(USBCMD, reg(USBCMD) | CMD_ASYNC);
    if (!wait_for(USBSTS, STS_HALTED, 0, 20)) {
        e.last.command = reg(USBCMD);
        e.last.status = reg(USBSTS);
        return XO_EHCI_NO_START;
    }
    xo_delay_ms(100);                           /* The plugs settle. */
    e.on = 1;
#ifndef XO_IN_LOADER
    if (irq_wanted) set(USBINTR, EHCI_IRQS);    /* V1.9.0. */
#endif
    return XO_EHCI_OK;
}

#ifndef XO_IN_LOADER
/* V1.9.0 (the user's decision): allowed or not, now if it runs and at each
 * start; what it asked for, cleared (each bit by writing it). */
void xo_ehci_irq(u32 on) {
    irq_wanted = on != 0;
    if (e.on) set(USBINTR, on ? EHCI_IRQS : 0);
}

u32 xo_ehci_irq_ack(void) {
    if (!e.on) return 0;
    u32 status = reg(USBSTS) & 0x3fu;
    if (status) set(USBSTS, status);
    return status;
}
#endif

void xo_ehci_stop(void) {
    if (!e.op) return;
    e.on = 0;
    set(USBINTR, 0);
    set(USBCMD, 0);
    wait_for(USBSTS, STS_HALTED, STS_HALTED, 50);
    set(USBCMD, CMD_RESET);                     /* The configure flag falls: every plug goes back. */
    wait_for(USBCMD, CMD_RESET, 0, 250);
    e.last.command = reg(USBCMD);
    e.last.status = reg(USBSTS);
}

void xo_ehci_release(u32 port) {
    if (!e.on || port >= e.ports) return;
    u32 at = PORTSC + port * 4u;
    /* "Change owner, port disabled", as libxenon's ehci_adquire_port writes
     * it: a plug still in service does not change hands. Seen on the console
     * with M43B: the internal Wi-Fi module, a high-speed device, was asked
     * back with its plug in service and never reached the ordinary
     * controller. One write may only take the plug out of service: it is
     * asked again until the owner bit reads back. */
    for (u32 attempt = 0; attempt < 4u; ++attempt) {
        u32 status = reg(at);
        if (status == 0xffffffffu || (status & PORT_OWNER)) return;
        set(at, (status | PORT_OWNER) & ~(PORT_ENABLED | PORT_CHANGES));
        xo_delay_ms(5);
    }
}

#ifndef XO_IN_LOADER
/* V1.17.0 (the user's "ok pour tout": "pourquoi la souris ne fonctionne
 * qu'après un redémarrage"). While the key is fast this controller has every
 * plug of its side: the switch looked at each once and gave the others
 * back. A device plugged in later on one of them stayed here, unseen: a plug
 * left empty may have no power (it is given it, as libxenon's
 * ehci_adquire_port ends with 0x1001), and a plug of the ordinary
 * controller comes back here when its device is unplugged (EHCI 1.0,
 * 4.2.2). Each device that arrives is given back the switch's way. */
u32 xo_ehci_watch(u32 keep, u32 *states) {
    u32 given = 0;
    if (!e.on) return 0;
    for (u32 port = 0; port < e.ports; ++port) {
        u32 at = PORTSC + port * 4u, status = reg(at);
        if (states) states[port] = status;
        if (port == keep || status == 0xffffffffu) continue;
        if (!(status & PORT_POWER)) {
            set(at, (status | PORT_POWER) & ~(PORT_ENABLED | PORT_CHANGES));
            status = reg(at);
        }
        if ((status & PORT_CONNECT) && !(status & PORT_OWNER) && !(status & PORT_ENABLED)) {
            xo_ehci_release(port);
            given |= 1u << port;
        }
    }
    return given;
}
#endif

u32 xo_ehci_connected(u32 port) {
    if (!e.on || port >= e.ports) return 0;
    u32 status = reg(PORTSC + port * 4u);
    return status != 0xffffffffu && (status & PORT_CONNECT) && !(status & PORT_OWNER);
}

u32 xo_ehci_port(u32 port) {
    if (!e.on || port >= e.ports) return XO_EHCI_PORT_EMPTY;
    u32 at = PORTSC + port * 4u, status = reg(at);
    e.last.port = status;
    if (!(status & PORT_CONNECT) || (status & PORT_OWNER)) {
        xo_ehci_release(port);
        return XO_EHCI_PORT_EMPTY;
    }
    /* The reset that tells the speed: a high-speed device comes out of it
     * with its plug enabled; any other does not. As in libxenon: sixty
     * milliseconds of reset, the bit taken away, fifty of rest, four
     * tries. */
    for (u32 attempt = 0; attempt < 4u; ++attempt) {
        status = reg(at);
        set(at, (status & ~PORT_ENABLED) | PORT_RESET | PORT_POWER);
        xo_delay_ms(60);
        status = reg(at);
        set(at, status & ~(PORT_CHANGES | PORT_RESET));
        xo_delay_ms(50);
        if (!wait_for(at, PORT_RESET, 0, 10)) {
            e.last.port = reg(at);
            xo_ehci_release(port);
            return XO_EHCI_PORT_STUCK;
        }
        status = reg(at);
        e.last.port = status;
        if (status & PORT_ENABLED) return XO_EHCI_PORT_FAST;
        if (!(status & PORT_CONNECT)) break;
    }
    xo_ehci_release(port);
    return XO_EHCI_PORT_SLOW;
}

static u8 *td(u32 number) { return e.memory + AT_TD + number * LINE; }
static u32 td_bus(u32 number) { return e.bus + AT_TD + number * LINE; }

/* One transfer descriptor: `bytes` at `buffer` (a bus address), which may
 * cross pages: the four pages that follow the first are always named. */
static void td_fill(u32 number, u32 token, u32 buffer, u32 bytes, u32 next, u32 short_next) {
    u8 *t = td(number);
    for (u32 i = 0; i < 64u; ++i) t[i] = 0;
    put32(t, next);
    put32(t + 4, short_next);
    put32(t + 8, token | (bytes << 16) | TD_ACTIVE);
    put32(t + 12, buffer);
    for (u32 page = 1; page < 5u; ++page) put32(t + 12 + page * 4u, (buffer & ~0xfffu) + page * 0x1000u);
}

/* Runs the `count` descriptors prepared, on the endpoint given. The queue
 * is linked behind the head, watched until its last descriptor is done or
 * one is halted, then unlinked; the controller is left alone with the
 * head before anything is read back. */
static u32 run(u32 port, u32 address, u32 endpoint, u32 packet, u32 control, u32 *toggle, u32 count, u32 limit_ms) {
    u8 *head = e.memory + AT_HEAD, *qh = e.memory + AT_WORK;
    for (u32 i = 0; i < LINE; ++i) qh[i] = 0;
    put32(qh, (e.bus + AT_HEAD) | QH_TYPE);
    put32(qh + 4, address | (endpoint << 8) | QH_HIGH_SPEED | (control ? QH_TOGGLE_FROM_TD : 0) | (packet << 16)
                  | (4u << 28));
    put32(qh + 8, 1u << 30);
    put32(qh + 16, td_bus(0));
    put32(qh + 20, LINK_END);
    put32(qh + 24, (toggle && *toggle) ? TD_TOGGLE : 0);
    xo_dma_sync(e.memory + AT_WORK, LINE * (1u + TDS));
    set(USBSTS, STS_DONE | STS_ERROR | STS_PORT | STS_ADVANCE);         /* Old news. */
    put32(head, (e.bus + AT_WORK) | QH_TYPE);
    xo_dma_sync(head, LINE);

    u32 outcome = XO_EHCI_TIMEOUT, token = 0;
    for (u32 spins = 0, ms = 0;;) {
        u32 status = reg(USBSTS), plug = reg(PORTSC + port * 4u);
        e.last.status = status;
        e.last.port = plug;
        if (status == 0xffffffffu || (status & STS_FATAL) || !(plug & PORT_CONNECT) || (plug & PORT_OWNER)) {
            outcome = XO_EHCI_GONE;
            break;
        }
        xo_dma_sync(e.memory + AT_TD, LINE * TDS);
        u32 halted = 0;
        for (u32 i = 0; i < count; ++i) {
            token = get32(td(i) + 8);
            if (token & TD_HALTED) halted = 1;
            if (halted || (token & TD_ACTIVE)) break;
        }
        if (halted) {
            outcome = (token & (TD_BUFFER_ERROR | TD_BABBLE | TD_BAD_ANSWER)) ? XO_EHCI_ERROR | (token & 0x7cu)
                                                                             : XO_EHCI_STALL;
            break;
        }
        if (!(token & TD_ACTIVE)) {                     /* The last one of the chain is done. */
            outcome = XO_EHCI_OK;
            break;
        }
        /* A transfer takes a fraction of a millisecond: look again at
         * once many times before counting milliseconds. */
        if (spins < 20000u) {
            spins++;
            continue;
        }
        if (ms >= limit_ms) break;
        xo_delay_ms(1);
        ms++;
    }
    e.last.token = token;
    /* Unlink, and wait until the controller has left the queue. */
    put32(head, (e.bus + AT_HEAD) | QH_TYPE);
    xo_dma_sync(head, LINE);
    if (outcome != XO_EHCI_GONE) {
        u32 left = 0;
        for (u32 i = 0; i < 20000u && !left; ++i) left = reg(ASYNCLISTADDR) == e.bus + AT_HEAD;
        for (u32 ms = 0; ms < 20u && !left; ++ms) {
            xo_delay_ms(1);
            left = reg(ASYNCLISTADDR) == e.bus + AT_HEAD;
        }
    }
    set(USBSTS, reg(USBSTS) & (STS_DONE | STS_ERROR | STS_PORT | STS_ADVANCE));
    xo_dma_sync(e.memory + AT_WORK, LINE * (1u + TDS));
    if (toggle && outcome == XO_EHCI_OK) *toggle = get32(qh + 24) >> 31;
    return outcome;
}

u32 xo_ehci_control(u32 port, u32 address, u32 type, u32 request, u32 value, u32 index, u8 *data, u32 length,
                    u32 *got) {
    if (got) *got = 0;
    if (!e.on || port >= e.ports || address > 127u || length > DATA_BYTES || (length && !data))
        return XO_EHCI_BAD_ARGUMENT;
    u8 *setup = e.memory + AT_SETUP, *buffer = e.memory + AT_DATA;
    u32 in = (type & 0x80u) != 0, count = 0;
    setup[0] = (u8)type;
    setup[1] = (u8)request;
    setup[2] = (u8)value;
    setup[3] = (u8)(value >> 8);
    setup[4] = (u8)index;
    setup[5] = (u8)(index >> 8);
    setup[6] = (u8)length;
    setup[7] = (u8)(length >> 8);
    for (u32 i = 0; i < DATA_BYTES; ++i) buffer[i] = (!in && i < length) ? data[i] : 0;
    xo_dma_sync(setup, LINE);
    xo_dma_sync(buffer, DATA_BYTES);
    /* Request, data if any, then the acknowledgement in the other
     * direction. A short answer goes straight to the acknowledgement. */
    u32 status = length ? 2u : 1u;
    td_fill(count++, TD_SETUP, e.bus + AT_SETUP, 8, td_bus(1), LINK_END);
    if (length) td_fill(count++, (in ? TD_IN : TD_OUT) | TD_TOGGLE, e.bus + AT_DATA, length, td_bus(status), td_bus(status));
    td_fill(count++, ((in && length) ? TD_OUT : TD_IN) | TD_TOGGLE | TD_NOTIFY, 0, 0, LINK_END, LINK_END);
    u32 code = run(port, address, 0, 64, 1, 0, count, 2000);
    if (code) return code;
    if (in && length) {
        xo_dma_sync(buffer, DATA_BYTES);
        u32 left = (get32(td(1) + 8) >> 16) & 0x7fffu, done = left <= length ? length - left : 0;
        for (u32 i = 0; i < done; ++i) data[i] = buffer[i];
        if (got) *got = done;
    } else if (got) {
        *got = length;
    }
    for (u32 i = 0; i < DATA_BYTES; ++i) buffer[i] = 0;
    return XO_EHCI_OK;
}

u32 xo_ehci_bulk(u32 port, u32 address, u32 endpoint, u32 in, u32 packet, u8 *buffer, u32 bus, u32 length,
                 u32 *actual, u32 limit_ms, u32 *toggle) {
    if (actual) *actual = 0;
    if (!e.on || port >= e.ports || !address || address > 127u || !endpoint || endpoint > 15u || !packet
        || packet > 1024u || !buffer || !length || length > 16384u || !toggle) return XO_EHCI_BAD_ARGUMENT;
    xo_dma_sync(buffer, length);
    td_fill(0, (in ? TD_IN : TD_OUT) | TD_NOTIFY, bus, length, LINK_END, LINK_END);
    u32 code = run(port, address, endpoint, packet, 0, toggle, 1, limit_ms);
    if (code) return code;
    u32 left = (get32(td(0) + 8) >> 16) & 0x7fffu;
    if (left > length) return XO_EHCI_ERROR;
    xo_dma_sync(buffer, length);
    if (actual) *actual = length - left;
    return XO_EHCI_OK;
}
