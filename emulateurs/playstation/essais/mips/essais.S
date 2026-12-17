# PS1.XOA: the processor's trials, in its own language. Each trial is a function: it leaves its results in registers
# and ends by writing to the POST port (0x1F802041), where the emulator stops; essais/essai_cpu.py then reads the
# registers. The exception handler below is copied by the harness to 0x80000080.
        .set noreorder
        .set noat
        .text

# ---- the handler: counts in $k0... kept simple: CAUSE in $s5, EPC in $s6, BadVaddr in $s7, a count in $s4;
# then goes on after the instruction that trapped (two after it when it trapped in a branch's slot is the
# harness's business: here EPC + 4, or the address in $gp when $gp is not 0).
        .globl handler
handler:
        mfc0    $s5, $13
        mfc0    $s6, $14
        mfc0    $s7, $8
        addiu   $s4, $s4, 1
        andi    $k0, $s5, 0x7c
        bne     $k0, $zero, 2f              # not an interrupt
        nop
        lui     $k0, 0x1f80                 # an interrupt: acknowledged, and back to the instruction it came before
        sw      $zero, 0x1070($k0)
        jr      $s6
        .word   0x42000010                  # rfe (the assembler does not know it)
2:      beq     $gp, $zero, 1f
        nop
        jr      $gp
        .word   0x42000010                  # rfe (the assembler does not know it)
1:      addiu   $k0, $s6, 4
        jr      $k0
        .word   0x42000010                  # rfe (the assembler does not know it)
        .globl handler_end
handler_end:

        .macro DONE
        lui     $t9, 0x1f80
        sb      $zero, 0x2041($t9)
        nop
        nop
        .endm

# ---- arithmetic and logic ----
        .globl t_arith
t_arith:
        lui     $t0, 0x1234
        ori     $t0, $t0, 0x5678            # 0x12345678
        lui     $t1, 0xffff
        ori     $t1, $t1, 0xfff0            # -16
        addu    $v0, $t0, $t1               # 0x12345668
        subu    $v1, $t0, $t1               # 0x12345688
        and     $a0, $t0, $t1               # 0x12345670
        or      $a1, $t0, $t1               # 0xfffffff8
        xor     $a2, $t0, $t1               # 0xedcba988
        nor     $a3, $t0, $t1               # 0x00000007
        slt     $t2, $t1, $t0               # 1
        sltu    $t3, $t1, $t0               # 0
        sll     $t4, $t0, 4                 # 0x23456780
        srl     $t5, $t1, 4                 # 0x0fffffff
        sra     $t6, $t1, 4                 # 0xffffffff
        addiu   $t7, $zero, 5
        sllv    $s0, $t0, $t7               # 0x468acf00
        srav    $s1, $t1, $t7               # 0xffffffff
        srlv    $s2, $t1, $t7               # 0x07ffffff
        slti    $s3, $t1, -15               # 1
        sltiu   $t8, $t1, -15               # 1 (unsigned: 0xfffffff0 < 0xfffffff1)
        andi    $k0, $t0, 0xff0f            # 0x00005608
        xori    $k1, $t0, 0xffff            # 0x1234a987
        DONE

# ---- multiply and divide ----
        .globl t_muldiv
t_muldiv:
        lui     $t0, 0x8000                 # the most negative number
        addiu   $t1, $zero, -1
        mult    $t0, $t1                    # 0x00000000_80000000
        mfhi    $v0
        mflo    $v1
        multu   $t0, $t1                    # 0x7fffffff_80000000
        mfhi    $a0
        mflo    $a1
        div     $zero, $t0, $t1             # itself, remainder 0
        mflo    $a2
        mfhi    $a3
        addiu   $t2, $zero, 100
        .word   0x0140001a                  # div $t2, $zero: by zero: -1, remainder 100
        mflo    $t3
        mfhi    $t4
        addiu   $t2, $zero, -100
        .word   0x0140001a                  # div $t2, $zero: by zero, negative: 1, remainder -100
        mflo    $t5
        mfhi    $t6
        .word   0x0140001b                  # divu $t2, $zero: unsigned by zero: all ones, the dividend
        mflo    $t7
        mfhi    $s0
        addiu   $t2, $zero, -7
        addiu   $t8, $zero, 2
        div     $zero, $t2, $t8             # -3, remainder -1
        mflo    $s1
        mfhi    $s2
        divu    $zero, $t2, $t8             # 0x7ffffffc, remainder 1
        mflo    $s3
        mfhi    $k0
        DONE

# ---- a branch's slot, links ----
        .globl t_delay
t_delay:
        addiu   $v0, $zero, 0
        addiu   $v1, $zero, 0
        beq     $zero, $zero, 1f
        addiu   $v0, $v0, 1                 # the slot runs: 1
        addiu   $v0, $v0, 100               # skipped
1:      bne     $zero, $zero, 2f
        addiu   $v1, $v1, 1                 # a branch not taken: its slot runs all the same: 1
        addiu   $v1, $v1, 10                # and what follows too: 11
2:      jal     3f
        addiu   $a0, $zero, 7               # the slot of a call
back:   addiu   $a1, $a1, 1000              # where the call comes back (twice: once returned, once from below)
        bltzal  $zero, 4f                   # not taken, and yet it links
        nop
        addu    $a3, $ra, $zero             # its link
        DONE
3:      addu    $a2, $ra, $zero             # the link: the address of `back`
        jr      $ra
        addiu   $a0, $a0, 1                 # 8
4:      DONE

# ---- a load lands one instruction late ----
        .globl t_load
t_load:
        lui     $a0, 0x8008                 # a place in memory
        lui     $t0, 0xcafe
        ori     $t0, $t0, 0xbabe
        sw      $t0, 0($a0)
        lui     $t1, 0x1111
        sw      $t1, 4($a0)
        addiu   $v0, $zero, 5
        lw      $v0, 0($a0)
        addu    $v1, $v0, $zero             # still the old value: 5
        addu    $a1, $v0, $zero             # now the word: 0xcafebabe
        addiu   $a2, $zero, 9
        lw      $a2, 0($a0)
        lw      $a2, 4($a0)                 # a second load to the same register: the first never lands
        addu    $a3, $a2, $zero             # still 9
        addu    $t2, $a2, $zero             # 0x11110000
        addiu   $t3, $zero, 3
        lw      $t3, 0($a0)
        addiu   $t3, $zero, 77              # written by the next instruction: that write wins
        addu    $t4, $t3, $zero             # 77
        lb      $t5, 3($a0)                 # 0xca, as a signed byte
        lbu     $t6, 3($a0)
        lh      $t7, 0($a0)                 # 0xbabe, signed
        lhu     $s0, 0($a0)
        sb      $t0, 9($a0)                 # 0xbe at byte 1 of the word at 8
        sh      $t0, 10($a0)                # 0xbabe at bytes 2 and 3
        lw      $s1, 8($a0)
        nop
        DONE

# ---- words astride ----
        .globl t_astride
t_astride:
        lui     $a0, 0x8008
        lui     $t0, 0x4433
        ori     $t0, $t0, 0x2211
        sw      $t0, 0($a0)                 # bytes 11 22 33 44
        lui     $t1, 0x8877
        ori     $t1, $t1, 0x6655
        sw      $t1, 4($a0)                 # bytes 55 66 77 88
        lwr     $v0, 1($a0)                 # a word at byte 1: 0x55443322
        lwl     $v0, 4($a0)
        lui     $v1, 0xaabb
        ori     $v1, $v1, 0xccdd
        nop
        lwl     $v1, 1($a0)                 # the two low bytes of the word, into the high half: 0x2211ccdd
        lui     $a1, 0xaabb
        ori     $a1, $a1, 0xccdd
        nop
        lwr     $a1, 2($a0)                 # the two high bytes, into the low half: 0xaabb4433
        nop
        lui     $t2, 0xdead
        ori     $t2, $t2, 0xbeef
        sw      $zero, 16($a0)
        sw      $zero, 20($a0)
        swr     $t2, 17($a0)                # ef be ad at bytes 17 to 19
        swl     $t2, 20($a0)                # de at byte 20
        lw      $a2, 16($a0)                # 0xadbeef00
        lw      $a3, 20($a0)                # 0x000000de
        nop
        DONE

# ---- exceptions ----
        .globl t_trap
t_trap:
        addiu   $s4, $zero, 0
        addu    $gp, $zero, $zero
        lui     $t0, 0x7fff
        ori     $t0, $t0, 0xffff
        addiu   $v0, $zero, 1
        add     $v0, $t0, $t0               # overflow: $v0 keeps 1
        addu    $a0, $s5, $zero             # its cause (0x30)
        addu    $a1, $s6, $zero             # where
        addiu   $v1, $zero, 2
        addi    $v1, $t0, 1                 # overflow too
        lui     $t1, 0x8000
        sub     $t2, $t1, $t0               # and this one (the most negative minus a large positive)
        syscall
        addu    $a2, $s5, $zero             # 0x20
        break
        addu    $a3, $s5, $zero             # 0x24
        lui     $t3, 0x8008
        lw      $t4, 1($t3)                 # an address error on a read
        addu    $t5, $s5, $zero             # 0x10
        addu    $t6, $s7, $zero             # the address
        sw      $t4, 2($t3)                 # on a write
        addu    $t7, $s5, $zero             # 0x14
        lh      $t4, 1($t3)
        addu    $s0, $s5, $zero             # 0x10
        .word   0xfc000000                  # no such instruction
        addu    $s1, $s5, $zero             # 0x28
        mfc2    $t4, $0                     # the geometry engine, not allowed yet
        addu    $s2, $s5, $zero             # 0x2000002c
        la      $gp, 5f                     # where to go on after the next one (it traps in a slot)
        beq     $zero, $zero, 6f
        add     $t8, $t0, $t0               # an overflow in a branch's slot
6:      addiu   $k1, $zero, 123             # never run
5:      addu    $s3, $s5, $zero             # 0x80000030: in a slot
        addu    $k1, $s6, $zero             # the branch's address, not the slot's
        DONE

# ---- an interrupt: the harness asks for line 0 once this has set the masks ----
        .globl t_interrupt
t_interrupt:
        addiu   $s4, $zero, 0
        addu    $gp, $zero, $zero
        lui     $t0, 0x1f80
        addiu   $t1, $zero, 1
        sw      $t1, 0x1074($t0)            # line 0 let through
        addiu   $t2, $zero, 0x401
        mtc0    $t2, $12                    # interrupts on, the devices' line let through
        addiu   $v0, $zero, 0
1:      addiu   $v0, $v0, 1                 # waits for it (the harness asks at once: it comes within a few turns)
        beq     $s4, $zero, 1b
        nop
        sw      $zero, 0x1070($t0)          # acknowledged
        mfc0    $v1, $12                    # the status after the handler came back
        addu    $a0, $s5, $zero             # its cause: an interrupt (0), its line (0x400)
        DONE
