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
#endif

#endif
