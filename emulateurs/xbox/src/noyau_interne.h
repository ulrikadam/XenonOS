/* XBOX.XOA (GPL-2.0): what the kernel's two files share (kernel.c, kthread.c), and nobody else.
 *
 * kernel.c: the dispatch, the kernel's guest memory, the pool, the handles and the objects, the files of the disc,
 * the memory, video, HAL, debug, Rtl, crypto and settings exports.
 * kthread.c: the machine's start, boot and main loop; the threads, the scheduler, the waits, the time, the timers
 * and the DPCs, and the exports that are theirs. */
#ifndef NOYAU_INTERNE_H
#define NOYAU_INTERNE_H

#include "xbox.h"

/* ================================================================ the kernel's own guest memory
 * XBOX_KERNEL_BASE: the trap stubs (XBOX_TRAPS x 4 bytes), then the data exports and the kernel's own blocks. */
#define KV(offset) (XBOX_KERNEL_BASE + (u32)(offset))
#define KV_TICK_COUNT KV(0x1000)        /* u32: milliseconds since the start */
#define KV_TIME_INCREMENT KV(0x1004)    /* u32: 10000 */
#define KV_SYSTEM_TIME KV(0x1008)       /* KSYSTEM_TIME: LowPart, High1Time, High2Time */
#define KV_INTERRUPT_TIME KV(0x1018)    /* KSYSTEM_TIME */
#define KV_KRNL_VERSION KV(0x1028)      /* XBOX_KRNL_VERSION: Major, Minor, Build, Qfe (u16) */
#define KV_HARDWARE_INFO KV(0x1030)     /* XBOX_HARDWARE_INFO: u32 Flags, u8 GpuRevision, u8 McpRevision, u8, u8 */
#define KV_DEBUGGER_ENABLED KV(0x1038)  /* u8 0 */
#define KV_DEBUGGER_NOT_PRESENT KV(0x103C)  /* u8 1 */
#define KV_BUG_CHECK_DATA KV(0x1040)    /* five u32 */
#define KV_LAUNCH_DATA_PAGE KV(0x1058)  /* u32: 0, no launch data */
#define KV_DISK_CACHE_PARTITIONS KV(0x105C) /* u32 3 */
#define KV_SMC_VIDEO_MODE KV(0x1060)    /* u32 0 */
#define KV_IMAGE_FILE_NAME KV(0x1070)   /* OBJECT_STRING; its characters at KV(0x1080) */
#define KV_DISK_MODEL KV(0x10A0)        /* OBJECT_STRING; characters at KV(0x10A8) */
#define KV_DISK_SERIAL KV(0x10B0)       /* OBJECT_STRING; characters at KV(0x10B8) */
#define KV_EEPROM_KEY KV(0x10C0)        /* the keys: zeros, always */
#define KV_HD_KEY KV(0x10D0)
#define KV_SIGNATURE_KEY KV(0x10E0)
#define KV_LAN_KEY KV(0x10F0)
#define KV_ALTERNATE_KEYS KV(0x1100)    /* 16 x 16 */
#define KV_PUBLIC_KEY KV(0x1200)        /* 284 */
#define KV_IDEX_CHANNEL KV(0x1340)      /* 64 */
#define KV_MM_GLOBAL_DATA KV(0x1380)    /* 64 */
#define KV_HANDLE_TABLE KV(0x13C0)      /* 64 */
#define KV_TYPES KV(0x1400)             /* the ten OBJECT_TYPE blocks, 64 bytes each */
#define KV_FILE_OBJECT_HEADER KV(0x1690) /* its object header: a count that never reaches 0 */
#define KV_FILE_OBJECT KV(0x16A0)       /* an always signaled notification event: what a file handle waits for */
#define KV_USED 0x1700u                 /* the end of what the kernel's area holds (the rest stays zeros) */
enum { KT_EVENT, KT_MUTANT, KT_SEMAPHORE, KT_TIMER, KT_COMPLETION, KT_DEVICE, KT_FILE, KT_DIRECTORY, KT_LINK,
       KT_THREAD, KT_TYPES };
#define KV_TYPE(n) (KV_TYPES + 64u * (u32)(n))

/* ================================================================ the guest's structures (offsets)
 * DISPATCHER_HEADER: u8 Type, u8 Absolute, u8 Size (words), u8 Inserted, s32 SignalState, LIST_ENTRY WaitListHead. */
#define DH_TYPE 0x00u
#define DH_INSERTED 0x03u
#define DH_SIGNAL 0x04u
#define DH_WAIT_LIST 0x08u
#define SEMAPHORE_LIMIT 0x10u
#define MUTANT_LIST_ENTRY 0x10u
#define MUTANT_OWNER 0x18u
#define MUTANT_ABANDONED 0x1Cu
#define TIMER_DUE 0x10u
#define TIMER_LIST_ENTRY 0x18u
#define TIMER_DPC 0x20u
#define TIMER_PERIOD 0x24u
#define DPC_TYPE_VALUE 19u              /* KOBJECTS' DpcObject (NT's numbering; to be confirmed with a real game) */
#define DPC_INSERTED 0x02u
#define DPC_ROUTINE 0x0Cu
#define DPC_CONTEXT 0x10u
#define DPC_ARGUMENT1 0x14u
#define DPC_ARGUMENT2 0x18u
/* The object header the kernel puts before each object it makes (NtCreate*, the threads): PointerCount,
 * HandleCount, Type (an OBJECT_TYPE variable's address), Flags. Its layout is the one published for the Xbox, not
 * confirmed by a document this project may read: to be confirmed with a real game. */
#define OBJECT_HEADER_BYTES 0x10u
#define OH_POINTERS 0x00u
#define OH_HANDLES 0x04u
#define OH_TYPE 0x08u
/* KPCR (each thread has its own: its FS base). */
#define KPCR_BYTES 0x300u
#define KPCR_EXCEPTION_LIST 0x00u
#define KPCR_STACK_BASE 0x04u
#define KPCR_STACK_LIMIT 0x08u
#define KPCR_SELF 0x18u
#define KPCR_SELF_PCR 0x1Cu
#define KPCR_PRCB 0x20u
#define KPCR_IRQL 0x24u
#define KPCR_CURRENT_THREAD 0x28u
/* KTHREAD (0x110 bytes) and ETHREAD (0x140). StackBase, StackLimit and TlsData as the task gives them; the others are
 * the layout published for the Xbox's kernel, which no document this project may read confirms: to be confirmed
 * with a real game. */
#define KTHREAD_BYTES 0x110u
#define ETHREAD_BYTES 0x140u
#define KTHREAD_MUTANT_LIST 0x10u
#define KTHREAD_STACK_BASE 0x1Cu
#define KTHREAD_STACK_LIMIT 0x20u
#define KTHREAD_KERNEL_STACK 0x24u
#define KTHREAD_TLS_DATA 0x28u
#define KTHREAD_STATE 0x2Cu
#define KTHREAD_SATURATION 0x31u
#define KTHREAD_PRIORITY 0x32u
#define KTHREAD_BASE_PRIORITY 0x70u
#define KTHREAD_SUSPEND_COUNT 0x75u
#define KTHREAD_HAS_TERMINATED 0x77u
#define ETHREAD_CREATE_TIME 0x110u
#define ETHREAD_EXIT_TIME 0x118u
#define ETHREAD_EXIT_STATUS 0x120u
#define ETHREAD_UNIQUE_THREAD 0x12Cu
#define ETHREAD_START_ADDRESS 0x130u
/* RTL_CRITICAL_SECTION: a synchronization KEVENT, then these. */
#define CS_LOCK_COUNT 0x10u
#define CS_RECURSION 0x14u
#define CS_OWNER 0x18u

/* ================================================================ the handles
 * x->k.handle[i] is the handle (i + 1) * 4. kind: what it names; object: the object's guest address (events,
 * semaphores, mutants, timers: their body; a thread: its ETHREAD; a file: KV_FILE_OBJECT); extra: a thread's index,
 * a file's index in x->k.file, a link's in x->k.link; refs: unused (the counts are in the object header). */
enum { KH_FREE, KH_EVENT, KH_SEMAPHORE, KH_MUTANT, KH_TIMER, KH_THREAD, KH_FILE, KH_LINK, KH_DIRECTORY, KH_KINDS };
#define K_CURRENT_THREAD 0xFFFFFFFEu    /* NtCurrentThread() */
#define K_CURRENT_PROCESS 0xFFFFFFFFu   /* NtCurrentProcess() */

/* ================================================================ x->k.own: the kernel's own words */
enum {
    KO_TIME_REMAINDER = 0,      /* (cycles * 3) not yet counted in 100 ns units (below 220) */
    KO_TICK_REMAINDER,          /* 100 ns units not yet counted in the tick count (below 10000) */
    KO_NEXT_FRAME_LO,           /* the cycle at which the next picture of the screen begins */
    KO_NEXT_FRAME_HI,
    KO_TURN,                    /* what is left of the current thread's turn (instructions) */
    KO_YIELD,                   /* 1: the current thread gave its turn away */
    KO_WAIT_SEQUENCE,           /* the waits' counter: who waited first is served first */
    KO_DPC_NOW,                 /* the KDPC the DPC thread runs now (0: none) */
    KO_DPC_STACK_TOP,           /* the DPC thread's stack top */
    KO_AV_SAVED,                /* AvSetSavedDataAddress's word */
    KO_SMC_VERSION,             /* the SMC version string's next character */
    KO_APCS,                    /* APC routines given (NtReadFile, NtSetTimerEx): counted, never run */
    KO_BREAKS,                  /* DbgBreakPoint(WithStatus) */
    KO_THREAD_NOTIFY,           /* PsSetCreateThreadNotifyRoutine's routine (kept, never called) */
    KO_SHUTDOWN_NOTIFY,         /* HalRegisterShutdownNotification's (kept) */
    KO_SPARE_15,
    KO_BAD_FREES,               /* ExFreePool of an address that is no pool block */
    KO_DPCS_RUN,                /* DPCs run */
    KO_TIMERS_FIRED,            /* timers expired */
    KO_SPARE_19,
    KO_SPARE_20,
    KO_MISSING_SEEN = 32,       /* 12 words: a bit for each ordinal already listed in x->k.missing */
    KO_THREAD_SEQUENCE = 64,    /* 64 words: each thread's place in the waits' order */
    KO_THREAD_MISC = 128,       /* 64 words: each thread's base priority increment (s8, bits 0-7), IRQL (bits 8-15) */
    KO_END = 192
};
/* thread.wait_alertable's bit 8: the wait is RtlEnterCriticalSection's: once satisfied, the waiter owns the critical
 * section at wait_object[0] (its event is its first field). */
#define KW_CRITICAL_SECTION 0x100u
/* Its bit 9: the wait holds a reference on each of its objects (an Nt wait, as NT's ObReferenceObjectByHandle before
 * KeWaitFor...): given back when the wait ends (a handle closed meanwhile frees nothing the thread waits for). */
#define KW_REFERENCED 0x200u
#define K_FOREVER 0xFFFFFFFFFFFFFFFFull
#define K_DPC_PRIORITY 32               /* the DPC thread: above every priority (0-31) */

/* ================================================================ one call to the kernel being served */
struct kcall {
    u32 number;                 /* the ordinal (or the trap's number) */
    u32 a[14];                  /* its argument words (fastcall: ECX, EDX, then the stack's: 2 + 11 at most) */
    u32 esp;                    /* ESP at the trap: the return address, then the stack's arguments */
    u32 eax, edx;               /* its result */
    u32 stop;                   /* XBOX_STOP_KERNEL: the current thread stops running */
};

/* ================================================================ kernel.c's, for kthread.c */
void k_build_memory(struct xbox *x);                    /* the trap stubs and the data exports (xbox_start) */
void k_end(struct xbox *x, u32 reason, u32 code, u32 eip, u32 address);   /* the machine ends (first reason kept) */
u32 k_pool_alloc(struct xbox *x, u32 bytes);            /* ExAllocatePool's: 0 when there is no room */
u32 k_pool_free(struct xbox *x, u32 va);                /* 1 when va was a block of the pool */
u32 k_handle_new(struct xbox *x, u32 kind, u32 object, u32 extra);       /* the handle's value, 0 when full */
struct xbox_handle *k_handle(struct xbox *x, u32 value);                 /* 0 when it names nothing */
/* The dispatcher object a handle names, for the waits (the pseudo-handle of the current thread too). */
u32 k_handle_waitable(struct xbox *x, u32 value, u32 *object);
/* The object header's counts (+1 / -1); at none left, the object is destroyed. */
void k_object_reference(struct xbox *x, u32 object);
void k_object_dereference(struct xbox *x, u32 object);
/* NtSignalAndWaitForSingleObjectEx's signal: an event set, a semaphore released by 1, a mutant released. */
u32 k_signal_handle(struct xbox *x, u32 value, struct kcall *c);
s32 k_event_set(struct xbox *x, u32 event, struct kcall *c);   /* KeSetEvent's: the previous state; waiters woken */
u32 k_link_make(struct xbox *x, const char *name, const char *target);   /* a symbolic link made or replaced */
u32 k_guest_s64(struct xbox *x, u32 va, s64 *value);    /* 1 when the 8 bytes were there */
void k_debug_text(struct xbox *x, const char *text, u32 bytes);

/* ================================================================ kthread.c's, for kernel.c */
u32 kt_export(struct xbox *x, struct kcall *c);         /* the threads', waits', time's exports: 1 when handled */
u32 kt_trap(struct xbox *x, u32 number);                /* XBOX_TRAP_THREAD_END, XBOX_TRAP_DPC_DONE */
void kt_time(struct xbox *x);                           /* the time brought up to x->cycles */
u32 kt_current_kthread(struct xbox *x);                 /* the current thread's KTHREAD (0: none) */
/* After objects were signaled: the waits that can be satisfied are, in their order; *c->stop set when the current
 * thread must make room for a thread it outranks no more. */
void kt_wake(struct xbox *x, struct kcall *c);
/* A wait on these objects (kernel.c's critical sections and Nt waits), as KeWaitForMultipleObjects: satisfied at
 * once, or the thread waits (c->stop); c->eax its status. timeout: a LARGE_INTEGER's address (0: forever). */
void kt_wait(struct xbox *x, struct kcall *c, const u32 *objects, u32 count, u32 wait_all, u32 timeout,
             u32 alertable);
/* A timer armed: returns 1 when it was armed already, 0 when not; K_TIMER_REFUSED when the table is full (nothing
 * done, counted in x->k.timers_refused for the journal). */
#define K_TIMER_REFUSED 0xFFFFFFFFu
u32 kt_timer_set(struct xbox *x, u32 timer, s64 due, u32 period_ms, u32 dpc, struct kcall *c);
u32 kt_timer_cancel(struct xbox *x, u32 timer);         /* was armed */
u64 kt_timer_remaining(struct xbox *x, u32 timer);      /* 100 ns until it expires (0: due, or not armed) */
void kt_irql_set(struct xbox *x, u32 irql, struct kcall *c);   /* the current thread's IRQL (and its KPCR's) */
void kt_thread_object_gone(struct xbox *x, u32 index);  /* a thread's object has no reference left */
/* The owned mutants' lists (KTHREAD.MutantListHead, KMUTANT.MutantListEntry), kept as NT keeps them, so that a thread
 * that ends abandons what it owns: a mutant put at the end of its owner's list, or taken off its list (its links
 * checked first: a list the guest broke is left alone). */
void kt_mutant_link(struct xbox *x, u32 mutant, u32 kthread);
void kt_mutant_unlink(struct xbox *x, u32 mutant);

#endif
