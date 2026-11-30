/* Original XenonOS device-register access; see docs/USB.md.
 * C runs in 32-bit real mode and cannot form the 64-bit bus address, so each
 * access briefly sets MSR[SF], uses 0x8000020000000000 | address (bit 63
 * bypasses HRMOR, as in video_capture.S), then restores the caller's MSR.
 * Interrupts stay masked throughout. Registers are little-endian: byte-reversed
 * load/store, equivalent to libxenon read32/write32.
 */
.section .text.mmio,"ax",@progbits

.macro ENTER64
    mfmsr 5
    li 6, 1
    rldicr 6, 6, 63, 0
    or 6, 5, 6
    mtmsrd 6
    isync
    lis 7, 0x8000
    ori 7, 7, 0x0200
    sldi 7, 7, 32
    clrldi 3, 3, 32
    or 7, 7, 3
.endm
.macro LEAVE64
    mtmsrd 5
    isync
.endm

/* u32 xo_mmio_read32le(u32 bus_address) */
.globl xo_mmio_read32le
.type xo_mmio_read32le,@function
xo_mmio_read32le:
    ENTER64
    sync
    lwbrx 3, 0, 7
    eieio
    clrldi 3, 3, 32
    LEAVE64
    blr
.size xo_mmio_read32le, .-xo_mmio_read32le

/* void xo_mmio_write32le(u32 bus_address, u32 value) */
.globl xo_mmio_write32le
.type xo_mmio_write32le,@function
xo_mmio_write32le:
    ENTER64
    stwbrx 4, 0, 7
    eieio
    sync
    LEAVE64
    blr
.size xo_mmio_write32le, .-xo_mmio_write32le
/* Byte-wide registers and the data port of the disc drive (kernel/dvd.c):
 * four bytes in the order of the data stream, so no byte reversal.
 */
.globl xo_mmio_read8
.type xo_mmio_read8,@function
xo_mmio_read8:
    ENTER64
    sync
    lbzx 3, 0, 7
    eieio
    LEAVE64
    blr
.size xo_mmio_read8, .-xo_mmio_read8

.globl xo_mmio_write8
.type xo_mmio_write8,@function
xo_mmio_write8:
    ENTER64
    stbx 4, 0, 7
    eieio
    sync
    LEAVE64
    blr
.size xo_mmio_write8, .-xo_mmio_write8

.globl xo_mmio_read32be
.type xo_mmio_read32be,@function
xo_mmio_read32be:
    ENTER64
    sync
    lwzx 3, 0, 7
    eieio
    LEAVE64
    blr
.size xo_mmio_read32be, .-xo_mmio_read32be

.globl xo_mmio_write32be
.type xo_mmio_write32be,@function
xo_mmio_write32be:
    ENTER64
    stwx 4, 0, 7
    eieio
    sync
    LEAVE64
    blr
.size xo_mmio_write32be, .-xo_mmio_write32be

/* void xo_dma_flush_lines(u32 address, u32 bytes): both multiples of 128.
 * dcbf writes a modified line to RAM and drops it from the cache, so the
 * next read comes from RAM, where a USB controller may have written.
 */
.globl xo_dma_flush_lines
.type xo_dma_flush_lines,@function
xo_dma_flush_lines:
    cmpwi 4, 0
    beqlr
1:
    dcbf 0, 3
    addi 3, 3, 128
    addic. 4, 4, -128
    bgt 1b
    sync
    blr
.size xo_dma_flush_lines, .-xo_dma_flush_lines
.section .note.GNU-stack,"",@progbits
