#ifndef XENONOS_VM_H
#define XENONOS_VM_H
#include "xenonos.h"
#include "xo_app.h"

/* Address translation (docs/PROTECTION.md). The kernel runs without it:
 * every address is the memory's own. Protecting the kernel from a program
 * needs it switched on. Step 1 is a trial: on for the time of one small
 * routine on thread 0, then off again.
 *
 * The way to switch it on is libxenon's (startup/xenon/startup_from_xell.S
 * and drivers/ppc/except.S, under a BSD licence), whose lines are carried
 * unchanged in arch/powerpc/vm_libxenon.inc: sixteen segments of 256 MiB,
 * large pages of 64 KiB, and translations loaded by the kernel itself each
 * time the processor misses one ("software tlb reload"), from a table of
 * sixteen words, one for each segment.
 */
#define XO_VM_SEGMENTS 16u
/* The three values loaded into the processor for one translation, each two words, high then low. */
struct xo_vm_load {
    u32 index[2], rpn[2], vpn[2];
};
#define XO_VM_CACHED 0x190u             /* libxenon's VM_WIMG_CACHED: ordinary memory. */
#define XO_VM_GUARDED 0x1b8u            /* libxenon's VM_WIMG_GUARDED: devices. */
#define XO_VM_THREADS 8u                /* Scratch is sized for this many. */
/* One word for each 256 MiB of addresses: 0, nothing there (a fault);
 * 0xffffffff, libxenon's "user pages" (below); else where that segment is
 * in memory, divided by 1024, and its flags. Each thread has its own
 * table, read by the reload code in arch/powerpc/vm_entry.S: the kernel's
 * (xo_vm_table, copied by xo_vm_kernel_table), or a program's without
 * rights (xo_vm_user_table). A thread whose table was never set reaches
 * nothing. */
extern const u32 xo_vm_table[XO_VM_SEGMENTS];
extern u32 xo_vm_tables[XO_VM_THREADS][XO_VM_SEGMENTS];
void xo_vm_kernel_table(u32 thread);
/* The table of a program's thread, and which program it is, so that the
 * reload code looks in that program's pages. A program that does not
 * exist: the thread reaches nothing. */
void xo_vm_user_table(u32 thread, u32 program);
extern volatile u32 xo_vm_program[XO_VM_THREADS];

/* libxenon's user pages (step 3). libxenon has them from 0x30000000 to
 * 0x7fffffff; the kernel gives a program's thread only the first of those
 * five segments, which keeps the table of pages small. One word for each
 * page of 64 KiB: 0, nothing there; else where the page is
 * in memory and its flags (XO_VM_CACHED to read and write, with
 * XO_VM_READ_ONLY to read only). Each program has a table of its own, and
 * a page of the memory is never in two of them.
 * A program without rights is linked at XO_VM_USER_BASE + XO_APP_BASE and
 * given its own 4 MiB there, and the memory it was lent (include/user.h). */
#define XO_VM_USER_BASE 0x30000000u
#define XO_VM_USER_END 0x40000000u
#define XO_VM_USER_PAGE 0x10000u
#define XO_VM_USER_PAGES ((XO_VM_USER_END - XO_VM_USER_BASE) / XO_VM_USER_PAGE)
#define XO_VM_READ_ONLY 3u              /* libxenon's VM_WIMG_MODIFIER_READ_ONLY. */
extern u32 xo_vm_user_pages[XO_PROGRAMS][XO_VM_USER_PAGES];
/* As libxenon's vm_create_user_mapping and vm_destroy_user_mapping, without
 * their dropping of what the processor remembers (the thread drops all of
 * it when it starts and when it ends). 0 when done; 1, changing nothing,
 * for a range that is not whole pages of the user area or of the memory,
 * for memory that another program has, or for no such program. */
u32 xo_vm_user_map(u32 program, u32 address, u32 memory, u32 bytes, u32 flags);
u32 xo_vm_user_unmap(u32 program, u32 address, u32 bytes);
void xo_vm_user_clear(u32 program);
/* What the reload code loads for a missed address of the user pages;
 * `store`: the miss was a store. 0 for a fault. */
u32 xo_vm_user_entry(u32 program, u32 address, u32 store, const u32 *hint, struct xo_vm_load *out);

/* What the reload code loads into the processor for a missed address: the
 * same arithmetic as libxenon's lines, stated in C to be shown and tested.
 * `hint` is what the processor proposes (its register PpeTlbIndexHint).
 * Each value is two words, high then low. Returns 0 for an address the
 * table does not map: nothing is to be loaded, it is a fault. */
u32 xo_vm_entry(const u32 *table, u32 address, const u32 *hint, struct xo_vm_load *out);

/* The routine of the trial: reads a few words here and there, writes and
 * reads back a pattern across several pages, and returns a sum of it all.
 * Run once without translation and once with it, it must return the same
 * sum: every address then led to the same memory. */
#define XO_VM_PLACES 8u
struct xo_vm_walk {
    u32 places;
    const volatile u32 *read[XO_VM_PLACES];     /* Four words are read at each. */
    volatile u32 *scratch;                      /* Written, then read back. */
    u32 scratch_words, stride_words;            /* One word every `stride_words`. */
};
u32 xo_vm_walk(void *walk);

/* arch/powerpc/vm_entry.S. The caller has masked interrupts and put
 * xo_vm_stub at vectors 0x300 and 0x400.
 * xo_vm_trial (step 1) runs body(argument) with translation on and returns
 * what it returned; everything it changes in the processor is put back.
 * xo_vm_enter (step 2) switches translation on for the calling thread,
 * which goes on translated; xo_vm_leave switches it off and puts the
 * processor back as xo_vm_enter found it. */
u32 xo_vm_trial(u32 (*body)(void *), void *argument);
void xo_vm_enter(void);
void xo_vm_leave(void);
extern const u32 xo_vm_stub[3];
/* The reload code's scratch, for each thread; its last four words: */
extern u32 xo_vm_save[XO_VM_THREADS][16];
#define XO_VM_CODE_MISSES 12u           /* Translations loaded for instructions, */
#define XO_VM_DATA_MISSES 13u           /* and for data. */
#define XO_VM_LIMIT 14u                 /* More recent misses than this is a fault: 0 lets none through. */
#define XO_VM_RECENT 15u                /* Misses since the kernel last put 0 here. */
extern u32 xo_vm_kept[XO_VM_THREADS][8];

/* ---- a program without rights (step 3), arch/powerpc/vm_entry.S ----
 * xo_vm_setup and xo_vm_restore: the processor made ready for translation
 * on the calling thread, and put back, without switching it on.
 * xo_user_call runs a program in "problem state" with translation on, on
 * the calling thread, whose table must be a program's; it returns what the
 * kernel gives xo_user_exit while it serves one of the program's requests.
 * A request comes in through vector 0xC00 (xo_user_stub) and is handed to
 * xo_user_service, in kernel/main.c: request[0] is its number, the six
 * values follow; what it returns is the program's answer. */
u32 xo_cpu_thread(void);                /* The calling thread's number. */
void xo_vm_setup(void);
void xo_vm_restore(void);
/* Every translation the calling thread's core remembers is dropped: after
 * a page was taken back from the program, before it serves anything else. */
void xo_vm_drop(void);
/* Step 4: a fault of the program (arch/powerpc/vectors.S) ends it as
 * xo_user_exit(XO_USER_FAULT) would, and leaves in the thread's frame, at
 * these words, what happened. */
#define XO_USER_FAULT 0xfffffffcu
#define XO_USER_INTERRUPTED 0xfffffffau /* Ended by an interrupt nobody expected. */
#define XO_USER_FRAME_STATE 2u          /* Words 2 and 3 of the frame: the kernel's machine state. */
#define XO_USER_FAULT_VECTOR 18u        /* The exception: 0x300 data, 0x400 instruction, 0x700 program... */
#define XO_USER_FAULT_AT 19u            /* The instruction's address. */
#define XO_USER_FAULT_ADDRESS 20u       /* The address it wanted, for 0x300. */
#define XO_USER_FAULT_DSISR 21u         /* 0x02000000 in it: a store. */
#define XO_USER_FAULT_STATE 22u         /* 0x00040000 in it, for 0x700: an instruction kept for the kernel. */
/* V1.20.0: `vector` not 0, the program has the vector unit, its registers
 * emptied when it starts (include/xo_app.h, version 13). */
u32 xo_user_call(u32 entry, u32 stack_top, u32 vector);
void xo_user_exit(u32 code);
u32 xo_user_service(u32 *request);
extern const u32 xo_user_stub[3];
extern u32 xo_user_frames[XO_VM_THREADS][32];

#endif
