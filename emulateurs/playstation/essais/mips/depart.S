# PS1.XOA: where the trials in C start and end.
        .set noreorder
        .text
        .globl done
done:   lui     $t9, 0x1f80                 # c_essai's four results are in $a0 to $a3 already
        sb      $zero, 0x2041($t9)
        nop
1:      b       1b
        nop
        .globl run_c
run_c:  jal     c_essai
        nop
        .globl run_vitesse
run_vitesse:
        jal     c_vitesse                   # its turns in $a0, set by the harness
        nop
        addu    $s0, $v0, $zero
        lui     $t9, 0x1f80
        sb      $zero, 0x2041($t9)
        nop
2:      b       2b
        nop
