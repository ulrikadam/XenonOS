/* Link script for XenonOS programs (.XOA). The image starts at XO_APP_BASE
 * with struct xo_app_header; the top 64 KiB of the 4 MiB area is the stack.
 */
OUTPUT_FORMAT(elf32-powerpc)
OUTPUT_ARCH(powerpc)
/* The loader uses the entry stored in the header, not the ELF entry field. */
ENTRY(xo_app_header)
PHDRS {
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0x00400000;
    .xo_header : { KEEP(*(.xo_header)) } :text
    .text ALIGN(16) : { *(.text .text.*) } :text
    .rodata ALIGN(16) : { *(.rodata .rodata.*) } :text
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) } :data
    .forbidden : { *(.sdata* .sbss* .got* .plt* .toc* .opd*) } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) . = ALIGN(16); } :data
    __app_end = .;
    /DISCARD/ : { *(.comment .note* .eh_frame* .llvm_addrsig) }
    ASSERT(SIZEOF(.xo_header) == 16, "exactly one XO_APP() per program")
    ASSERT(SIZEOF(.forbidden) == 0, "unsupported ABI section")
    ASSERT(__app_end <= 0x007f0000, "program too large for the 4 MiB area")
}
