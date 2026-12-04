/* Written by scripts/vm_from_libxenon.py: never by hand.
 * libxenon's own lines (startup/xenon/startup_from_xell.S, drivers/ppc/except.S), under a BSD
 * licence, as assembler macros. Each line stands twice: as libxenon wrote it, in a remark, and
 * as the assembler is given it, without its trailing remark. The lines that name its tables
 * differ on purpose; "tlbiel" is given as the word it stands for; the lines of its DEBUG
 * blocks are left out. SHA-256 of libxenon's lines: 595d3c4719515cbb43b6b130cb63515cdb2a1425f860908671e661ec20005725 */
#define PpeTlbIndex 947
#define PpeTlbIndexHint 946
#define PpeTlbRpn 949
#define PpeTlbVpn 948
#define hid6 1017
#define lpcr 318
#define lpidr 319
#define PAGE_BITS 12

.macro XO_VM_SLB
/* ( setup SLB identity mapping, N=0, LP=1 ) */
		/* setup SLB identity mapping, N=0, LP=1 */
/* isync */
	isync
/* slbia */
	slbia
/* isync */
	isync
/* ( set page size: 64K for both ) */
		/* set page size: 64K for both */
/* mfspr %r3, hid6 */
	mfspr %r3, hid6
/* li %r4, 0xF */
	li %r4, 0xF
/* sldi %r4, %r4, 44 */
	sldi %r4, %r4, 44
/* andc %r3, %r3, %r4 */
	andc %r3, %r3, %r4
/* li %r4, 0xa */
	li %r4, 0xa
/* sldi %r4, %r4, 44 */
	sldi %r4, %r4, 44
/* or %r3, %r3, %r4 */
	or %r3, %r3, %r4
/* mtspr  hid6, %r3 */
	mtspr  hid6, %r3
/* li %r3, 0x10 */
	li %r3, 0x10
/* mtctr %r3 */
	mtctr %r3
/* li %r4,  0x100 // rs */
	li %r4,  0x100
/* lis %r5, 0x0800 // rb (valid) */
	lis %r5, 0x0800
/* lis %r6, 0x1000 // ESID increase */
	lis %r6, 0x1000
/* ori %r6, %r6, 1 // index */
	ori %r6, %r6, 1
/* li %r7, 0x1000 */
	li %r7, 0x1000
/* 1: */
1:
/* slbmte %r4, %r5 */
	slbmte %r4, %r5
/* add %r5, %r5, %r6 */
	add %r5, %r5, %r6
/* add %r4, %r4, %r7 */
	add %r4, %r4, %r7
/* bdnz+ 1b */
	bdnz+ 1b
.endm

.macro XO_VM_TLB
/* ( invalidate all TLBs ) */
		/* invalidate all TLBs */
/* li      %r3, 0xC00 */
	li      %r3, 0xC00
/* li      %r4, 0x100 */
	li      %r4, 0x100
/* mtctr   %r4 */
	mtctr   %r4
/* 1: */
1:
/* tlbiel  %r3, 0 */
	.long 0x7c001a24
/* addi    %r3, %r3, 0x1000 */
	addi    %r3, %r3, 0x1000
/* bdnz+ 1b */
	bdnz+ 1b
/* eieio */
	eieio
/* ptesync */
	ptesync
/* li      %r3, 0x3FF */
	li      %r3, 0x3FF
/* rldicr  %r3, %r3, 32,31 */
	rldicr  %r3, %r3, 32,31
/* tlbiel  %r3, 1 */
	.long 0x7c201a24
/* eieio */
	eieio
/* ptesync */
	ptesync
.endm

.macro XO_VM_SOFT
/* li %r3, 0 */
	li %r3, 0
/* mtspr lpidr, %r3 */
	mtspr lpidr, %r3
/* mfspr %r5, lpcr */
	mfspr %r5, lpcr
/* ori %r5, %r5, 0x402 // software tlb reload + force RMCI */
	ori %r5, %r5, 0x402
/* mtspr lpcr, %r5 */
	mtspr lpcr, %r5
.endm

.macro XO_VM_CODE
/* mfsrr0 %r3 // get faulting address */
	mfsrr0 %r3
/* rldicl %r4, %r3, 36, 60 // extract high nibble */
	rldicl %r4, %r3, 36, 60
/* sldi %r4, %r4, 2 */
	sldi %r4, %r4, 2
/* addis %r4, %r4, pagetable@ha - 0x80000000 */
	mfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 6; add %r4, %r4, %r5; addis %r4, %r4, xo_vm_tables@ha
/* lwz %r4, pagetable@l(%r4) */
	lwz %r4, xo_vm_tables@l(%r4)
/* cmpldi %r4, 0 */
	cmpldi %r4, 0
/* beq page_fault */
	beq page_fault
/* rldicl %r3, %r3, 0, 36 // extract rest of addr */
	rldicl %r3, %r3, 0, 36
/* rldicr %r5, %r4, 10, 40 */
	rldicr %r5, %r4, 10, 40
/* rldicl %r6, %r4, 0, 50 */
	rldicl %r6, %r4, 0, 50
/* or %r3, %r3, %r5 */
	or %r3, %r3, %r5
/* // r3 now contains the phys addr */

/* mfspr %r4, PpeTlbIndexHint */
	mfspr %r4, PpeTlbIndexHint
/* rldicl %r2, %r3, 64-PAGE_BITS, 64-PAGE_BITS-1 // page nr */
	rldicl %r2, %r3, 64-PAGE_BITS, 64-PAGE_BITS-1
/* rldicr %r2, %r2, 0, 47 // round down to 64K */
	rldicr %r2, %r2, 0, 47
/* rldimi  %r4, %r2, 63-26, 16 //  put into bits 16..26 */
	rldimi  %r4, %r2, 63-26, 16
/* mr %r15, %r4 */
	mr %r15, %r4
/* // 00001120_00000898 */

/* mtspr PpeTlbIndex, %r15 */
	mtspr PpeTlbIndex, %r15
/* ( ARPN ) */
		/* ARPN */
/* rldicr %r2, %r3, 0, 47 // round down to 64K */
	rldicr %r2, %r3, 0, 47
/* or %r2, %r2, %r6 */
	or %r2, %r2, %r6
/* mfsrr0 %r15 */
	mfsrr0 %r15
/* ///	mr %r15, %r3 */

/* mtspr PpeTlbRpn, %r2 */
	mtspr PpeTlbRpn, %r2
/* rldicr %r2, %r15, 60 - PAGE_BITS, 56 // AVPN */
	rldicr %r2, %r15, 60 - PAGE_BITS, 56
/* rldicl %r2, %r2, 0, 20 // whatever */
	rldicl %r2, %r2, 0, 20
/* ori %r2, %r2, 5 // set valid */
	ori %r2, %r2, 5
/* // 00000000_00004481 */

/* mtspr PpeTlbVpn, %r2 */
	mtspr PpeTlbVpn, %r2
/* b except_return */
	b except_return
.endm

.macro XO_VM_DATA
/* mfdar %r3 // get faulting address */
	mfdar %r3
/* rldicl %r4, %r3, 36, 60 // extract high nibble (right aligned) */
	rldicl %r4, %r3, 36, 60
/* sldi %r4, %r4, 2 ( address pagetable ) */
	sldi %r4, %r4, 2 /* address pagetable */
/* addis %r4, %r4, pagetable@h - 0x80000000 */
	mfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 6; add %r4, %r4, %r5; addis %r4, %r4, xo_vm_tables@ha
/* lwz %r4, pagetable@l(%r4) ( load physical addr & attribs ) */
	lwz %r4, xo_vm_tables@l(%r4)
/* cmpldi %r4, 0 */
	cmpldi %r4, 0
/* beq page_fault */
	beq page_fault
/* cmpwi %r4, -1 */
	cmpwi %r4, -1
/* beq user_page_handler */
	beq user_page_handler
/* rldicl %r3, %r3, 0, 36  // &0x0FFFFFFF */
	rldicl %r3, %r3, 0, 36
/* rldicr %r5, %r4, 10, 40 // shift left addr << 10 */
	rldicr %r5, %r4, 10, 40
/* rldicl %r6, %r4, 0, 50  // leave lower 14 bits of RPN */
	rldicl %r6, %r4, 0, 50
/* or %r3, %r3, %r5        //r3 now contains the phys addr */
	or %r3, %r3, %r5
/* mfspr %r4, PpeTlbIndexHint */
	mfspr %r4, PpeTlbIndexHint
/* rldicl %r2, %r3, 64-PAGE_BITS, 64-PAGE_BITS // page nr */
	rldicl %r2, %r3, 64-PAGE_BITS, 64-PAGE_BITS
/* rldicr %r2, %r2, 0, 47 // round down to 64K */
	rldicr %r2, %r2, 0, 47
/* rldimi  %r4, %r2, 63-26, 16 //  put into bits 16..26 */
	rldimi  %r4, %r2, 63-26, 16
/* mr %r15, %r4  ( page number ) */
	mr %r15, %r4  /* page number */
/* // 00001120_00000898 */

/* mtspr PpeTlbIndex, %r15 */
	mtspr PpeTlbIndex, %r15
/* ( ARPN ) */
		/* ARPN */
/* rldicr %r2, %r3, 0, 47 // round down to 64K */
	rldicr %r2, %r3, 0, 47
/* or %r2, %r2, %r6 ( OR in page attributes ) */
	or %r2, %r2, %r6 /* OR in page attributes */
/* mfdar %r15 */
	mfdar %r15
/* ///	mr %r15, %r3 */

/* mtspr PpeTlbRpn, %r2 */
	mtspr PpeTlbRpn, %r2
/* ( calculate VPN ) */
			/* calculate VPN */
/* rldicr %r2, %r15, 60 - PAGE_BITS, 56 // AVPN */
	rldicr %r2, %r15, 60 - PAGE_BITS, 56
/* rldicl %r2, %r2, 0, 20 // whatever */
	rldicl %r2, %r2, 0, 20
/* ori %r2, %r2, 5 // set V|L  (valid, large) */
	ori %r2, %r2, 5
/* // 00000000_00004481 */

/* mtspr PpeTlbVpn, %r2 */
	mtspr PpeTlbVpn, %r2
/* b except_return */
	b except_return
.endm

.macro XO_VM_USER
/* mr %r15, %r3 */
	mr %r15, %r3
/* rldicl %r4,%r15,48,49 // calc idx in userpagetable */
	rldicl %r4,%r15,48,49
/* subi %r4,%r4,0x3000 */
    subi %r4,%r4,0x3000
/* sldi %r4,%r4,2 */
	sldi %r4,%r4,2
/* addis %r4, %r4, userpagetable@ha - 0x80000000 */
	mfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 2; addis %r5, %r5, xo_vm_program@ha; lwz %r5, xo_vm_program@l(%r5); rldicl %r5, %r5, 0, 63; sldi %r5, %r5, 14; add %r4, %r4, %r5; addis %r4, %r4, xo_vm_user_pages@ha
/* lwz %r4, userpagetable@l(%r4) */
	lwz %r4, xo_vm_user_pages@l(%r4)
/* mfdsisr %r6 */
	mfdsisr %r6
/* rldicl %r6,%r6,39,63 */
	rldicl %r6,%r6,39,63
/* ( no mapping -> segfault ) */
		/* no mapping -> segfault */
/* cmplwi %r4,0 */
	cmplwi %r4,0
/* beq user_segfault_handler */
	beq user_segfault_handler
/* ( if write in read only page, segfault too ) */
		/* if write in read only page, segfault too */
/* rldicl %r5,%r4,0,62 */
	rldicl %r5,%r4,0,62
/* cmplwi %r5,3 */
	cmplwi %r5,3
/* bne 1f */
	bne 1f
/* cmplwi %r6,1 */
	cmplwi %r6,1
/* bne 1f */
	bne 1f
/* b user_segfault_handler */
	b user_segfault_handler
/* 1: */
1:
/* rldicr %r5, %r4, 0, 50 */
	rldicr %r5, %r4, 0, 50  
/* rldicl %r6, %r4, 0, 50  // leave lower 14 bits of RPN */
	rldicl %r6, %r4, 0, 50
/* mfspr %r4, PpeTlbIndexHint */
	mfspr %r4, PpeTlbIndexHint
/* ( index + LVPN ) */
		/* index + LVPN */
/* srdi %r2,%r15,12 */
	srdi %r2,%r15,12
/* andi. %r2,%r2,0x7ff */
	andi. %r2,%r2,0x7ff
/* rldimi  %r4, %r2, 63-26, 16 //  put into bits 16..26 */
	rldimi  %r4, %r2, 63-26, 16
/* mtspr PpeTlbIndex, %r4 */
	mtspr PpeTlbIndex, %r4
/* ( ARPN ) */
		/* ARPN */
/* rldicr %r2, %r5, 0, 47 // round down to 64K */
	rldicr %r2, %r5, 0, 47
/* or %r2, %r2, %r6 ( OR in page attributes ) */
	or %r2, %r2, %r6 /* OR in page attributes */
/* mtspr PpeTlbRpn, %r2 */
	mtspr PpeTlbRpn, %r2
/* ( calculate AVPN ) */
		/* calculate AVPN */
/* srdi %r2,%r15,12-7+11 */
	srdi %r2,%r15,12-7+11
/* rldicl %r3,%r3,0,56 */
	rldicl %r3,%r3,0,56
/* ori %r2, %r2, 5 // set V|L  (valid, large) */
	ori %r2, %r2, 5
/* mtspr PpeTlbVpn, %r2 */
	mtspr PpeTlbVpn, %r2
/* b except_return */
	b except_return
.endm
