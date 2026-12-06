#ifndef XENONOS_ENET_H
#define XENONOS_ENET_H
#include "xenonos.h"

/* Wired Ethernet controller of the console (registers at 0xea001400),
 * driven by polling exactly as libxenon's drivers/lwip/xenon/netif/enet.c.
 * Volatile registers and kernel RAM only. See docs/RESEAU.md.
 */
#define XO_ENET_MEMORY_BYTES 0x10000u
#define XO_ENET_FRAME_MAX 1514u         /* Without the frame check sequence. */
#define XO_ENET_BUFFER 1528u            /* Bytes reserved per frame, as libxenon. */

/* The only memory the controller is given addresses of. */
extern u8 xo_enet_memory[XO_ENET_MEMORY_BYTES];

/* Resets and starts the controller. Returns 0 on success. */
u32 xo_enet_start(void);
u32 xo_enet_started(void);
const u8 *xo_enet_mac(void);            /* Six bytes. */
/* 1 when the address was read back from the controller (set by XeLL from
 * the console's own configuration), 0 when a made-up one is used. */
u32 xo_enet_mac_is_real(void);
/* M115: what the start found, for the journal ("LAISSE AU DEPART"): the
 * console's address left in the controller (never its value), the
 * transceiver and at which of its two addresses, the cable, a restart. */
#define XO_ENET_ADDRESS 1u
#define XO_ENET_TRANSCEIVER 2u
#define XO_ENET_AT_ONE 4u
#define XO_ENET_LINKED 8u
#define XO_ENET_RESTARTED 16u
u32 xo_enet_found(void);
/* Asks the transceiver; about one millisecond. 1 = cable connected. */
u32 xo_enet_link(void);
/* Sends one frame (14 to 1514 bytes, padded to 60). Returns 0 when handed
 * to the controller, non-zero when refused or when the queue stays full. */
u32 xo_enet_send(const u8 *frame, u32 length);
/* Copies the next received frame; returns its length, 0 when none is
 * waiting or when it does not fit in `capacity`. */
u32 xo_enet_receive(u8 *out, u32 capacity);

/* V1.9.0: its interrupts allowed (Linux's mask) or not; and what asks, read. */
void xo_enet_irq(u32 on);
u32 xo_enet_irq_ack(void);

#endif
