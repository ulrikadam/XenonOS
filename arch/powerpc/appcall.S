/* Original XenonOS program call; see docs/PROGRAMMES.md.
 * A program runs on its own stack. Everything the 32-bit ABI lets a callee
 * keep (r14-r31, CR, LR, r1) is saved first, so the kernel can also take
 * control back from the middle of a program (xo_app_abort) and continue as
 * if the program had returned.
 */
.section .text.app,"ax",@progbits

/* u32 xo_app_call(u32 entry, const void *api, u32 stack_top)
 * stack_top must be 16-byte aligned. Returns the program's return value,
 * or the code given to xo_app_abort. */
.globl xo_app_call
.type xo_app_call,@function
xo_app_call:
    mflr 0
    stw 0, 4(1)
    stwu 1, -96(1)
    stmw 14, 16(1)              /* r14..r31 at 16..87 */
    mfcr 0
    stw 0, 88(1)
    lis 9, xo_app_saved_stack@ha
    stw 1, xo_app_saved_stack@l(9)
    mtctr 3
    mr 3, 4
    addi 1, 5, -16
    li 0, 0
    stw 0, 0(1)                 /* End of the program's stack chain. */
    stw 0, 4(1)
    bctrl
.globl xo_app_resume
xo_app_resume:
    lis 9, xo_app_saved_stack@ha
    lwz 1, xo_app_saved_stack@l(9)
    li 0, 0
    stw 0, xo_app_saved_stack@l(9)
    lwz 0, 88(1)
    mtcr 0
    lmw 14, 16(1)
    addi 1, 1, 96
    lwz 0, 4(1)
    mtlr 0
    blr
.size xo_app_call, .-xo_app_call

/* void xo_app_abort(u32 code): leaves the running program at once.
 * Must only be called while xo_app_saved_stack is not zero. */
.globl xo_app_abort
.type xo_app_abort,@function
xo_app_abort:
    b xo_app_resume
.size xo_app_abort, .-xo_app_abort
.section .note.GNU-stack,"",@progbits
