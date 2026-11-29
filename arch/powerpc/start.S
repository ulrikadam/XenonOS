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
    b _park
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
    lis 12, 0x0200          /* Clear vector, FP, EE, PR, IR, DR, LE. */
    ori 12, 12, 0xe031
    andc 11, 11, 12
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

_park:
    li 11, 0
    mtmsrd 11, 1
    isync
3:
    b 3b
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
