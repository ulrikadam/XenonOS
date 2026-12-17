OUTPUT_FORMAT(elf32-powerpc)
OUTPUT_ARCH(powerpc)
ENTRY(_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0x00100000;
    __image_start = .;
    .boot : { KEEP(*(.boot)) } :text
    .text ALIGN(16) : { *(.text .text.*) } :text
    .rodata ALIGN(16) : { *(.rodata .rodata.*) } :text
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) } :data
    .forbidden : { *(.sdata* .sbss* .got* .plt* .toc* .opd*) } :data
    .bss (NOLOAD) : {
        . = ALIGN(128);
        __bss_start = .;
        KEEP(*(.bss.mailbox))
        /* V1.80.0: the sound's buffer and its table where every kernel heard on the console had them, 0x600 into a
         * page (kernel/sound.c, tests/test_v1620.py): what comes before them in the BSS no longer moves them. */
        . = ALIGN(0x1000);
        . += 0x600;
        KEEP(*(.bss.sound_buffer))
        KEEP(*(.bss.sound_table))
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } :data
    .stack (NOLOAD) : {
        . = ALIGN(16);
        __stack_bottom = .;
        . += 0x10000;       /* V1.42.0: 64 KiB (16 until then, nearly all used at the deepest); include/stack.h. */
        __stack_top = .;
        /* Five stacks of 8 KiB for threads 1 to 5; not part of BSS. */
        __smp_stacks = .;
        . += 0xa000;
        __smp_stacks_end = .;
    } :data
    /* The rest of the kernel's window, up to the programs' area: part of the
     * image, so that XeLL clears it as it clears BSS, and shrinking as the
     * kernel grows. XO_KERNEL_END in include/zones.h, scripts/verify_elf.py. */
    .reserve ALIGN(128) (NOLOAD) : {
        __reserve_start = .;
        . += 0x00400000 - ADDR(.reserve);
        __reserve_end = .;
    } :data
    __image_end = .;
    /DISCARD/ : { *(.comment .note* .eh_frame* .llvm_addrsig) }
    ASSERT(_start == 0x00100000, "entry moved")
    ASSERT(_argv_reserved == _start + 8, "XeLL argv reservation moved")
    ASSERT(_secondary_start == _start + 0x60, "XeLL secondary entry moved")
    ASSERT(SIZEOF(.forbidden) == 0, "unsupported ABI section")
    ASSERT(__smp_stacks_end < 0x003f0000, "less than 64 KiB left in the kernel's window")
    ASSERT(__image_end == 0x00400000, "the image must fill the kernel's window")
}
