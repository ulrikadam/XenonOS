/* Address translation, the processor's side (docs/PROTECTION.md).
 *
 * The lines that set the processor up and that load a translation are
 * libxenon's own (BSD licence), carried unchanged in vm_libxenon.inc by
 * scripts/vm_from_libxenon.py. What is written here is what goes around
 * them: keeping and putting back what they change, the way in and out of
 * translated mode, and the entry of the two "miss" exceptions.
 *
 * Processor registers written, all of them by libxenon's startup too:
 * HID6 (the size of large pages only), LPIDR, LPCR (software reload), the
 * sixteen segment entries, and the registers that load one translation.
 * xo_vm_trial and xo_vm_leave put them back. Interrupts are masked by the
 * caller. No device is touched here.
 */
#include "vm_libxenon.inc"

.section .text.vm,"ax",@progbits

/* r4 = the calling thread's scratch in xo_vm_save: 64 bytes a thread. */
.macro VM_SAVE_AREA
    mfspr 4, 1023               /* PIR */
    rldicl 4, 4, 0, 61          /* 0 to 7; the condition register is not touched */
    sldi 4, 4, 6
    addis 4, 4, xo_vm_save@ha
    addi 4, 4, xo_vm_save@l
.endm

/* r8 = where the calling thread keeps what it found in the processor. */
.macro VM_KEPT_AREA
    mfspr 8, 1023
    rldicl 8, 8, 0, 61
    sldi 8, 8, 5
    addis 8, 8, xo_vm_kept@ha
    addi 8, 8, xo_vm_kept@l
.endm

/* Template for vectors 0x300 (a miss on data) and 0x400 (on an instruction)
 * while translation is on: copied there by C, the second word receives
 * the vector, as with xo_vector_stub. */
.globl xo_vm_stub
.type xo_vm_stub,@object
xo_vm_stub:
    mtspr 272, 3            /* SPRG0 = r3 */
    li 3, 0                 /* Patched: li r3, vector */
    ba xo_vm_miss
.size xo_vm_stub, .-xo_vm_stub

/* Entered in 64-bit real mode, as every exception. libxenon's lines use
 * r2 to r6 and r15 and the condition register: those are kept in the
 * thread's part of xo_vm_save, r3 and r4 in SPRG0 and SPRG1, and all come
 * back whole.
 *
 * The scratch of a thread: r2 at 0, r5 at 8, r6 at 16, r15 at 24, the
 * condition register at 32, the vector at 40; then four counts: misses on
 * instructions at 48, on data at 52, the limit at 56, and misses since the
 * kernel last cleared that count at 60. */
.type xo_vm_miss,@function
xo_vm_miss:
    mtspr 273, 4            /* SPRG1 = r4 */
    VM_SAVE_AREA
    std 2, 0(4)
    std 5, 8(4)
    std 6, 16(4)
    std 15, 24(4)
    mfcr 5
    std 5, 32(4)
    std 3, 40(4)            /* The vector, for the report if this is a fault. */
    /* More misses than the limit since the kernel last looked: translations
     * that do not hold. Rather the report on the screen than a console
     * that hangs. */
    lwz 5, 60(4)
    addi 5, 5, 1
    stw 5, 60(4)
    lwz 6, 56(4)
    cmplw 5, 6
    bgt page_fault
    cmplwi 3, 0x400
    beq 1f
    lwz 5, 52(4)            /* One more miss on data. */
    addi 5, 5, 1
    stw 5, 52(4)
    b xo_vm_data
1:
    lwz 5, 48(4)            /* One more miss on an instruction. */
    addi 5, 5, 1
    stw 5, 48(4)
    /* libxenon's lines for an instruction do not know its user pages (it
     * runs no code there): a program without rights does. The thread's
     * word for the segment is looked at first, as libxenon's lines for
     * data look at it, and its user pages take over from there. */
    mfsrr0 3
    rldicl 5, 3, 36, 60
    sldi 5, 5, 2
    mfspr 6, 1023
    rldicl 6, 6, 0, 61
    sldi 6, 6, 6
    add 5, 5, 6
    addis 5, 5, xo_vm_tables@ha
    lwz 5, xo_vm_tables@l(5)
    cmpwi 5, -1
    beq user_page_handler
    XO_VM_CODE
xo_vm_data:
    XO_VM_DATA

/* libxenon's user pages (step 3): r3 = the address missed. */
user_page_handler:
    XO_VM_USER

/* libxenon's page faults: here, an address the thread's table does not map,
 * a user page that was not given, or a store to one that may only be read.
 * Everything is put back and the exception goes where it goes without
 * translation: the report on the screen (vectors.S). */
user_segfault_handler:
page_fault:
    VM_SAVE_AREA
    ld 5, 32(4)
    mtcr 5
    ld 2, 0(4)
    ld 5, 8(4)
    ld 6, 16(4)
    ld 15, 24(4)
    ld 3, 40(4)             /* r3 = the vector, SPRG0 = r3 as it was: what xo_exception_entry expects. */
    mfspr 4, 273
    ba xo_exception_entry

/* The translation is loaded: back to the instruction that missed. */
except_return:
    VM_SAVE_AREA
    ld 5, 32(4)
    mtcr 5
    ld 2, 0(4)
    ld 5, 8(4)
    ld 6, 16(4)
    ld 15, 24(4)
    mfspr 3, 272
    mfspr 4, 273
    rfid
.size xo_vm_miss, .-xo_vm_miss

/* void xo_vm_enter(void): translation on for the calling thread, which
 * comes back translated. Called in 32-bit real mode, interrupts masked,
 * xo_vm_stub at vectors 0x300 and 0x400. What the processor held is kept
 * for xo_vm_leave. */
.globl xo_vm_enter
.type xo_vm_enter,@function
xo_vm_enter:
    mflr 0
    VM_KEPT_AREA
    mfspr 5, lpcr
    std 5, 0(8)
    mfspr 5, hid6
    std 5, 8(8)
    mfspr 5, lpidr
    std 5, 16(8)
    /* As libxenon's startup: segments, page size, nothing remembered, software reload. */
    XO_VM_SLB
    XO_VM_TLB
    XO_VM_SOFT
    /* "data relocate", "instruction relocate". */
    mfmsr 5
    ori 5, 5, 0x10
    ori 5, 5, 0x20
    mtsrr1 5
    mtsrr0 0                /* Where the caller goes on. */
    rfid
.size xo_vm_enter, .-xo_vm_enter

/* void xo_vm_leave(void): translation off for the calling thread, and the
 * processor as xo_vm_enter found it. Interrupts masked by the caller. */
.globl xo_vm_leave
.type xo_vm_leave,@function
xo_vm_leave:
    mflr 0
    mfmsr 5
    li 6, 0x30
    andc 5, 5, 6
    mtsrr1 5
    lis 6, 1f@ha
    addi 6, 6, 1f@l
    mtsrr0 6
    rfid
1:
    VM_KEPT_AREA
    ld 5, 0(8)
    mtspr lpcr, 5
    ld 5, 16(8)
    mtspr lpidr, 5
    isync
    slbia
    isync
    XO_VM_TLB
    ld 5, 8(8)
    mtspr hid6, 5
    sync
    isync
    mtlr 0
    blr
.size xo_vm_leave, .-xo_vm_leave

/* u32 xo_cpu_thread(void): 0 to 5. */
.globl xo_cpu_thread
.type xo_cpu_thread,@function
xo_cpu_thread:
    mfspr 3, 1023
    rldicl 3, 3, 0, 61
    blr
.size xo_cpu_thread, .-xo_cpu_thread

/* void xo_vm_setup(void), void xo_vm_restore(void): what xo_vm_enter and
 * xo_vm_leave do to the processor, without switching translation on or
 * off: for a thread that only translates while it runs a program without
 * rights (xo_user_call). */
.globl xo_vm_setup
.type xo_vm_setup,@function
xo_vm_setup:
    VM_KEPT_AREA
    mfspr 5, lpcr
    std 5, 0(8)
    mfspr 5, hid6
    std 5, 8(8)
    mfspr 5, lpidr
    std 5, 16(8)
    XO_VM_SLB
    XO_VM_TLB
    XO_VM_SOFT
    blr
.size xo_vm_setup, .-xo_vm_setup

.globl xo_vm_restore
.type xo_vm_restore,@function
xo_vm_restore:
    VM_KEPT_AREA
    ld 5, 0(8)
    mtspr lpcr, 5
    ld 5, 16(8)
    mtspr lpidr, 5
    isync
    slbia
    isync
    XO_VM_TLB
    ld 5, 8(8)
    mtspr hid6, 5
    sync
    isync
    blr
.size xo_vm_restore, .-xo_vm_restore

/* void xo_vm_drop(void) */
.globl xo_vm_drop
.type xo_vm_drop,@function
xo_vm_drop:
    sync                        /* The page table's change first. */
    XO_VM_TLB
    isync
    blr
.size xo_vm_drop, .-xo_vm_drop

/* ---- a program without rights (docs/PROTECTION.md, step 3) ----
 * The program runs in the processor's "problem state": it cannot touch the
 * machine state, the segments nor the translations, and reaches only what
 * its thread's table gives it. It asks the kernel with the "system call"
 * instruction, which brings the thread back here, with all rights and
 * without translation.
 *
 * r9/r4 = the calling thread's frame in xo_user_frames, 128 bytes a thread:
 *   0  the kernel's stack pointer while the program runs, else 0
 *   8  the kernel's machine state (64 bits)
 *  16  the request: its number, then six values (28 bytes)
 *  44  the program's r1, 48 its LR, 52 where it goes on, 56 its machine
 *      state (64 bits), 64 its r2, 68 its r13. */
/* V1.20.0: vector instructions, written as words (this file is assembled
 * without the vector unit's names; tests/test_v1200.py decodes each word).
 * VXOR_SELF reg: "vxor reg, reg, reg", the register made zero (AltiVec,
 * registers 0 to 31: opcode 4, extended opcode 1220). VXOR128_SELF reg:
 * the same for the registers 32 to 127 that only the Xenon has, in VMX128's
 * form: opcode 5, extended opcode 784 in the bits 0x3d0, each register
 * number split as libxenon's own assembler writes it (its patch to binutils,
 * toolchain/binutils-2.28-vmx128.diff): VD128's low five bits at 21 and two
 * high ones at 0x0c, VA128's at 16 and at 0x20 and 0x400, VB128's at 11 and
 * at 0x03. */
.macro VXOR_SELF reg
    .long 0x10000000 | ((\reg) << 21) | ((\reg) << 16) | ((\reg) << 11) | 0x4c4
.endm
.macro VXOR128_SELF reg
    .long 0x14000310 | (((\reg) & 0x1f) << 21) | (((\reg) & 0x60) >> 3) | (((\reg) & 0x1f) << 16) | (((\reg) & 0x40) << 4) | ((\reg) & 0x20) | (((\reg) & 0x1f) << 11) | (((\reg) & 0x60) >> 5)
.endm
/* Every vector register empty, and VSCR as Linux starts a thread: non-Java
 * mode (NJ, 0x00010000: very small numbers made zero, never an assist
 * interrupt), nothing saturated. The calling thread's vector unit is on. */
.macro VMX_EMPTY
    .irp reg, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
    VXOR_SELF \reg
    .endr
    .irp reg, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63
    VXOR128_SELF \reg
    .endr
    .irp reg, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95
    VXOR128_SELF \reg
    .endr
    .irp reg, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127
    VXOR128_SELF \reg
    .endr
    .long 0x1000038c | (0 << 21) | (1 << 16)                /* vspltisw 0, 1: each word 1 */
    .long 0x1000038c | (1 << 21) | (16 << 16)               /* vspltisw 1, -16: each word's low five bits 16 */
    .long 0x10000184 | (0 << 21) | (0 << 16) | (1 << 11)    /* vslw 0, 0, 1: each word 0x00010000 */
    .long 0x10000644 | (0 << 11)                            /* mtvscr 0: its last word */
    VXOR_SELF 0
    VXOR_SELF 1
.endm

.macro USER_FRAME register
    mfspr \register, 1023
    rldicl \register, \register, 0, 61
    sldi \register, \register, 7
    addis \register, \register, xo_user_frames@ha
    addi \register, \register, xo_user_frames@l
.endm

/* u32 xo_user_call(u32 entry, u32 stack_top, u32 vector): runs the program at `entry`
 * without rights, on the stack that ends at `stack_top` (both addresses of
 * its user pages; the caller has cleared the sixteen bytes below the top).
 * Called without translation, after xo_vm_setup, interrupts masked: that
 * is the state every request comes back to, so SRR0 and SRR1 are loaded
 * with interrupts masked there too. In problem state they are allowed,
 * whatever the state asked for: rfid sets that bit along with it. The
 * timer's entry (cpu.S) puts everything back, problem state included.
 * Returns what the program gave to xo_user_exit through the kernel.
 * V1.20.0: `vector` not 0, for a program that needs version 13 or more
 * (include/xo_app.h): the vector unit is its own, every register of it
 * empty when it starts. */
.globl xo_user_call
.type xo_user_call,@function
xo_user_call:
    mflr 0
    stw 0, 4(1)
    stwu 1, -96(1)
    stmw 14, 16(1)              /* r14..r31 at 16..87 */
    mfcr 0
    stw 0, 88(1)
    mr 10, 5                    /* `vector`: r5 is used below. */
    USER_FRAME 9
    stw 1, 0(9)
    mfmsr 5
    std 5, 8(9)
    ori 5, 5, 0x4030            /* "Problem state", and translation of instructions and data. */
    /* No vector instructions: their registers (128 on this processor) may
     * hold something of another program's or of the kernel's. One of them
     * is then a fault of the program's, at vector 0xF20. */
    lis 6, 0x0200
    andc 5, 5, 6
    cmplwi 10, 0
    beq 1f
    /* V1.20.0: but for a program that asked for them, every register
     * emptied first, the 128 and VSCR, with the vector unit on here. */
    or 5, 5, 6
    mfmsr 7
    or 7, 7, 6
    mtmsrd 7
    isync
    VMX_EMPTY
1:
    mtsrr1 5
    mtsrr0 3
    addi 1, 4, -16
    /* Nothing of the kernel, nor of the program before, is left in the
     * registers the program starts with: first the floating point ones. */
    lis 5, xo_user_zero@ha
    lfd 0, xo_user_zero@l(5)
    mtfsf 0xff, 0
    fmr 1, 0
    fmr 2, 0
    fmr 3, 0
    fmr 4, 0
    fmr 5, 0
    fmr 6, 0
    fmr 7, 0
    fmr 8, 0
    fmr 9, 0
    fmr 10, 0
    fmr 11, 0
    fmr 12, 0
    fmr 13, 0
    fmr 14, 0
    fmr 15, 0
    fmr 16, 0
    fmr 17, 0
    fmr 18, 0
    fmr 19, 0
    fmr 20, 0
    fmr 21, 0
    fmr 22, 0
    fmr 23, 0
    fmr 24, 0
    fmr 25, 0
    fmr 26, 0
    fmr 27, 0
    fmr 28, 0
    fmr 29, 0
    fmr 30, 0
    fmr 31, 0
    li 0, 0
    mtcrf 0xff, 0
    mtlr 0
    mtctr 0
    mtxer 0
    li 2, 0
    li 3, 0
    li 4, 0
    li 5, 0
    li 6, 0
    li 7, 0
    li 8, 0
    li 9, 0
    li 10, 0
    li 11, 0
    li 12, 0
    li 13, 0
    li 14, 0
    li 15, 0
    li 16, 0
    li 17, 0
    li 18, 0
    li 19, 0
    li 20, 0
    li 21, 0
    li 22, 0
    li 23, 0
    li 24, 0
    li 25, 0
    li 26, 0
    li 27, 0
    li 28, 0
    li 29, 0
    li 30, 0
    li 31, 0
    rfid
.size xo_user_call, .-xo_user_call

/* void xo_user_exit(u32 code): on the program's thread, from the kernel's
 * side of a request: the program is left for good and xo_user_call
 * returns `code`. Only while that thread's frame holds a stack. */
.globl xo_user_exit
.type xo_user_exit,@function
xo_user_exit:
    USER_FRAME 9
    ld 5, 8(9)
    mtmsrd 5                    /* The kernel's own machine state, as xo_user_call found it. */
    isync
    lwz 1, 0(9)
    li 0, 0
    stw 0, 0(9)
    lwz 0, 88(1)
    mtcr 0
    lmw 14, 16(1)
    addi 1, 1, 96
    lwz 0, 4(1)
    mtlr 0
    blr
.size xo_user_exit, .-xo_user_exit

/* Template for vector 0xC00, the system call, while a program without
 * rights runs: copied there by C, as the other stubs. */
.globl xo_user_stub
.type xo_user_stub,@object
xo_user_stub:
    mtspr 272, 3            /* SPRG0 = r3 */
    li 3, 0                 /* Patched: li r3, vector */
    ba xo_user_syscall
.size xo_user_stub, .-xo_user_stub

/* Entered in 64-bit real mode. A request is a function call for the
 * program: its number in r0, six values in r3 to r8, the answer in r3; the
 * registers a function may change may be changed, the others come back.
 * A system call that does not come from a program without rights, or on a
 * thread that runs none, is a fault like any other. */
.type xo_user_syscall,@function
xo_user_syscall:
    mtspr 273, 4            /* SPRG1 = r4 */
    mfsrr1 4
    andi. 4, 4, 0x4000
    beq 9f
    USER_FRAME 4
    lwz 3, 0(4)
    cmplwi 3, 0
    beq 9f
    stw 0, 16(4)
    mfspr 3, 272
    stw 3, 20(4)
    mfspr 3, 273
    stw 3, 24(4)
    stw 5, 28(4)
    stw 6, 32(4)
    stw 7, 36(4)
    stw 8, 40(4)
    stw 1, 44(4)
    mflr 3
    stw 3, 48(4)
    mfsrr0 3
    stw 3, 52(4)
    mfsrr1 3
    std 3, 56(4)
    stw 2, 64(4)
    stw 13, 68(4)
    /* The kernel's side: its stack, below what xo_user_call keeps there,
     * and its own machine state (32-bit, no translation). */
    lwz 3, 0(4)
    addi 1, 3, -64
    stw 3, 0(1)
    ld 5, 8(4)
    mtmsrd 5
    isync
    li 2, 0
    li 13, 0
    addi 3, 4, 16
    bl xo_user_service      /* u32 xo_user_service(u32 *request) */
    /* V1.20.0: the kernel's copies (vmx.S) change v0 to v7 on a thread
     * whose vector unit is on: emptied, so that nothing of what they
     * copied reaches the program. A call may change them (the vector
     * ABI's v0 to v19). The answer in r3 is kept. */
    mfmsr 5
    andis. 5, 5, 0x0200
    beq 3f
    .irp reg, 0, 1, 2, 3, 4, 5, 6, 7
    VXOR_SELF \reg
    .endr
3:
    USER_FRAME 4
    lwz 0, 48(4)
    mtlr 0
    lwz 1, 44(4)
    lwz 2, 64(4)
    lwz 13, 68(4)
    lwz 5, 52(4)
    mtsrr0 5
    ld 5, 56(4)
    mtsrr1 5
    /* Nothing of the kernel is left in the registers a call may change. */
    li 0, 0
    mtctr 0
    mtxer 0
    li 4, 0
    li 5, 0
    li 6, 0
    li 7, 0
    li 8, 0
    li 9, 0
    li 10, 0
    li 11, 0
    li 12, 0
    rfid
9:
    li 3, 0xC00
    mfspr 4, 273
    ba xo_exception_entry
.size xo_user_syscall, .-xo_user_syscall

/* u32 xo_vm_trial(u32 (*body)(void *), void *argument): step 1. Runs
 * body(argument) with translation on and returns what it returned, the
 * processor put back as it was. */
.globl xo_vm_trial
.type xo_vm_trial,@function
xo_vm_trial:
    mflr 0
    stw 0, 4(1)
    stwu 1, -32(1)
    stw 31, 28(1)
    stw 30, 24(1)
    mr 31, 3
    mr 30, 4
    bl xo_vm_enter
    mr 3, 30
    mtctr 31
    bctrl
    mr 31, 3
    bl xo_vm_leave
    mr 3, 31
    lwz 30, 24(1)
    lwz 31, 28(1)
    addi 1, 1, 32
    lwz 0, 4(1)
    mtlr 0
    blr
.size xo_vm_trial, .-xo_vm_trial
.section .rodata.vm,"a",@progbits
    .balign 8
xo_user_zero:
    .long 0, 0
.section .note.GNU-stack,"",@progbits
