#ifndef XENONOS_EHCI_H
#define XENONOS_EHCI_H
#include "xenonos.h"

/* High-speed USB (docs/USB.md): the "EHCI" controller that shares its
 * plugs with one of the two ordinary ones. Used for one thing, a USB key
 * read at high speed, and only on request: at start every plug still goes
 * to the ordinary controllers, as before.
 *
 * Written from the EHCI 1.0 specification, following the way libxenon's
 * tinyehci drives this same controller: one transfer at a time, its queue
 * linked behind a head that never moves, then unlinked; no interrupt.
 *
 * `memory` is one page of the kernel's USB pool, whose address the
 * controller sees as `bus`; the controller is given no other address
 * except those of the buffers passed to xo_ehci_bulk.
 */
enum {
    XO_EHCI_OK, XO_EHCI_TIMEOUT, XO_EHCI_BAD_ARGUMENT, XO_EHCI_GONE,    /* 3: the device left, or the controller. */
    XO_EHCI_ABSENT = 0x10, XO_EHCI_NOT_HALTED, XO_EHCI_NO_START,
    XO_EHCI_STALL = 0x104,              /* The device refuses: same number as the ordinary controller's. */
    XO_EHCI_ERROR = 0x180               /* Plus the status bits of the transfer. */
};
/* What xo_ehci_port found on a plug. */
enum { XO_EHCI_PORT_EMPTY, XO_EHCI_PORT_SLOW, XO_EHCI_PORT_FAST, XO_EHCI_PORT_STUCK };

/* What the controller said last: for the journal when something fails. */
struct xo_ehci_report {
    u32 command, status, port, token, ports;
};

/* Takes the controller (0 or 1) out of its reset state: from then on all
 * its plugs are its own, until xo_ehci_stop or xo_ehci_release. The
 * ordinary controller sees its devices unplugged. */
u32 xo_ehci_start(u32 index, u8 *memory, u32 bus);
/* Looks only: XO_EHCI_OK when the controller is there, stopped and reset,
 * as the kernel leaves it at start. Nothing is written. */
u32 xo_ehci_check(u32 index);
/* Stops and resets the controller: every plug goes back to the ordinary
 * one, which sees its devices plugged in again. */
void xo_ehci_stop(void);
u32 xo_ehci_on(void);
u32 xo_ehci_ports(void);
/* Resets the device on a plug. XO_EHCI_PORT_FAST: a high-speed device is
 * there, answering at address 0. Anything else: the plug was handed back
 * to the ordinary controller. */
u32 xo_ehci_port(u32 port);
void xo_ehci_release(u32 port);
/* 1 while a device is on the plug and the plug is still this controller's. */
u32 xo_ehci_connected(u32 port);
/* V1.17.0, the kernel only: the plugs but `keep` powered, and those where a
 * device arrived given to the ordinary controller, as at the switch; what
 * each plug said first in states[]. Returns a bit for each plug given. */
u32 xo_ehci_watch(u32 keep, u32 *states);

/* One control request to the device at `address` on `port`. `data` is the
 * caller's (up to 256 bytes); `got` may be null. Returns XO_EHCI_*. */
u32 xo_ehci_control(u32 port, u32 address, u32 type, u32 request, u32 value, u32 index, u8 *data, u32 length,
                    u32 *got);
/* One bulk transfer of up to 16 384 bytes. `buffer` must be in the USB
 * pool and its address is `bus`. `toggle` is the caller's memory of the
 * endpoint's data toggle, 0 at first and after a cleared stall. */
u32 xo_ehci_bulk(u32 port, u32 address, u32 endpoint, u32 in, u32 packet, u8 *buffer, u32 bus, u32 length,
                 u32 *actual, u32 limit_ms, u32 *toggle);
void xo_ehci_last(struct xo_ehci_report *report);

#ifndef XO_IN_LOADER
/* V1.9.0: interrupts allowed whenever the controller runs (the EHCI
 * standard's), or not; what it asked for, cleared. */
void xo_ehci_irq(u32 on);
u32 xo_ehci_irq_ack(void);

/* V1.41.0 to V1.41.2: a queue that stays (the Wi-Fi module's data): one
 * bulk IN endpoint read again and again into `slots` buffers (2 to
 * XO_EHCI_STAY_MOST) of `bytes` each (a whole number of packets, in the USB
 * pool, `buses` their addresses), all of them but one armed at any time. Its
 * structures use the page from byte 1024 to XO_EHCI_FREE_AT; the rest of the
 * page is the caller's. */
#define XO_EHCI_STAY_MOST 7u
#define XO_EHCI_FREE_AT 3072u
u32 xo_ehci_stay_open(u32 port, u32 address, u32 endpoint, u32 packet, u8 *const *buffers, const u32 *buses,
                      u32 slots, u32 bytes);
/* The next read done: 0 with its bytes copied to `out`, 1 while none is, 2
 * for one bigger than `capacity` (dropped), 3 when no queue stays, or the
 * controller's failure (the queue halted, the device gone): then close it.
 * V1.41.2: a queue the controller has stopped serving is started again. */
u32 xo_ehci_stay_poll(u8 *out, u32 capacity, u32 *bytes);
void xo_ehci_stay_close(void);
u32 xo_ehci_stay_on(void);
u32 xo_ehci_stay_restarts(void);            /* V1.41.2: times it was started again since it was opened. */
/* V1.43.0: times every armed read was found done at once since it was opened (the device had nowhere left to
 * put a frame); and `hook`, called again and again while any transfer of this controller waits (0: none), so
 * that the caller takes what the queue has read meanwhile with xo_ehci_stay_poll, and nothing else. */
u32 xo_ehci_stay_full(void);
void xo_ehci_waiting(void (*hook)(void));
/* V1.45.0 (lot 2, the review's W2): transfers of this controller, since power-on, in which a transaction met
 * a transmission error (no valid answer from the device: the mark the controller leaves in a descriptor's
 * token). The controller asks again by itself, without counting (as it is told to): until now nothing told
 * a device that answers badly from one that is slow. And whether the controller switched a plug off with its
 * device still there (connected, ours, not enabled): such a device stays dead until it is plugged again. */
u32 xo_ehci_flawed(void);
u32 xo_ehci_cut(u32 port);
/* V1.46.0 (lot 4): it is on and runs no more (halted, its fatal error seen, or its registers gone): nothing
 * will come of it until it is stopped and started again. Registers read only. */
u32 xo_ehci_stopped(void);
/* One bulk IN transfer (the module's answers) that may end with no answer in
 * time after some whole packets came: they are given, and the rest of the
 * message comes with the next one. */
u32 xo_ehci_take(u32 port, u32 address, u32 endpoint, u32 packet, u8 *buffer, u32 bus, u32 length, u32 *actual,
                 u32 limit_ms, u32 *toggle);
/* V1.41.2: the controller as it stands, for the journal: its command, status
 * and list registers, its plugs, then the queue that stays (its head's
 * current and next descriptors and token, each read's token). Read only. */
struct xo_ehci_state {
    u32 on, command, status, list, ports, port[8];
    u32 stays, current, onward, token, slots, first, last, restarts, slot[XO_EHCI_STAY_MOST];
    u32 pci, link[4], work[5];                  /* V1.42.1: see xo_ehci_state. */
};
void xo_ehci_state(struct xo_ehci_state *out);
#endif

#endif
