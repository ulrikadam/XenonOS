/* XBOX.XOA (GPL-2.0): the trial programs' link (essais/xbe.py, program()): an image for an XBE at 0x00010000.
 * The XBE's headers take its first page (0x00010000-0x00010FFF: xbe.py checks that they fit), the code follows,
 * then the constants, the kernel thunk table, the data and the zeros, each on a page of its own. */
ENTRY(_start)
SECTIONS
{
    . = 0x00011000;
    .text : { *(.text.start) *(.text .text.*) }
    . = ALIGN(0x1000);
    .rdata : { *(.rodata .rodata.* .rdata .rdata.*) }
    . = ALIGN(0x1000);
    .kthunk : { KEEP(*(.kthunk)) }
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) }
    . = ALIGN(0x1000);
    .bss : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame_hdr) *(.debug*) *(.llvm_addrsig) *(.symtab_shndx) }
}
