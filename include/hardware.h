#ifndef XENONOS_HARDWARE_H
#define XENONOS_HARDWARE_H
#include "xenonos.h"

/* What the console is made of, read from the console itself
 * (docs/MATERIEL.md). Reading only: nothing here changes a setting. */
#define XO_HARDWARE_PCI 16u

struct xo_hardware {
    u32 pvr;                        /* Processor version register. */
    u32 bridge;                     /* Revision of the PCI bridge: the motherboard's generation. */
    u32 gpu;                        /* Device number of the graphics chip. */
    u32 cable, cable_read;          /* Video cable code from the controller; 1 when it answered. */
    u32 count;                      /* PCI functions that answered. */
    struct { u32 place, id, kind; } pci[XO_HARDWARE_PCI];   /* Address, vendor:device, class:revision. */
};

/* Fills the report. `pvr` is read by the caller (one instruction, in
 * kernel/main.c). */
void xo_hardware_read(struct xo_hardware *, u32 pvr);
/* Names, in French capitals, for the page; never null. */
const char *xo_hardware_cpu(u32 pvr);
const char *xo_hardware_board(u32 pvr, u32 bridge);
const char *xo_hardware_cable(u32 cable);
u32 xo_hardware_hdmi(u32 cable);
const char *xo_hardware_device(u32 place);

/* Memory test of `words` 32-bit words at `memory`: each is written with a
 * value made from its place, read back, then the same with every bit
 * turned over. Returns how many words did not read back; the place of the
 * first one goes to *first when there is one. Destroys what was there.
 * Pure: it may run on any processor thread. */
u32 xo_ramtest(volatile u32 *memory, u32 words, u32 *first);

#endif
