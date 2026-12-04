/* Original XenonOS processor support; see docs/MATERIEL.md and
 * docs/EXCEPTIONS.md.
 *
 * Three things live here: reading the processor's own registers, checking
 * that it calculates with decimal numbers and with vectors, and the entry
 * of the timer interrupt. Nothing is written but processor registers that
 * are lost at power-off and RAM.
 */
.section .text.cpu,"ax",@progbits

/* u32 name(u32 *high): the low half of a processor register, its high half
 * through the pointer when it is not null. Called from 32-bit code: the
 * 64-bit instructions used here work on whole registers in that mode too.
 */
.macro REGISTER_READ name, number
.globl \name
.type \name,@function
\name:
    mfspr 5, \number
    cmplwi 3, 0
    beq 1f
    srdi 6, 5, 32
    stw 6, 0(3)
1:
    clrldi 3, 5, 32
    blr
.size \name, .-\name
.endm

/* Only registers that libxenon or XeLL read themselves on this processor. */
REGISTER_READ xo_cpu_lpcr, 318
REGISTER_READ xo_cpu_tscr, 921
REGISTER_READ xo_cpu_ctrl, 136
REGISTER_READ xo_cpu_hid1, 1009
REGISTER_READ xo_cpu_hid6, 1017
REGISTER_READ xo_cpu_hrmor, 313

/* u32 xo_cpu_msr(u32 *high) */
.globl xo_cpu_msr
.type xo_cpu_msr,@function
xo_cpu_msr:
    mfmsr 5
    cmplwi 3, 0
    beq 1f
    srdi 6, 5, 32
    stw 6, 0(3)
1:
    clrldi 3, 5, 32
    blr
.size xo_cpu_msr, .-xo_cpu_msr

/* The decrementer counts down at the pace of the time base and asks for an
 * interrupt when it passes zero. The hypervisor's one is only kept far
 * from zero. */
.globl xo_cpu_dec_set
.type xo_cpu_dec_set,@function
xo_cpu_dec_set:
    mtspr 22, 3
    blr
.size xo_cpu_dec_set, .-xo_cpu_dec_set

.globl xo_cpu_dec_get
.type xo_cpu_dec_get,@function
xo_cpu_dec_get:
    mfspr 3, 22
    clrldi 3, 3, 32
    blr
.size xo_cpu_dec_get, .-xo_cpu_dec_get

.globl xo_cpu_hdec_set
.type xo_cpu_hdec_set,@function
xo_cpu_hdec_set:
    mtspr 310, 3
    blr
.size xo_cpu_hdec_set, .-xo_cpu_hdec_set

/* Interrupts allowed or not on the calling thread: only that bit of the
 * machine state changes (mtmsrd with L = 1). */
.globl xo_cpu_irq_on
.type xo_cpu_irq_on,@function
xo_cpu_irq_on:
    mfmsr 4
    ori 4, 4, 0x8000
    mtmsrd 4, 1
    blr
.size xo_cpu_irq_on, .-xo_cpu_irq_on

.globl xo_cpu_irq_off
.type xo_cpu_irq_off,@function
xo_cpu_irq_off:
    mfmsr 4
    li 5, 0
    ori 5, 5, 0x8000
    andc 4, 4, 5
    mtmsrd 4, 1
    blr
.size xo_cpu_irq_off, .-xo_cpu_irq_off

/* u32 xo_cpu_fp_test(void): 1 when a product and a sum of decimal numbers
 * come out right. Needs the "floating point available" bit that start.S
 * sets; without it the processor raises exception 0x800. */
.globl xo_cpu_fp_test
.type xo_cpu_fp_test,@function
xo_cpu_fp_test:
    stwu 1, -32(1)
    lis 4, xo_cpu_constants@ha
    addi 4, 4, xo_cpu_constants@l
    lfd 0, 16(4)
    mtfsf 0xff, 0               /* Nothing raised, nothing trapped, round to nearest. */
    lfd 1, 0(4)                 /* 1.5 */
    lfd 2, 8(4)                 /* 2.25 */
    fmul 3, 1, 2                /* 3.375: 400B0000 00000000 */
    fadd 4, 1, 2                /* 3.75:  400E0000 00000000 */
    stfd 3, 8(1)
    stfd 4, 16(1)
    li 3, 0
    lwz 5, 8(1)
    lwz 6, 12(1)
    lis 7, 0x400b
    cmplw 5, 7
    bne 1f
    cmplwi 6, 0
    bne 1f
    lwz 5, 16(1)
    lwz 6, 20(1)
    lis 7, 0x400e
    cmplw 5, 7
    bne 1f
    cmplwi 6, 0
    bne 1f
    li 3, 1
1:
    addi 1, 1, 32
    blr
.size xo_cpu_fp_test, .-xo_cpu_fp_test

/* u32 xo_cpu_vmx_test(void): 1 when four numbers are added to four others
 * at once. Needs the "vector available" bit; without it, exception 0xF20. */
.globl xo_cpu_vmx_test
.type xo_cpu_vmx_test,@function
xo_cpu_vmx_test:
    stwu 1, -64(1)
    lis 4, xo_cpu_constants@ha
    addi 4, 4, xo_cpu_constants@l
    li 5, 32
    lvx 2, 4, 5                 /* 1, 2, 3, 4 */
    li 5, 48
    lvx 3, 4, 5                 /* 0x10, 0x20, 0x30, -3 */
    vadduwm 4, 2, 3
    addi 6, 1, 31               /* A place on the stack whose address is a multiple of 16. */
    rlwinm 6, 6, 0, 0, 27
    stvx 4, 0, 6
    li 3, 0
    lwz 5, 0(6)
    cmplwi 5, 0x11
    bne 1f
    lwz 5, 4(6)
    cmplwi 5, 0x22
    bne 1f
    lwz 5, 8(6)
    cmplwi 5, 0x33
    bne 1f
    lwz 5, 12(6)
    cmplwi 5, 1                 /* 4 + (-3), without carry into its neighbour. */
    bne 1f
    li 3, 1
1:
    addi 1, 1, 64
    blr
.size xo_cpu_vmx_test, .-xo_cpu_vmx_test

/* ---- a thread that sleeps ----
 * void xo_cpu_pause(u32 ticks): stops the calling thread until its
 * decrementer, loaded with `ticks`, passes zero; with zero ticks the
 * decrementer is left as it runs. Interrupts must be masked on the thread
 * (they always are on threads 1 to 5; thread 0 masks them for the time).
 *
 * Writing zero to the control register stops the thread, as libxenon's
 * cpusleep does. The processor wakes it through the "system reset" vector
 * (0x100): xo_interrupt, in kernel/main.c, finds the mark left below and
 * sends the thread on to xo_cpu_pause_resume. Nothing is expected to
 * survive the sleep in the registers: what the caller must find again
 * (stack, r14-r31, condition register, return address, machine state) is
 * kept in the thread's sleep frame, 128 bytes at xo_sleep_frames:
 * 0 mark, 4 r1, 8 LR, 12 CR, 16 and 20 machine state, 24 r14-r31.
 */
.globl xo_cpu_pause
.type xo_cpu_pause,@function
xo_cpu_pause:
    mflr 0
    mfspr 4, 1023               /* PIR */
    rlwinm 4, 4, 7, 22, 24      /* (PIR & 7) * 128 */
    addis 4, 4, xo_sleep_frames@ha
    addi 4, 4, xo_sleep_frames@l
    stw 1, 4(4)
    stw 0, 8(4)
    mfcr 0
    stw 0, 12(4)
    mfmsr 0
    srdi 5, 0, 32
    stw 5, 16(4)
    stw 0, 20(4)
    stmw 14, 24(4)
    cmplwi 3, 0                 /* Zero: the decrementer already runs (thread 0's timer). */
    beq 1f
    mtspr 22, 3                 /* The wake-up call. */
1:
    li 0, 1
    stw 0, 0(4)                 /* Mark: this thread is going to sleep. */
    sync
    li 0, 0
    mtspr 152, 0                /* The thread stops here. */
    /* Reached at once if the processor did not stop the thread. */
.globl xo_cpu_pause_resume
xo_cpu_pause_resume:
    mfspr 4, 1023
    rlwinm 4, 4, 7, 22, 24
    addis 4, 4, xo_sleep_frames@ha
    addi 4, 4, xo_sleep_frames@l
    li 0, 0
    stw 0, 0(4)
    lwz 1, 4(4)
    lwz 0, 12(4)
    mtcrf 0xff, 0
    lmw 14, 24(4)
    lwz 0, 8(4)
    mtlr 0
    li 2, 0
    li 13, 0
    blr
.size xo_cpu_pause, .-xo_cpu_pause

/* void xo_cpu_wake_on_timer(void): lets the decrementer of either thread
 * of the calling thread's core wake that thread from sleep. Both threads
 * of a core set the same two bits of the same register, so the order in
 * which they do it does not matter. */
.globl xo_cpu_wake_on_timer
.type xo_cpu_wake_on_timer,@function
xo_cpu_wake_on_timer:
    mfspr 4, 921
    oris 4, 4, 0x0060
    mtspr 921, 4
    blr
.size xo_cpu_wake_on_timer, .-xo_cpu_wake_on_timer

/* void xo_cpu_wake_sibling(void): lets the other thread of the calling
 * thread's core run again, as libxenon's wakeup_secondary does: both
 * "thread enabled" bits of the control register are set. */
.globl xo_cpu_wake_sibling
.type xo_cpu_wake_sibling,@function
xo_cpu_wake_sibling:
    lis 4, 0x00c0
    mtspr 152, 4
    blr
.size xo_cpu_wake_sibling, .-xo_cpu_wake_sibling

/* ---- the timer interrupt ----
 * The processor enters an interrupt as it enters any exception: 64-bit
 * real mode, at the vector, further interrupts masked. The three words
 * below are copied to the vectors that are interrupts (xo_vector_stub
 * stays on all the others); the second word receives the vector number.
 */
.globl xo_interrupt_stub
.type xo_interrupt_stub,@object
xo_interrupt_stub:
    mtspr 272, 3                /* SPRG0 = r3 */
    li 3, 0                     /* Patched: li r3, vector */
    ba xo_interrupt_entry
.size xo_interrupt_stub, .-xo_interrupt_stub

/* Everything the interrupted code may hold is saved, whole (64 bits: the
 * device-register helpers of mmio.S can be interrupted in their 64-bit
 * part), in a frame that belongs to the thread; the C part runs in 32-bit
 * mode on a stack of its own; everything is put back and the code goes on
 * as if nothing had happened.
 *
 * Frame, 512 bytes a thread: r0-r31 at 0, then LR 256, CTR 264, XER 272,
 * CR 280, SRR0 288, SRR1 296, vector 304. The C part may change the saved
 * SRR1 to come back with interrupts masked.
 */
.globl xo_interrupt_entry
.type xo_interrupt_entry,@function
xo_interrupt_entry:
    mtspr 273, 4                /* SPRG1 = r4 */
    mfspr 4, 1023               /* PIR */
    rldicl 4, 4, 0, 61          /* 0 to 7; the condition register is not touched */
    sldi 4, 4, 9
    addis 4, 4, xo_irq_frames@ha
    addi 4, 4, xo_irq_frames@l
    std 0, 0(4)
    std 1, 8(4)
    std 2, 16(4)
    mfspr 0, 272
    std 0, 24(4)                /* r3 */
    mfspr 0, 273
    std 0, 32(4)                /* r4 */
    std 5, 40(4)
    std 6, 48(4)
    std 7, 56(4)
    std 8, 64(4)
    std 9, 72(4)
    std 10, 80(4)
    std 11, 88(4)
    std 12, 96(4)
    std 13, 104(4)
    std 14, 112(4)
    std 15, 120(4)
    std 16, 128(4)
    std 17, 136(4)
    std 18, 144(4)
    std 19, 152(4)
    std 20, 160(4)
    std 21, 168(4)
    std 22, 176(4)
    std 23, 184(4)
    std 24, 192(4)
    std 25, 200(4)
    std 26, 208(4)
    std 27, 216(4)
    std 28, 224(4)
    std 29, 232(4)
    std 30, 240(4)
    std 31, 248(4)
    mflr 0
    std 0, 256(4)
    mfctr 0
    std 0, 264(4)
    mfxer 0
    std 0, 272(4)
    mfcr 0
    std 0, 280(4)
    mfsrr0 0
    std 0, 288(4)
    mfsrr1 0
    std 0, 296(4)
    std 3, 304(4)

    mr 31, 4                    /* The frame, kept across the C part. */
    mfspr 5, 1023
    rldicl 5, 5, 0, 61
    addi 5, 5, 1
    sldi 5, 5, 12               /* 4 KiB of stack a thread. */
    lis 1, xo_irq_stacks@ha
    addi 1, 1, xo_irq_stacks@l
    add 1, 1, 5
    addi 1, 1, -32
    li 0, 0
    stw 0, 0(1)
    stw 0, 4(1)
    li 2, 0
    li 13, 0
    mfmsr 5
    rldicl 5, 5, 0, 1           /* 32-bit execution, as the C code expects. */
    mtmsrd 5
    isync
    mr 4, 31
    bl xo_interrupt             /* (u32 vector, frame) */
    mfmsr 5
    li 6, 1
    rldicr 6, 6, 63, 0
    or 5, 5, 6
    mtmsrd 5                    /* 64-bit again, to put whole registers back. */
    isync
    mr 4, 31
    ld 0, 256(4)
    mtlr 0
    ld 0, 264(4)
    mtctr 0
    ld 0, 272(4)
    mtxer 0
    ld 0, 280(4)
    mtcrf 0xff, 0
    ld 0, 288(4)
    mtsrr0 0
    ld 0, 296(4)
    mtsrr1 0
    ld 0, 0(4)
    ld 1, 8(4)
    ld 2, 16(4)
    ld 3, 24(4)
    ld 5, 40(4)
    ld 6, 48(4)
    ld 7, 56(4)
    ld 8, 64(4)
    ld 9, 72(4)
    ld 10, 80(4)
    ld 11, 88(4)
    ld 12, 96(4)
    ld 13, 104(4)
    ld 14, 112(4)
    ld 15, 120(4)
    ld 16, 128(4)
    ld 17, 136(4)
    ld 18, 144(4)
    ld 19, 152(4)
    ld 20, 160(4)
    ld 21, 168(4)
    ld 22, 176(4)
    ld 23, 184(4)
    ld 24, 192(4)
    ld 25, 200(4)
    ld 26, 208(4)
    ld 27, 216(4)
    ld 28, 224(4)
    ld 29, 232(4)
    ld 30, 240(4)
    ld 31, 248(4)
    ld 4, 32(4)
    rfid
.size xo_interrupt_entry, .-xo_interrupt_entry

.section .rodata.cpu,"a",@progbits
.balign 16
xo_cpu_constants:
    .long 0x3ff80000, 0         /* 1.5 */
    .long 0x40020000, 0         /* 2.25 */
    .long 0, 0                  /* 0.0, for the status register */
    .long 0, 0
    .long 1, 2, 3, 4
    .long 0x10, 0x20, 0x30, 0xfffffffd
.section .note.GNU-stack,"",@progbits
