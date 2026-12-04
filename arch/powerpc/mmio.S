/* Original XenonOS device-register access; see docs/USB.md.
 * C runs in 32-bit real mode and cannot form the 64-bit bus address, so each
 * access briefly sets MSR[SF], uses 0x8000020000000000 | address (bit 63
 * bypasses HRMOR, as in video_capture.S), then restores the caller's MSR.
 * A timer interrupt may fall in the middle: it puts every register back whole
 * (arch/powerpc/cpu.S). Registers are little-endian: byte-reversed
 * load/store, equivalent to libxenon read32/write32.
 *
 * With address translation on (docs/PROTECTION.md, step 2) none of that is
 * needed nor possible: the table of segments maps the devices where
 * libxenon maps them, and the access is libxenon's own, a plain 32-bit
 * address. The devices of the bus keep their address (0xD0000000 and
 * above); the processor's own registers, which have addresses below
 * 256 MiB here, are in segment 2, as in libxenon (0x20000000 | address).
 */
.section .text.mmio,"ax",@progbits

.macro ENTER64
    mfmsr 5
    andi. 6, 5, 0x10            /* "Data relocate": translation is on. */
    bne 8f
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
    b 9f
8:
    clrldi 7, 3, 32
    srwi. 6, 7, 28
    bne 9f
    oris 7, 7, 0x2000
9:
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

/* void xo_mmio_write64be(u32 bus_address, u32 high, u32 low): a register
 * 64 bits wide, as the processor's interrupt controller has them. */
.globl xo_mmio_write64be
.type xo_mmio_write64be,@function
xo_mmio_write64be:
    mr 8, 4
    mr 9, 5
    ENTER64
    sldi 8, 8, 32
    clrldi 9, 9, 32
    or 8, 8, 9
    std 8, 0(7)
    eieio
    sync
    LEAVE64
    blr
.size xo_mmio_write64be, .-xo_mmio_write64be

/* u32 xo_mmio_read64be_low(u32 bus_address): the low half of a register 64
 * bits wide, read whole as XeLL reads the interrupt controller's. */
.globl xo_mmio_read64be_low
.type xo_mmio_read64be_low,@function
xo_mmio_read64be_low:
    ENTER64
    sync
    ld 3, 0(7)
    eieio
    clrldi 3, 3, 32
    LEAVE64
    blr
.size xo_mmio_read64be_low, .-xo_mmio_read64be_low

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
