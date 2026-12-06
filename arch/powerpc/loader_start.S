/* XenonOS's small loader (M118, loader/loader.c, docs/DEMARRAGE-SANS-XELL.md):
 * entered as XeLL enters a program, privileged 64-bit real mode, thread 0
 * at the entry and threads 1 to 5 at entry + 0x60, as the kernel itself
 * (arch/powerpc/start.S). Thread 0 runs the loader in 32-bit mode; the
 * others wait in loader_go's loop, 64-bit, touching one word, until the
 * loader publishes the kernel's entry: then each goes to entry + 0x60
 * with its PIR in r3, as libxenon's elf_run sends them (drivers/elf/
 * elf_run.S). Thread 0 goes to the entry last, in 64-bit real mode, r3 =
 * the device tree's address XeLL gave the loader, r4 = the entry, r5 = 0.
 * What elf_run sets on every thread before (SLBs, HID6's page sizes,
 * LPCR) XeLL has set already, and the loader changes none of it. */
.section .boot,"ax",@progbits
.balign 128
.globl _start
.type _start,@function
_start:
    b loader_primary
    .long 0x5f617267        /* "_arg", as the kernel's entry. */
    .space 0x58, 0
/* entry + 0x60 */
    b loader_secondary
    .balign 16
loader_primary:
    li 11, 0
    mtmsrd 11, 1            /* External and decrementer interrupts masked. */
    isync
    mfspr 5, 1023           /* PIR */
    cmpwi 5, 0
    bne loader_park
    mfmsr 11                /* As the kernel: 32-bit real mode for C. */
    rldicl 11, 11, 0, 1
    li 12, 0
    ori 12, 12, 0xc031
    andc 11, 11, 12
    oris 11, 11, 0x0200
    ori 11, 11, 0x2000
    mtsrr1 11
    lis 12, loader32@ha
    addi 12, 12, loader32@l
    mtsrr0 12
    rfid
loader32:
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
    lis 6, loader_tree@ha
    stw 3, loader_tree@l(6) /* XeLL's device tree, handed on as it came. */
    lis 1, __stack_top@ha
    addi 1, 1, __stack_top@l
    addi 1, 1, -16
    stw 0, 0(1)
    stw 0, 4(1)
    li 2, 0
    li 13, 0
    bl loader_main
    b loader_park
loader_secondary:
    li 11, 0
    mtmsrd 11, 1
    isync
    mfspr 30, 1023          /* PIR */
    lis 6, loader_go@ha
    addi 6, 6, loader_go@l
3:
    or 1, 1, 1              /* Low priority while waiting. */
    lwz 8, 0(6)
    cmpwi 8, 0
    beq 3b
    or 2, 2, 2              /* Normal priority again. */
    isync
    addi 8, 8, 0x60         /* The kernel's secondary entry. */
    mtctr 8
    mr 3, 30                /* As libxenon's elf_run: r3 = PIR, r4 = where it goes, r5 = 0. */
    mr 4, 8
    li 5, 0
    bctr
loader_park:
    li 11, 0
    mtmsrd 11, 1
    isync
4:
    b 4b
.size _start, .-_start

.text
/* void loader_jump(u32 entry): the others first, then thread 0, 64-bit. */
.globl loader_jump
.type loader_jump,@function
loader_jump:
    clrldi 31, 3, 32        /* The entry, nothing in the upper half. */
    sync
    lis 6, loader_go@ha
    addi 6, 6, loader_go@l
    stw 31, 0(6)
    dcbst 0, 6
    sync
    mfmsr 11
    li 12, 1
    rldicr 12, 12, 63, 0
    or 11, 11, 12           /* SF: 64-bit, as XeLL enters a program. */
    li 12, 0
    ori 12, 12, 0x8030      /* EE, IR, DR off: real mode, interrupts masked. */
    andc 11, 11, 12
    mtsrr1 11
    mtsrr0 31
    lis 6, loader_tree@ha   /* As libxenon's elf_run: r3 = the device tree, */
    lwz 3, loader_tree@l(6) /* r4 = the entry, r5 = 0. */
    mr 4, 31
    li 5, 0
    rfid
.size loader_jump, .-loader_jump

/* void loader_sync_code(u32 address, u32 bytes): the copied bytes written to
 * memory, then the instruction cache told to forget them. */
.globl loader_sync_code
.type loader_sync_code,@function
loader_sync_code:
    add 4, 3, 4
    clrrwi 3, 3, 7
    mr 5, 3
5:
    cmplw 5, 4
    bge 6f
    dcbst 0, 5
    addi 5, 5, 128
    b 5b
6:
    sync
    mr 5, 3
7:
    cmplw 5, 4
    bge 8f
    icbi 0, 5
    addi 5, 5, 128
    b 7b
8:
    sync
    isync
    blr
.size loader_sync_code, .-loader_sync_code

.data
.balign 128
.globl loader_go
loader_go:
    .long 0
    .space 124, 0
loader_tree:
    .long 0
.section .note.GNU-stack,"",@progbits
