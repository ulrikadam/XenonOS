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
/* V1.41.0 to V1.41.2: the queue that stays: its head, then its descriptors, a line each. */
enum { AT_STAY = AREA_BYTES, STAY_MOST = XO_EHCI_STAY_MOST, STAY_IDLE_POLLS = 3 };
_Static_assert(AT_STAY + LINE * (1 + STAY_MOST) <= XO_EHCI_FREE_AT && XO_EHCI_FREE_AT < 4096, "the page's parts");
static struct {
    u32 on, port, address, endpoint, packet, bytes, slots;
    u32 next, last;                         /* The first read the controller fills; the inactive one. */
    u32 idle, restarts;                     /* V1.41.2: polls that found it stopped; times started again. */
    u32 full;                               /* V1.43.0: times every armed read was found done at once. */
    u8 *buffer[STAY_MOST];
    u32 bus[STAY_MOST];
} stay;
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

/* What follows the list's head: V1.41.0, the queue that stays, if one does. */
#ifdef XO_IN_LOADER
#define AFTER_HEAD() ((e.bus + AT_HEAD) | QH_TYPE)
#else
static u32 after_head(void) { return (stay.on ? e.bus + AT_STAY : e.bus + AT_HEAD) | QH_TYPE; }
#define AFTER_HEAD() after_head()
#endif

static u32 reg(u32 offset) { return xo_mmio_read32le(e.op + offset); }
static void set(u32 offset, u32 value) { xo_mmio_write32le(e.op + offset, value); }

/* V1.42.1 (the kernel's build only; the small loader keeps its one working queue, byte for byte).
 *
 * Two working queues, each with its three descriptors, used in turn. With one, the queue just taken out of the
 * list was written again in place for the next transfer, microseconds later, and nothing but a look at the
 * list register said the controller had left it: EHCI 1.0 (4.8.2) gives no such promise (its own way is a
 * doorbell this driver does not ring). A controller that had read the head's old link passes once more through
 * the queue taken out; if that queue is being rewritten at that moment it takes the old endpoint with the new
 * descriptor, or the reverse: one transfer to the wrong endpoint, or to the wrong device since the Wi-Fi module
 * shares this controller with the key (V1.41.0). Now the queue taken out is left as it was during the whole of
 * the next transfer, which runs on the other one; it is written again only for the transfer after that. By
 * then the controller has served the other queue, which it reaches only from the head's new link (or, if that
 * transfer ended without a single exchange, two milliseconds have passed: run): it is out for good. */
#ifdef XO_IN_LOADER
#define WORK_AT() AT_WORK
#define TD_AT() AT_TD
#define PATIENCE(limit_ms) 20000u
#define put32_whole put32
#else
enum { AT_WORK2 = 2048, AT_TD2 = AT_WORK2 + LINE };
_Static_assert(AT_STAY + LINE * (1 + STAY_MOST) <= AT_WORK2 && AT_TD2 + LINE * TDS <= XO_EHCI_FREE_AT,
               "the second working queue");
static u32 work_turn;                       /* Which of the two the transfer being prepared uses. */
#define WORK_SET() (work_turn)
#define WORK_AT() (WORK_SET() ? (u32)AT_WORK2 : (u32)AT_WORK)
#define TD_AT() (WORK_SET() ? (u32)AT_TD2 : (u32)AT_TD)
/* A read that may wait a millisecond at most (the module's events, looked for once a second): 300 looks, then
 * the millisecond. 20 000 looks came first for every transfer: tens of milliseconds, each second, during which
 * nothing else was served (the review of 10 December 2026). */
#define PATIENCE(limit_ms) ((limit_ms) <= 1u ? 300u : 20000u)
/* A word of a structure the controller may be reading (the head's link, an armed read's token): one store, so
 * that the memory never holds half of the old value and half of the new one. Four bytes written one after the
 * other left, for an instant, a link to a descriptor in place of a link to a queue. */
typedef u32 __attribute__((may_alias)) word_in_place;
static void put32_whole(u8 *p, u32 value) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    value = __builtin_bswap32(value);
#endif
    *(volatile word_in_place *)(void *)p = value;
}
/* The fatal error of the controller, kept when its interrupt's service acknowledges it (xo_ehci_irq_ack):
 * without it the bit was gone before the driver looked, and a stopped controller was waited on for ever. */
static u32 fatal_seen;
static u32 config_base;                     /* Its PCI configuration block: read only, for its state. */
static u32 flawed;                          /* V1.45.0: transfers that met a transmission error (xo_ehci_flawed). */
/* V1.43.0: called while a transfer waits (run), again and again: the caller takes what the queue that stays
 * has read meanwhile (kernel/usb.c: the module's frames). `in_run`: a transfer is linked; the queue that stays
 * is not taken out and put back then (xo_ehci_stay_poll), the head's link being the transfer's. */
static void (*waiting_hook)(void);
static u32 in_run;
static u32 stopped(u32 status) { return fatal_seen || (status != 0xffffffffu && (status & STS_HALTED)); }
#endif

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
#ifndef XO_IN_LOADER
    stay.on = 0;
#endif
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
    for (u32 i = 0; i < LINE * (1u + TDS); ++i) memory[AT_WORK2 + i] = 0;     /* V1.42.1. */
    xo_dma_sync(memory + AT_WORK2, LINE * (1u + TDS));
    work_turn = fatal_seen = 0;
    config_base = index ? 0xd0129000u : 0xd0121000u;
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
    if (status & STS_FATAL) fatal_seen = 1;     /* V1.42.1: kept for the driver. */
    if (status) set(USBSTS, status);
    return status;
}
#endif

void xo_ehci_stop(void) {
    if (!e.op) return;
    e.on = 0;
#ifndef XO_IN_LOADER
    stay.on = 0;
#endif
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

static u8 *td(u32 number) { return e.memory + TD_AT() + number * LINE; }
static u32 td_bus(u32 number) { return e.bus + TD_AT() + number * LINE; }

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
    u8 *head = e.memory + AT_HEAD, *qh = e.memory + WORK_AT();
    for (u32 i = 0; i < LINE; ++i) qh[i] = 0;
    put32(qh, AFTER_HEAD());
    put32(qh + 4, address | (endpoint << 8) | QH_HIGH_SPEED | (control ? QH_TOGGLE_FROM_TD : 0) | (packet << 16)
                  | (4u << 28));
    put32(qh + 8, 1u << 30);
    put32(qh + 16, td_bus(0));
    put32(qh + 20, LINK_END);
    put32(qh + 24, (toggle && *toggle) ? TD_TOGGLE : 0);
    xo_dma_sync(e.memory + WORK_AT(), LINE * (1u + TDS));
    set(USBSTS, STS_DONE | STS_ERROR | STS_PORT | STS_ADVANCE);         /* Old news. */
    put32_whole(head, (e.bus + WORK_AT()) | QH_TYPE);
    xo_dma_sync(head, LINE);
#ifndef XO_IN_LOADER
    in_run = 1;
#endif

    u32 outcome = XO_EHCI_TIMEOUT, token = 0;
    for (u32 spins = 0, ms = 0;;) {
        u32 status = reg(USBSTS), plug = reg(PORTSC + port * 4u);
        e.last.status = status;
        e.last.port = plug;
        if (status == 0xffffffffu || (status & STS_FATAL) || !(plug & PORT_CONNECT) || (plug & PORT_OWNER)) {
            outcome = XO_EHCI_GONE;
            break;
        }
#ifndef XO_IN_LOADER
        if (stopped(status)) {                          /* V1.42.1: it runs no more: nothing will come. */
            outcome = XO_EHCI_GONE;
            break;
        }
#endif
        xo_dma_sync(e.memory + TD_AT(), LINE * TDS);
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
#ifndef XO_IN_LOADER
        /* V1.43.0: not done yet: what the queue that stays has read is taken meanwhile, every 32 looks, then
         * every millisecond. A device that takes nothing while it waits to be read is read. */
        if (waiting_hook && ((spins & 31u) == 31u || spins >= PATIENCE(limit_ms))) waiting_hook();
#endif
        if (spins < PATIENCE(limit_ms)) {
            spins++;
            continue;
        }
        if (ms >= limit_ms) break;
        xo_delay_ms(1);
        ms++;
    }
    e.last.token = token;
    /* Unlink, and wait until the controller has left the queue. */
    put32_whole(head, AFTER_HEAD());
    xo_dma_sync(head, LINE);
#ifndef XO_IN_LOADER
    in_run = 0;
    /* V1.41.2: given up while the controller may still be at it (no answer in time, refused): two
     * milliseconds, sixteen of its turns of the list, before its structures are read and written again. */
    if (outcome != XO_EHCI_OK && outcome != XO_EHCI_GONE) xo_delay_ms(2);
#endif
    if (outcome != XO_EHCI_GONE) {
        u32 left = 0;
        for (u32 i = 0; i < 20000u && !left; ++i) left = reg(ASYNCLISTADDR) == e.bus + AT_HEAD;
        for (u32 ms = 0; ms < 20u && !left; ++ms) {
            xo_delay_ms(1);
            left = reg(ASYNCLISTADDR) == e.bus + AT_HEAD;
        }
    }
    set(USBSTS, reg(USBSTS) & (STS_DONE | STS_ERROR | STS_PORT | STS_ADVANCE));
    xo_dma_sync(e.memory + WORK_AT(), LINE * (1u + TDS));
#ifndef XO_IN_LOADER
    /* V1.41.0: done after all while it was taken away (the controller is gone from it now), and the toggle
     * the controller left in the queue whatever happened: it is what the device expects next (a transfer
     * cut short has moved it as far as its packets went). */
    if (outcome == XO_EHCI_TIMEOUT && count) {
        u32 done = 1;
        for (u32 i = 0; i < count; ++i)
            if (get32(td(i) + 8) & (TD_ACTIVE | TD_HALTED)) done = 0;
        if (done) outcome = XO_EHCI_OK;
    }
    /* V1.45.0: whatever came of it, did a transaction meet a transmission error? The mark stays in the
     * descriptor's token, and in the queue's own while a descriptor is not done. Counted, nothing more. */
    if (outcome != XO_EHCI_GONE) {
        u32 marks = get32(qh + 24);
        for (u32 i = 0; i < count; ++i) marks |= get32(td(i) + 8);
        if (marks & TD_BAD_ANSWER) ++flawed;
    }
    if (toggle && !control && outcome != XO_EHCI_GONE) *toggle = get32(qh + 24) >> 31;
    else
#endif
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
#ifndef XO_IN_LOADER
    work_turn ^= 1u;                            /* V1.42.1: the other working queue. */
#endif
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
#ifdef XO_IN_LOADER
    if (!e.on || port >= e.ports || !address || address > 127u || !endpoint || endpoint > 15u || !packet
        || packet > 1024u || !buffer || !length || length > 16384u || !toggle) return XO_EHCI_BAD_ARGUMENT;
#else
    /* V1.41.0: an OUT transfer may be empty. */
    if (!e.on || port >= e.ports || !address || address > 127u || !endpoint || endpoint > 15u || !packet
        || packet > 1024u || !buffer || (!length && in) || length > 16384u || !toggle) return XO_EHCI_BAD_ARGUMENT;
    work_turn ^= 1u;                            /* V1.42.1: the other working queue. */
#endif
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

#ifndef XO_IN_LOADER
/* ---- V1.41.0 to V1.41.2: the queue that stays ---- */

static u8 *stay_td(u32 slot) { return e.memory + AT_STAY + LINE + slot * LINE; }
static u32 stay_td_bus(u32 slot) { return e.bus + AT_STAY + LINE + slot * LINE; }

/* An inactive descriptor, the last one: the controller reads it and goes no further. */
static void stay_blank(u32 slot) {
    u8 *t = stay_td(slot);
    for (u32 i = 0; i < LINE; ++i) t[i] = 0;
    put32(t, LINK_END);
    put32(t + 4, LINK_END);
    xo_dma_sync(t, LINE);
}

/* A read into the slot's buffer, then on to `next`. A short packet ends it, and the controller goes on to
 * `next` (its alternate pointer ends nothing: EHCI 1.0, 4.10.2).
 * V1.41.2: in two steps, as Linux's ehci-q.c fills its dummy. The inactive last descriptor is the one the
 * controller waits on, reading it at every turn: its pointers reach memory first, the token still inactive;
 * then the token alone changes. Written in one step, a controller that reads the pointers and the token at two
 * moments could take the old pointers ("the end") with the new, active token: it did that read, then stopped
 * the queue for good. Most likely what stopped the module's data on the console after three minutes of a film
 * (V1.41.0); the module, no longer read, then hung (as in M92). */
static void stay_arm(u32 slot, u32 next) {
    u8 *t = stay_td(slot);
    u32 at = stay.bus[slot];
    xo_dma_sync(stay.buffer[slot], stay.bytes);
    for (u32 i = 0; i < LINE; ++i) t[i] = 0;
    put32(t, stay_td_bus(next));
    put32(t + 4, LINK_END);
    put32(t + 12, at);
    for (u32 page = 1; page < 5u; ++page) put32(t + 12 + page * 4u, (at & ~0xfffu) + page * 0x1000u);
    xo_dma_sync(t, LINE);                       /* Step 1: where it leads and where it reads, inactive. */
    put32_whole(t + 8, TD_IN | (stay.bytes << 16) | TD_ACTIVE);      /* V1.42.1: one store. */
    xo_dma_sync(t, LINE);                       /* Step 2: active. */
}

/* Every read armed afresh, the queue head written (the endpoint at high speed, the data toggle its own:
 * `toggle` is what the device sends next) and linked behind the list's head. The head is written before it is
 * linked, never after. */
static void stay_start(u32 toggle) {
    for (u32 slot = 0; slot + 1u < stay.slots; ++slot) stay_arm(slot, slot + 1u);
    stay_blank(stay.slots - 1u);
    stay.next = 0;
    stay.last = stay.slots - 1u;
    stay.idle = 0;
    u8 *qh = e.memory + AT_STAY;
    for (u32 i = 0; i < LINE; ++i) qh[i] = 0;
    put32(qh, (e.bus + AT_HEAD) | QH_TYPE);
    put32(qh + 4, stay.address | (stay.endpoint << 8) | QH_HIGH_SPEED | (stay.packet << 16) | (4u << 28));
    put32(qh + 8, 1u << 30);
    put32(qh + 16, stay_td_bus(0));
    put32(qh + 20, LINK_END);
    put32(qh + 24, toggle ? TD_TOGGLE : 0);
    xo_dma_sync(qh, LINE);
    stay.on = 1;
    u8 *head = e.memory + AT_HEAD;
    put32_whole(head, AFTER_HEAD());
    xo_dma_sync(head, LINE);
}

/* Taken out of the list. The controller goes round its list every 125 microseconds: two milliseconds later
 * it is out of the queue for sure. */
static void stay_stop(void) {
    stay.on = 0;
    if (!e.on) return;
    u8 *head = e.memory + AT_HEAD;
    put32_whole(head, AFTER_HEAD());
    xo_dma_sync(head, LINE);
    xo_delay_ms(2);
}

u32 xo_ehci_stay_on(void) { return e.on && stay.on; }
u32 xo_ehci_stay_restarts(void) { return stay.restarts; }
u32 xo_ehci_stay_full(void) { return stay.full; }
u32 xo_ehci_flawed(void) { return flawed; }

u32 xo_ehci_stopped(void) {
    if (!e.on) return 0;
    u32 status = reg(USBSTS);
    return status == 0xffffffffu || stopped(status);
}

u32 xo_ehci_cut(u32 port) {
    if (!e.on || port >= e.ports) return 0;
    u32 status = reg(PORTSC + port * 4u);
    return status != 0xffffffffu && (status & PORT_CONNECT) && !(status & PORT_OWNER) && !(status & PORT_ENABLED)
           && !(status & PORT_RESET);
}
void xo_ehci_waiting(void (*hook)(void)) { waiting_hook = hook; }

u32 xo_ehci_take(u32 port, u32 address, u32 endpoint, u32 packet, u8 *buffer, u32 bus, u32 length, u32 *actual,
                 u32 limit_ms, u32 *toggle) {
    u32 code = xo_ehci_bulk(port, address, endpoint, 1, packet, buffer, bus, length, actual, limit_ms, toggle);
    if (code != XO_EHCI_TIMEOUT) return code;
    /* The queue's own count (its descriptor still active), if the controller ever took the descriptor. */
    const u8 *qh = e.memory + WORK_AT();
    u32 left = (get32(qh + 24) >> 16) & 0x7fffu;
    if (get32(qh + 12) != td_bus(0) || left >= length || (length - left) % packet) return code;
    xo_dma_sync(buffer, length);
    if (actual) *actual = length - left;
    return XO_EHCI_OK;
}

u32 xo_ehci_stay_open(u32 port, u32 address, u32 endpoint, u32 packet, u8 *const *buffers, const u32 *buses,
                      u32 slots, u32 bytes) {
    if (!e.on || stay.on || port >= e.ports || !address || address > 127u || !endpoint || endpoint > 15u
        || !packet || packet > 1024u || !buffers || !buses || slots < 2u || slots > STAY_MOST || !bytes
        || bytes > 16384u || bytes % packet)
        return XO_EHCI_BAD_ARGUMENT;
    for (u32 slot = 0; slot < slots; ++slot) {
        if (!buffers[slot]) return XO_EHCI_BAD_ARGUMENT;
        stay.buffer[slot] = buffers[slot];
        stay.bus[slot] = buses[slot];
    }
    stay.port = port;
    stay.address = address;
    stay.endpoint = endpoint;
    stay.packet = packet;
    stay.bytes = bytes;
    stay.slots = slots;
    stay.restarts = stay.full = 0;
    stay_start(0);                              /* The data toggle: 0 after the device's configuration. */
    return XO_EHCI_OK;
}

u32 xo_ehci_stay_poll(u8 *out, u32 capacity, u32 *bytes) {
    if (bytes) *bytes = 0;
    if (!e.on || !stay.on) return 3;
    if (!out || !bytes) return XO_EHCI_BAD_ARGUMENT;
    if (!xo_ehci_connected(stay.port)) return XO_EHCI_GONE;
    if (stopped(reg(USBSTS))) return XO_EHCI_GONE;      /* V1.42.1: a stopped controller reads nothing more. */
    u32 slot = stay.next;
    u8 *t = stay_td(slot);
    xo_dma_sync(t, LINE);
    u32 token = get32(t + 8);
    if ((token & TD_ACTIVE) && in_run) return 1;        /* V1.43.0: a transfer is linked: looked at later. */
    if (token & TD_ACTIVE) {
        /* V1.41.2: is the controller still on its way to it? A queue head that is neither at a read nor
         * halted, and whose next descriptor is "none", serves nothing any more, whatever is armed: seen
         * three polls in a row, the queue is taken out, armed afresh and linked again, the data toggle
         * kept (the head's own: what the device sends next). Nothing done is lost: the reads are taken in
         * their order, and this one is the first not done. */
        u8 *qh = e.memory + AT_STAY;
        xo_dma_sync(qh, LINE);
        if (!(get32(qh + 24) & (TD_ACTIVE | TD_HALTED)) && (get32(qh + 16) & LINK_END)) {
            if (++stay.idle >= STAY_IDLE_POLLS) {
                stay_stop();
                xo_dma_sync(qh, LINE);
                u32 toggle = get32(qh + 24) >> 31;
                stay.restarts++;
                stay_start(toggle);
            }
        } else {
            stay.idle = 0;
        }
        return 1;
    }
    stay.idle = 0;
    if (token & TD_HALTED)
        return (token & (TD_BUFFER_ERROR | TD_BABBLE | TD_BAD_ANSWER)) ? XO_EHCI_ERROR | (token & 0x7cu) : XO_EHCI_STALL;
    if (token & TD_BAD_ANSWER) ++flawed;                /* V1.45.0: done, after a transmission error. */
    u32 left = (token >> 16) & 0x7fffu, done = left <= stay.bytes ? stay.bytes - left : 0;
    u32 wrong = done > capacity;
    if (!wrong) {
        xo_dma_sync(stay.buffer[slot], stay.bytes);
        for (u32 i = 0; i < done; ++i) out[i] = stay.buffer[slot][i];
        *bytes = done;
    }
    /* V1.43.0: was every armed read done? The newest one, armed last, tells: the device had nowhere left to
     * put a frame. Counted, for the journal. */
    u32 newest = (stay.last + stay.slots - 1u) % stay.slots;
    if (newest != slot) {
        xo_dma_sync(stay_td(newest), LINE);
        if (!(get32(stay_td(newest) + 8) & TD_ACTIVE)) stay.full++;
    }
    /* This one, which the controller is done with, becomes the inactive last; the last one before it is
     * armed in front of it. Neither is a line the controller writes. */
    stay_blank(slot);
    stay_arm(stay.last, slot);
    stay.last = slot;
    stay.next = (slot + 1u) % stay.slots;
    return wrong ? 2u : 0u;
}

void xo_ehci_stay_close(void) {
    if (!stay.on) return;
    stay_stop();
}

void xo_ehci_state(struct xo_ehci_state *out) {
    if (!out) return;
    for (u32 i = 0; i < sizeof(*out); ++i) ((u8 *)out)[i] = 0;
    if (!e.op) return;
    out->on = e.on;
    out->command = reg(USBCMD);
    out->status = reg(USBSTS);
    out->list = reg(ASYNCLISTADDR);
    out->ports = e.ports;
    for (u32 port = 0; port < e.ports && port < 8u; ++port) out->port[port] = reg(PORTSC + port * 4u);
    out->stays = e.on && stay.on;
    out->restarts = stay.restarts;
    /* V1.42.1: its PCI command and state (the high half says what kind of bus error it met: bit 29 an address
     * nobody answered, bit 28 an access refused, bit 31 a parity error); the first word of each queue as the
     * memory holds it (the head, the two working queues, the queue that stays): where each one leads; the
     * working queue in turn: its endpoint, its current and next descriptors, its token, its first descriptor's
     * token. Read only. */
    out->pci = config_base ? xo_mmio_read32le(config_base + 4u) : 0;
    if (e.memory) {
        static const u32 at[4] = {AT_HEAD, AT_WORK, AT_WORK2, AT_STAY};
        for (u32 i = 0; i < 4u; ++i) {
            xo_dma_sync(e.memory + at[i], LINE);
            out->link[i] = get32(e.memory + at[i]);
        }
        const u8 *work = e.memory + WORK_AT();
        xo_dma_sync(td(0), LINE);
        out->work[0] = get32(work + 4);
        out->work[1] = get32(work + 12);
        out->work[2] = get32(work + 16);
        out->work[3] = get32(work + 24);
        out->work[4] = get32(td(0) + 8);
    }
    if (!out->stays) return;
    const u8 *qh = e.memory + AT_STAY;
    xo_dma_sync(qh, LINE * (1u + STAY_MOST));
    out->current = get32(qh + 12);
    out->onward = get32(qh + 16);
    out->token = get32(qh + 24);
    out->slots = stay.slots;
    out->first = stay.next;
    out->last = stay.last;
    for (u32 slot = 0; slot < stay.slots; ++slot) out->slot[slot] = get32(stay_td(slot) + 8);
}
#endif
