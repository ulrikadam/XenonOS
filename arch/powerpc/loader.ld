/* XenonOS's small loader (M118): linked at 16 MiB, clear of the kernel's
 * window [0x00100000, 0x00400000) it fills, and of XeLL's own work above
 * 0x05FE0000 (docs/BOOT.md). Entered at its start like the kernel. */
OUTPUT_FORMAT(elf32-powerpc)
OUTPUT_ARCH(powerpc)
ENTRY(_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0x01000000;
    __loader_start = .;
    .boot : { KEEP(*(.boot)) } :text
    .text ALIGN(16) : { *(.text .text.*) } :text
    .rodata ALIGN(16) : { *(.rodata .rodata.*) } :text
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) } :data
    .forbidden : { *(.sdata* .sbss* .got* .plt* .toc* .opd*) } :data
    .bss (NOLOAD) : {
        . = ALIGN(128);
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } :data
    .stack (NOLOAD) : {
        . = ALIGN(16);
        . += 0x8000;
        __stack_top = .;
    } :data
    __loader_end = .;
}
/* V1.11.0: the 1080's survey is left at 0x010F0000 (include/xenos_init.h). */
ASSERT(__loader_end <= 0x010F0000, "the loader reaches the survey's place")
