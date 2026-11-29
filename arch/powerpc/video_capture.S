/* Called only by PIR 0, while still in XeLL's 64-bit real mode.
 * 0x200ec800000: PCI MMIO mapping in XeLL xenon.dts.
 * Bit 63 bypasses HRMOR relocation. Values are native big-endian, matching
 * libxenon xenos_read32/read32n; see docs/VIDEO.md and THIRD_PARTY.md.
 * There are no stores to GPU registers here: only reads and a RAM snapshot.
 */
.section .text.video_capture,"ax",@progbits
.globl xo_capture_video
.type xo_capture_video,@function
xo_capture_video:
    lis 12, 0x8000
    ori 12, 12, 0x0200
    sldi 12, 12, 32
    oris 12, 12, 0xec80
    ori 12, 12, 0x6100
    lis 11, xenonos_video_snapshot@ha
    addi 11, 11, xenonos_video_snapshot@l
    sync
.macro SNAP register_offset, destination_offset
    lwz 10, \register_offset(12)
    eieio
    stw 10, \destination_offset(11)
.endm
    SNAP 0x00, 0   /* enable */
    SNAP 0x04, 4   /* control */
    SNAP 0x10, 8   /* primary surface */
    SNAP 0x20, 12  /* pitch, in pixels */
    SNAP 0x24, 16  /* surface offset X */
    SNAP 0x28, 20  /* surface offset Y */
    SNAP 0x2c, 24  /* start X */
    SNAP 0x30, 28  /* start Y */
    SNAP 0x34, 32  /* end X (width when start X is 0) */
    SNAP 0x38, 36  /* end Y (height when start Y is 0) */
    sync
    blr
.size xo_capture_video, .-xo_capture_video

/* Flush 128-byte cache lines after all pixels have been written.
 * Validated framebuffer base and byte count are 128-byte aligned.
 */
.globl xo_flush_framebuffer
.type xo_flush_framebuffer,@function
xo_flush_framebuffer:
    cmpwi 4, 0
    beqlr
    sync
1:
    dcbst 0, 3
    addi 3, 3, 128
    addic. 4, 4, -128
    bgt 1b
    sync
    blr
.size xo_flush_framebuffer, .-xo_flush_framebuffer
.section .note.GNU-stack,"",@progbits
