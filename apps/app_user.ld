/* Link script for XenonOS programs without rights (docs/PROTECTION.md):
 * the same as app.ld, 0x30000000 higher. That is where the processor's
 * address translation shows such a program its 4 MiB; in memory they are
 * where every program's are.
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
    . = 0x30400000;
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
    ASSERT(__app_end <= 0x307f0000, "program too large for the 4 MiB area")
}
