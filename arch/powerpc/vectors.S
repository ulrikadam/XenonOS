/* Original XenonOS exception entry; see docs/EXCEPTIONS.md.
 * The CPU enters every exception in 64-bit real mode at HRMOR | vector.
 * XeLL leaves HRMOR = 1 << 63, so the vectors are physical RAM 0x100-0x17ff,
 * reached here through the same real-mode addresses as the kernel itself.
 * Exceptions are fatal: registers are recorded, then C draws a report.
 * Only RAM is written: no SPR that survives power-off, no device register.
 */
.section .text.vectors,"ax",@progbits

/* Template copied by C to each vector; the second word receives the vector. */
.globl xo_vector_stub
.type xo_vector_stub,@object
xo_vector_stub:
    mtspr 272, 3            /* SPRG0 = r3 */
    li 3, 0                 /* Patched: li r3, vector */
    ba xo_exception_entry   /* Absolute branch: reachable from low memory. */
.size xo_vector_stub, .-xo_vector_stub

.globl xo_exception_entry
.type xo_exception_entry,@function
xo_exception_entry:
    mtspr 273, 4            /* SPRG1 = r4 */
    lis 4, xo_crash_frame@ha
    addi 4, 4, xo_crash_frame@l
    stw 3, 64(4)            /* last_vector, even when nested */
    lwz 3, 60(4)
    addi 3, 3, 1
    stw 3, 60(4)
    cmplwi 3, 1
    bne xo_crash_park       /* Fault while reporting: stop, keep first report. */
    lwz 3, 64(4)
    stw 3, 0(4)
    mfspr 3, 1023           /* PIR */
    stw 3, 4(4)
    mfsrr0 3
    std 3, 8(4)
    mfsrr1 3
    std 3, 16(4)
    mfspr 3, 19             /* DAR */
    std 3, 24(4)
    mfspr 3, 18             /* DSISR */
    stw 3, 32(4)
    mflr 3
    stw 3, 36(4)
    mfctr 3
    stw 3, 40(4)
    stw 1, 44(4)
    mfspr 3, 272
    stw 3, 48(4)
    mfspr 3, 273
    stw 3, 52(4)
    stw 0, 56(4)
    /* Same transition as start.S: 32-bit real mode for the C report. */
    mfmsr 3
    rldicl 3, 3, 0, 1
    lis 4, 0x0200
    ori 4, 4, 0xe031
    andc 3, 3, 4
    mtsrr1 3
    lis 3, xo_crash32@ha
    addi 3, 3, xo_crash32@l
    mtsrr0 3
    rfid

xo_crash32:
    lis 1, xo_crash_stack@ha
    addi 1, 1, xo_crash_stack@l
    addi 1, 1, 0x2000 - 16
    li 0, 0
    stw 0, 0(1)
    stw 0, 4(1)
    li 2, 0
    li 13, 0
    bl xo_crash_main
.globl xo_crash_park
xo_crash_park:
    b xo_crash_park
.size xo_exception_entry, .-xo_exception_entry

/* r3 = address (128-byte aligned), r4 = byte count (multiple of 128).
 * Publishes freshly written instructions: data cache, then instruction cache.
 */
.globl xo_flush_code
.type xo_flush_code,@function
xo_flush_code:
    cmpwi 4, 0
    beqlr
    mr 5, 3
    mr 6, 4
1:
    dcbst 0, 5
    addi 5, 5, 128
    addic. 6, 6, -128
    bgt 1b
    sync
2:
    icbi 0, 3
    addi 3, 3, 128
    addic. 4, 4, -128
    bgt 2b
    sync
    isync
    blr
.size xo_flush_code, .-xo_flush_code

/* Deliberate illegal instruction, used only by the crash-test build. */
.globl xo_crash_test_trap
.type xo_crash_test_trap,@function
xo_crash_test_trap:
    .long 0x00000000
    blr
.size xo_crash_test_trap, .-xo_crash_test_trap
.section .note.GNU-stack,"",@progbits
