/* GC.XOA (GPL-2.0): the demonstration's assembly: its external-interrupt handler and its wait for a field. */
/* irq_handler..irq_handler_end is copied by demo.c to physical 0x500, the external interrupt's vector. It runs
 * in real mode (the exception cleared MSR[IR] and MSR[DR]), so it touches physical addresses only: it keeps r3,
 * r4 and CR in SPRG0 to SPRG2, clears the INT bit (bit 31) of the video interface's display interrupts DI0 and
 * DI1 (0x0C002030 and 0x0C002034, each the high half of its 32-bit register), adds 1 to the count of fields at
 * physical 0x1804, and when the interrupted instruction (SRR0) is the main loop's wait below, moves SRR0 past
 * it; then it gives everything back and returns (rfi). Only relative branches inside it, and one absolute
 * address (wait), so it runs wherever it is copied. */
        .text
        .globl irq_handler
        .globl irq_handler_end
        .p2align 2
irq_handler:
        mtspr 272, %r3                  /* SPRG0, SPRG1: two registers kept; SPRG2: CR. */
        mtspr 273, %r4
        mfcr %r3
        mtspr 274, %r3
        lis %r3, 0x0C00
        lhz %r4, 0x2030(%r3)            /* DI0's high half without its INT bit (0x8000). */
        rlwinm %r4, %r4, 0, 17, 31
        sth %r4, 0x2030(%r3)
        lhz %r4, 0x2034(%r3)            /* DI1's, the same. */
        rlwinm %r4, %r4, 0, 17, 31
        sth %r4, 0x2034(%r3)
        lwz %r4, 0x1804(0)              /* One more field (physical 0x1804, the results' second word). */
        addi %r4, %r4, 1
        stw %r4, 0x1804(0)
        mfsrr0 %r4                      /* Interrupted at the wait: it goes on after it. */
        lis %r3, wait@ha
        addi %r3, %r3, wait@l
        cmplw %r3, %r4
        bne 1f
        addi %r4, %r4, 4
        mtsrr0 %r4
1:      mfspr %r3, 274
        mtcrf 0xff, %r3
        mfspr %r3, 272
        mfspr %r4, 273
        rfi
irq_handler_end:

/* wait_field: the main loop's wait for the next field: a branch to itself that only the handler leaves (the
 * emulator's processor jumps the time such a loop spins to its next event). */
        .globl wait_field
        .globl wait
        .p2align 2
wait_field:
wait:   b wait
        blr
