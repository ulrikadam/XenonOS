#ifndef XENONOS_CPU_H
#define XENONOS_CPU_H
#include "xenonos.h"

/* The processor's own registers (arch/powerpc/cpu.S). PowerPC only: none
 * of this exists in the PC tests. Reading changes nothing; the few calls
 * that write are named for what they set. */

/* Low half returned; high half through the pointer when it is not null. */
u32 xo_cpu_msr(u32 *high);      /* Machine state: bit 0x8000 interrupts, 0x2000 decimals, 0x02000000 vectors. */
u32 xo_cpu_lpcr(u32 *high);     /* Lowest bit: the hypervisor's decrementer may interrupt. */
u32 xo_cpu_tscr(u32 *high);     /* What may wake a sleeping thread. */
u32 xo_cpu_ctrl(u32 *high);     /* Which threads of the core run. */
u32 xo_cpu_hid1(u32 *high);
u32 xo_cpu_hid6(u32 *high);
u32 xo_cpu_hrmor(u32 *high);

/* 1 when the calling thread calculates right with decimal numbers, with
 * vectors. Each needs its bit of the machine state (set in start.S):
 * without it the processor raises an exception, 0x800 or 0xF20. */
u32 xo_cpu_fp_test(void);
u32 xo_cpu_vmx_test(void);

/* The decrementer of the calling thread, and the hypervisor's. */
void xo_cpu_dec_set(u32 ticks);
u32 xo_cpu_dec_get(void);
void xo_cpu_hdec_set(u32 ticks);
/* Stops the calling thread until its decrementer, loaded with `ticks`, has
 * run down. The thread's interrupts must be masked; vector 0x100 must lead
 * to xo_interrupt_entry. See cpu.S. */
void xo_cpu_pause(u32 ticks);
void xo_cpu_pause_resume(void);     /* Where a woken thread is sent: not to be called. */
void xo_cpu_wake_on_timer(void);
/* Sets the other thread of the calling thread's core running again. */
void xo_cpu_wake_sibling(void);
/* Interrupts allowed or masked on the calling thread. */
void xo_cpu_irq_on(void);
void xo_cpu_irq_off(void);

/* A 64-bit device register, high half first (arch/powerpc/mmio.S). */
void xo_mmio_write64be(u32 bus_address, u32 high, u32 low);
/* The low half of a register 64 bits wide (the interrupt controller's, which
 * XeLL reads whole). */
u32 xo_mmio_read64be_low(u32 bus_address);

/* Copied to the vectors that are interrupts; see cpu.S. */
extern const u32 xo_interrupt_stub[3];

#endif
