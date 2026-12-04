/* Original XenonOS bootstrap; loader contract documented in docs/BOOT.md.
 * XeLL enters in privileged 64-bit real mode; C uses a 32-bit ABI.
 * Read-only video-register capture; no firmware calls or persistent writes.
 */
.section .boot,"ax",@progbits
.balign 128
.globl _start, _secondary_start, _argv_reserved, _primary_start
.type _start,@function
_start:
    b _primary_start
    .long 0x5f617267
_argv_reserved:
    .space 0x58, 0
/* XeLL releases the other five hardware threads at entry + 0x60. */
_secondary_start:
    b _secondary_entry
    .balign 16
_primary_start:
    /* Preserve loader arguments without using its stack. */
    mr 30, 3
    mr 31, 4
    li 11, 0
    mtmsrd 11, 1             /* Mask external/decrementer interrupts. */
    isync
    mfspr 5, 1023           /* PIR */
    cmpwi 5, 0
    bne _park

    bl xo_capture_video     /* Only here: 64-bit real mode on primary thread. */

    mfmsr 11
    rldicl 11, 11, 0, 1     /* Clear SF: 32-bit execution. */
    li 12, 0                /* Clear EE, PR, IR, DR, LE. */
    ori 12, 12, 0xc031
    andc 11, 11, 12
    oris 11, 11, 0x0200     /* Vectors and decimals available, as libxenon sets them. */
    ori 11, 11, 0x2000
    mtsrr1 11
    lis 12, _start32@ha
    addi 12, 12, _start32@l
    mtsrr0 12
    rfid

_start32:
    /* Only thread 0 can clear BSS or touch the stack. */
    lis 6, __bss_start@ha
    addi 6, 6, __bss_start@l
    lis 7, __bss_end@ha
    addi 7, 7, __bss_end@l
    li 0, 0
1:
    cmplw 6, 7
    bge 2f
    stb 0, 0(6)
    addi 6, 6, 1
    b 1b
2:
    lis 1, __stack_top@ha
    addi 1, 1, __stack_top@l
    addi 1, 1, -16
    stw 0, 0(1)
    stw 0, 4(1)
    li 2, 0
    li 13, 0
    mr 3, 30
    mr 4, 31
    mfspr 5, 1023
    bl kernel_main
    b _park

/* Threads 1 to 5 (docs/COEURS.md). XeLL may release them before thread 0 has
 * cleared BSS: they wait, touching nothing but one word of .data, until the
 * kernel opens the gate. Each then gets its own stack, outside BSS.
 */
_secondary_entry:
    li 11, 0
    mtmsrd 11, 1
    isync
    mfspr 30, 1023          /* PIR */
    cmplwi 30, 1
    blt _park
    cmplwi 30, 5
    bgt _park
    lis 6, xo_smp_gate@ha
    addi 6, 6, xo_smp_gate@l
    lis 7, 0x534d           /* "SMP!" */
    ori 7, 7, 0x5021
4:
    lwz 8, 0(6)
    cmplw 8, 7
    bne 4b

    mfmsr 11                /* Same transition as thread 0. */
    rldicl 11, 11, 0, 1
    li 12, 0
    ori 12, 12, 0xc031
    andc 11, 11, 12
    oris 11, 11, 0x0200
    ori 11, 11, 0x2000
    mtsrr1 11
    lis 12, _secondary32@ha
    addi 12, 12, _secondary32@l
    mtsrr0 12
    rfid

_secondary32:
    lis 1, __smp_stacks@ha
    addi 1, 1, __smp_stacks@l
    slwi 8, 30, 13          /* Thread n owns [base + (n-1) * 8 KiB, base + n * 8 KiB). */
    add 1, 1, 8
    addi 1, 1, -16
    li 0, 0
    stw 0, 0(1)
    stw 0, 4(1)
    li 2, 0
    li 13, 0
    mr 3, 30
    bl xo_smp_entry
    b _park

_park:
    li 11, 0
    mtmsrd 11, 1
    isync
3:
    b 3b
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
