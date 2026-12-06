/* M130 (the user's decision): one line of the fuses, read as libxenon's
 * xenon_secotp_read_line reads it, a 64-bit load at 0x20020000 + line *
 * 0x200 in libxenon's map (kernel/backup.c, docs/SAUVEGARDE.md). Read only.
 * The way to the register is mmio.S's, copied here so that the small
 * loader, which carries mmio.S, stays as it is: with translation off,
 * MSR[SF] for the time of the load and 0x8000020000000000 | address;
 * with translation on, libxenon's own address (segment 2).
 *
 * void xo_fuse_line(u32 line, u32 out[2]): out[0] the high half, out[1]
 * the low half. line < 12: checked by the caller.
 */
.section .text.fuses,"ax",@progbits

.globl xo_fuse_line
.type xo_fuse_line,@function
xo_fuse_line:
    slwi 3, 3, 9
    addis 3, 3, 2               /* 0x20000 + line * 0x200 */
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
    oris 7, 7, 0x2000
9:
    sync
    ld 8, 0(7)
    eieio
    srdi 9, 8, 32
    mtmsrd 5
    isync
    stw 9, 0(4)
    stw 8, 4(4)
    li 8, 0                     /* Nothing of the line is left in a register. */
    li 9, 0
    blr
.size xo_fuse_line, .-xo_fuse_line
