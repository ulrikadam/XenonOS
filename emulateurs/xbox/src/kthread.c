/* XBOX.XOA (GPL-2.0): the kernel's threads, waits, time, timers and DPCs, and the machine's main loop.
 *
 * One guest thread runs at a time: x->cpu holds the current thread's live registers (x->k.current), its own slot's
 * copy is stale while it runs. The highest priority ready thread runs; threads of the same priority take turns
 * after XBOX_SLICE instructions or a yield; a thread at IRQL DISPATCH_LEVEL (2) or above is not preempted.
 *
 * Time: x->cycles (XBOX_CPU_HZ a second, an instruction a cycle). The kernel's clocks (system time, interrupt time,
 * both in 100 ns units, and the tick count in milliseconds) follow it exactly: 3 units every 220 cycles, the
 * remainder kept. Every wait's timeout and every timer's due time are interrupt times (they do not move when the
 * game sets the system time). When no thread can run, the time jumps to the next timeout or timer.
 *
 * Waits: a thread that cannot be satisfied at once waits (state WAITING, its objects, the wait's kind and end); the
 * waits are checked again whenever an object is signaled by a kernel call, a timer expires, and at every scheduling
 * decision (the game may write a SignalState itself), in the order the threads began to wait.
 *
 * DPCs: the kernel's own DPC thread (internal, above every priority, its own stack and KPCR, no ETHREAD) runs each
 * queued KDPC's routine, made when the first DPC is queued. */
#include "noyau_interne.h"

#define TH(x, i) (&(x)->k.thread[(i)])
#define NONE XBOX_THREADS

/* ================================================================ small helpers */

static u64 own64(const struct xbox *x, u32 i) { return (u64)x->k.own[i] | ((u64)x->k.own[i + 1u] << 32); }
static void own64_set(struct xbox *x, u32 i, u64 v) {
    x->k.own[i] = (u32)v;
    x->k.own[i + 1u] = (u32)(v >> 32);
}
static void put64_guest(struct xbox *x, u32 va, u64 v) {
    u8 b[8];
    put64(b, v);
    mem_put(x, va, b, 8u);
}
static void zero_bytes(void *p, u32 n) {
    u8 *b = (u8 *)p;
    for (u32 i = 0; i < n; ++i) b[i] = 0;
}

static struct xbox_thread *current(struct xbox *x) {
    return x->k.current < NONE ? TH(x, x->k.current) : 0;
}
static u32 runnable(const struct xbox_thread *t) { return t->state == XBOX_THREAD_READY && !t->suspend; }

u32 kt_current_kthread(struct xbox *x) {
    struct xbox_thread *t = current(x);
    return t && !t->internal && t->state != XBOX_THREAD_FREE ? t->ethread : 0u;
}

/* The game's thread whose KTHREAD is at `kthread` (NONE: none). */
static u32 thread_by_kthread(struct xbox *x, u32 kthread) {
    if (!kthread) return NONE;
    for (u32 i = 0; i < NONE; ++i) {
        const struct xbox_thread *t = TH(x, i);
        if (t->state != XBOX_THREAD_FREE && !t->internal && t->ethread == kthread) return i;
    }
    return NONE;
}

/* The thread a handle names (NtCurrentThread() too); NONE when it names none. */
static u32 thread_by_handle(struct xbox *x, u32 handle) {
    if (handle == K_CURRENT_THREAD) {
        struct xbox_thread *t = current(x);
        return t && !t->internal ? x->k.current : NONE;
    }
    struct xbox_handle *h = k_handle(x, handle);
    if (!h || h->kind != KH_THREAD || h->extra >= NONE) return NONE;
    if (TH(x, h->extra)->state == XBOX_THREAD_FREE || TH(x, h->extra)->ethread != h->object) return NONE;
    return h->extra;
}

static s32 base_increment(const struct xbox *x, u32 i) {
    return (s32)(s8)(u8)(x->k.own[KO_THREAD_MISC + i] & 0xFFu);
}
static void base_increment_set(struct xbox *x, u32 i, s32 increment) {
    u32 *w = &x->k.own[KO_THREAD_MISC + i];
    *w = (*w & ~0xFFu) | ((u32)increment & 0xFFu);
}
static u32 thread_irql(const struct xbox *x, u32 i) { return (x->k.own[KO_THREAD_MISC + i] >> 8) & 0xFFu; }
static void thread_irql_set(struct xbox *x, u32 i, u32 irql) {
    u32 *w = &x->k.own[KO_THREAD_MISC + i];
    *w = (*w & ~0xFF00u) | ((irql & 0xFFu) << 8);
}

/* ================================================================ time */

void kt_time(struct xbox *x) {
    u64 d = x->cycles - x->k.time_cycles;
    if (!d || x->cycles < x->k.time_cycles) return;
    x->k.time_cycles = x->cycles;
    u64 n = d * 3u + x->k.own[KO_TIME_REMAINDER], units;
    u32 rem;
    if (!(n >> 32)) {
        units = (u32)n / 220u;
        rem = (u32)n % 220u;
    } else {
        units = xbox_udiv64(n, 220u, &rem);
    }
    x->k.own[KO_TIME_REMAINDER] = rem;
    if (!units) return;
    x->k.time += units;
    x->k.interrupt_time += units;
    u64 t = units + x->k.own[KO_TICK_REMAINDER], ms;
    if (!(t >> 32)) {
        ms = (u32)t / 10000u;
        rem = (u32)t % 10000u;
    } else {
        ms = xbox_udiv64(t, 10000u, &rem);
    }
    x->k.own[KO_TICK_REMAINDER] = rem;
    x->k.tick_count += (u32)ms;
}

/* The cycles after which `units` more of 100 ns will have been counted (K_FOREVER: too far). */
static u64 cycles_for(const struct xbox *x, u64 units) {
    if (units > 0x0000FFFFFFFFFFFFull) return K_FOREVER;
    u64 need = units * 220u, rem = x->k.own[KO_TIME_REMAINDER];
    need = need > rem ? need - rem : 0u;
    return xbox_udiv64(need + 2u, 3u, 0);
}

/* KSYSTEM_TIME as a reader expects it: High2Time, then LowPart, then High1Time. */
static void ksystem_time_put(struct xbox *x, u32 va, u64 v) {
    xbox_poke(x, va + 8u, 4u, (u32)(v >> 32));
    xbox_poke(x, va, 4u, (u32)v);
    xbox_poke(x, va + 4u, 4u, (u32)(v >> 32));
}
static void time_publish(struct xbox *x) {
    xbox_poke(x, KV_TICK_COUNT, 4u, x->k.tick_count);
    ksystem_time_put(x, KV_SYSTEM_TIME, x->k.time);
    ksystem_time_put(x, KV_INTERRUPT_TIME, x->k.interrupt_time);
}

/* The screen's pictures: x->frames = x->cycles / XBOX_FRAME_CYCLES, counted from the next frame's cycle kept. */
static void frames_count(struct xbox *x) {
    u64 next = own64(x, KO_NEXT_FRAME_LO);
    if (x->cycles < next) return;
    if (x->cycles - next >= 64ull * XBOX_FRAME_CYCLES) {
        u64 f = xbox_udiv64(x->cycles, XBOX_FRAME_CYCLES, 0);
        x->frames = (u32)f;
        next = (f + 1u) * XBOX_FRAME_CYCLES;
    } else {
        while (x->cycles >= next) {
            x->frames++;
            next += XBOX_FRAME_CYCLES;
        }
    }
    own64_set(x, KO_NEXT_FRAME_LO, next);
    x->video.vblank = x->frames;
}

/* An interrupt time `until` from a LARGE_INTEGER timeout `v`: negative relative, positive absolute system time.
 * Returns 1 when it is already reached (a poll). */
static u32 timeout_until(const struct xbox *x, s64 v, u64 *until) {
    u64 now = x->k.interrupt_time;
    if (v == 0) {
        *until = now;
        return 1;
    }
    if (v < 0) {
        u64 d = (u64)(-(v + 1)) + 1u;   /* no overflow for the most negative value */
        *until = now + d < now ? K_FOREVER : now + d;
        return 0;
    }
    if ((u64)v <= x->k.time) {
        *until = now;
        return 1;
    }
    u64 d = (u64)v - x->k.time;
    *until = now + d < now ? K_FOREVER : now + d;
    return 0;
}

/* ================================================================ the objects and the waits */

/* 1: the dispatcher object at `object` is signaled for the thread whose KTHREAD is `kthread` (read now). */
static u32 object_signaled(struct xbox *x, u32 object, u32 kthread) {
    u8 h[8];
    if (!mem_get(x, object, h, 8u)) return 0;
    if ((s32)le32(h + DH_SIGNAL) > 0) return 1;
    if (h[DH_TYPE] == XBOX_MUTANT_OBJECT && kthread) {
        u32 owner;
        return xbox_peek(x, object + MUTANT_OWNER, 4u, &owner) && owner == kthread;
    }
    return 0;
}

/* The wait's effect on an object given to a thread; 1 when it was an abandoned mutant. */
static u32 object_satisfy(struct xbox *x, u32 object, u32 kthread) {
    u8 h[8];
    if (!mem_get(x, object, h, 8u)) return 0;
    s32 state = (s32)le32(h + DH_SIGNAL);
    switch (h[DH_TYPE]) {
    case XBOX_EVENT_SYNCHRONIZATION_OBJECT:
    case XBOX_TIMER_SYNCHRONIZATION_OBJECT:
        xbox_poke(x, object + DH_SIGNAL, 4u, 0);
        return 0;
    case XBOX_SEMAPHORE_OBJECT:
        xbox_poke(x, object + DH_SIGNAL, 4u, (u32)(state - 1));
        return 0;
    case XBOX_MUTANT_OBJECT: {
        u32 abandoned = 0, flag;
        state -= 1;
        xbox_poke(x, object + DH_SIGNAL, 4u, (u32)state);
        if (state == 0) {
            xbox_poke(x, object + MUTANT_OWNER, 4u, kthread);
            kt_mutant_link(x, object, kthread);                 /* on its owner's list */
            if (xbox_peek(x, object + MUTANT_ABANDONED, 1u, &flag) && flag) {
                abandoned = 1;
                xbox_poke(x, object + MUTANT_ABANDONED, 1u, 0);
            }
        }
        return abandoned;
    }
    default:
        return 0;           /* notification events and timers, threads: unchanged */
    }
}

/* The objects given now if they can be (all, or the first signaled): 1 and the wait's status. */
static u32 objects_try(struct xbox *x, const u32 *objects, u32 count, u32 wait_all, u32 kthread, u32 *status) {
    if (!count) return 0;
    if (wait_all) {
        for (u32 i = 0; i < count; ++i)
            if (!object_signaled(x, objects[i], kthread)) return 0;
        u32 abandoned = 0;
        for (u32 i = 0; i < count; ++i) abandoned |= object_satisfy(x, objects[i], kthread);
        *status = abandoned ? XBOX_STATUS_ABANDONED : XBOX_STATUS_SUCCESS;
        return 1;
    }
    for (u32 i = 0; i < count; ++i) {
        if (object_signaled(x, objects[i], kthread)) {
            *status = (object_satisfy(x, objects[i], kthread) ? XBOX_STATUS_ABANDONED : XBOX_STATUS_SUCCESS) + i;
            return 1;
        }
    }
    return 0;
}

/* A waiting thread made ready again with its wait's status (in its EAX: x->cpu's when it is the current one); the
 * references an Nt wait held given back. */
static void wait_end(struct xbox *x, u32 i, u32 status) {
    struct xbox_thread *t = TH(x, i);
    u32 held = (t->wait_alertable & KW_REFERENCED) && t->wait_count <= XBOX_WAIT_MOST ? t->wait_count : 0u;
    u32 objects[XBOX_WAIT_MOST];
    for (u32 j = 0; j < held; ++j) objects[j] = t->wait_object[j];
    if ((t->wait_alertable & KW_CRITICAL_SECTION) && status == XBOX_STATUS_SUCCESS && t->wait_count) {
        u32 cs = t->wait_object[0];
        xbox_poke(x, cs + CS_OWNER, 4u, t->ethread);
        xbox_poke(x, cs + CS_RECURSION, 4u, 1u);
    }
    t->state = XBOX_THREAD_READY;
    t->wait_count = 0;
    t->wait_all = 0;
    t->wait_alertable = 0;
    t->wait_until = K_FOREVER;
    t->wait_status = status;
    if (i == x->k.current) x->cpu.r[X86_EAX] = status;
    else t->cpu.r[X86_EAX] = status;
    for (u32 j = 0; j < held; ++j) k_object_dereference(x, objects[j]);
}

/* Every game thread that waits, in the order they began: satisfied, timed out, or left waiting. Returns the highest
 * priority of the threads made ready (-1: none). The time must be up to date. */
static s32 waits_check(struct xbox *x) {
    u32 order[XBOX_THREADS], n = 0;
    for (u32 i = 0; i < NONE; ++i) {
        const struct xbox_thread *t = TH(x, i);
        if (t->state != XBOX_THREAD_WAITING || t->internal) continue;
        u32 seq = x->k.own[KO_THREAD_SEQUENCE + i], j = n;
        while (j > 0 && (s32)(x->k.own[KO_THREAD_SEQUENCE + order[j - 1u]] - seq) > 0) {
            order[j] = order[j - 1u];
            --j;
        }
        order[j] = i;
        ++n;
    }
    s32 best = -1;
    u64 now = x->k.interrupt_time;
    for (u32 j = 0; j < n; ++j) {
        u32 i = order[j], status;
        struct xbox_thread *t = TH(x, i);
        if (objects_try(x, t->wait_object, t->wait_count, t->wait_all, t->ethread, &status)) {
            wait_end(x, i, status);
        } else if (t->wait_until != K_FOREVER && now >= t->wait_until) {
            wait_end(x, i, t->wait_count ? XBOX_STATUS_TIMEOUT : XBOX_STATUS_SUCCESS);
        } else {
            continue;
        }
        if (t->priority > best) best = t->priority;
    }
    return best;
}

/* A thread of `priority` became ready: the current thread stops if it is outranked (at IRQL DISPATCH_LEVEL or above
 * it goes on: kt_irql_set looks again when the IRQL comes down). */
static void preempt_check(struct xbox *x, s32 priority, struct kcall *c) {
    struct xbox_thread *t = current(x);
    if (!t || priority <= t->priority || (x->k.irql >= 2u && !t->internal)) return;
    if (c) c->stop = XBOX_STOP_KERNEL;
}

/* The best priority among the ready threads but the current one (-1: none). */
static s32 best_other(struct xbox *x) {
    s32 best = -1;
    for (u32 i = 0; i < NONE; ++i)
        if (i != x->k.current && runnable(TH(x, i)) && TH(x, i)->priority > best) best = TH(x, i)->priority;
    return best;
}
static void reschedule_check(struct xbox *x, struct kcall *c) {
    struct xbox_thread *t = current(x);
    s32 best = best_other(x);
    if (!t) return;
    if (!runnable(t)) {
        if (c) c->stop = XBOX_STOP_KERNEL;
        return;
    }
    if (best > t->priority) preempt_check(x, best, c);
}

void kt_wake(struct xbox *x, struct kcall *c) {
    kt_time(x);
    s32 best = waits_check(x);
    if (best >= 0) preempt_check(x, best, c);
}

void kt_wait(struct xbox *x, struct kcall *c, const u32 *objects, u32 count, u32 wait_all, u32 timeout,
             u32 alertable) {
    struct xbox_thread *t = current(x);
    u32 status, poll = 0;
    u64 until = K_FOREVER;
    if (count > XBOX_WAIT_MOST) {
        c->eax = XBOX_STATUS_INVALID_PARAMETER;
        return;
    }
    for (u32 i = 0; i < count; ++i) {
        u8 h[8];
        if (!mem_get(x, objects[i], h, 8u)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return;
        }
        if (wait_all)
            for (u32 j = 0; j < i; ++j)
                if (objects[j] == objects[i]) {
                    c->eax = XBOX_STATUS_INVALID_PARAMETER;
                    return;
                }
    }
    kt_time(x);
    if (timeout) {
        s64 v;
        if (!k_guest_s64(x, timeout, &v)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return;
        }
        poll = timeout_until(x, v, &until);
    }
    u32 kthread = t && !t->internal ? t->ethread : 0u;
    if (objects_try(x, objects, count, wait_all, kthread, &status)) {
        c->eax = status;
        return;
    }
    if (poll || !t || t->internal || (!count && until == K_FOREVER)) {   /* a DPC never waits */
        c->eax = count ? XBOX_STATUS_TIMEOUT : XBOX_STATUS_SUCCESS;
        return;
    }
    t->state = XBOX_THREAD_WAITING;
    t->wait_count = count;
    for (u32 i = 0; i < count; ++i) t->wait_object[i] = objects[i];
    t->wait_all = wait_all ? 1u : 0u;
    t->wait_alertable = alertable;
    t->wait_until = until;
    t->wait_status = XBOX_STATUS_PENDING;
    x->k.own[KO_THREAD_SEQUENCE + x->k.current] = ++x->k.own[KO_WAIT_SEQUENCE];
    c->eax = XBOX_STATUS_TIMEOUT;   /* replaced when the wait ends */
    c->stop = XBOX_STOP_KERNEL;
}

/* An Nt wait (objects named by handles): each object referenced while the thread waits for it, as NT does, so that a
 * handle closed meanwhile does not give its block to another object the waiter would then wait for; the references
 * go back when the wait ends (wait_end), or at once when the wait was over at once (satisfied, polled, refused). */
static void nt_wait(struct xbox *x, struct kcall *c, const u32 *objects, u32 count, u32 wait_all, u32 timeout,
                    u32 alertable) {
    struct xbox_thread *t = current(x);
    if (count > XBOX_WAIT_MOST) {                           /* refused by kt_wait (INVALID_PARAMETER), nothing held */
        kt_wait(x, c, objects, count, wait_all, timeout, alertable);
        return;
    }
    for (u32 i = 0; i < count; ++i) k_object_reference(x, objects[i]);
    kt_wait(x, c, objects, count, wait_all, timeout, alertable);
    if (t && t->state == XBOX_THREAD_WAITING && t->wait_count == count && count) {
        t->wait_alertable |= KW_REFERENCED;
        return;
    }
    for (u32 i = 0; i < count; ++i) k_object_dereference(x, objects[i]);
}

/* ================================================================ the mutants a thread owns
 * The list lives in the guest's memory: every link is read and checked before it is followed or changed. */

/* The entry taken off its list when its neighbours agree (1, also when it is on none: it names itself); a broken
 * list is left as it is (0). The entry then names itself. */
static u32 list_unlink(struct xbox *x, u32 entry) {
    u32 flink, blink, ahead, back;
    if (!xbox_peek(x, entry, 4u, &flink) || !xbox_peek(x, entry + 4u, 4u, &blink)) return 0;
    if (flink == entry) return 1;
    if (!xbox_peek(x, blink, 4u, &ahead) || ahead != entry || !xbox_peek(x, flink + 4u, 4u, &back) || back != entry)
        return 0;
    xbox_poke(x, blink, 4u, flink);
    xbox_poke(x, flink + 4u, 4u, blink);
    xbox_poke(x, entry, 4u, entry);
    xbox_poke(x, entry + 4u, 4u, entry);
    return 1;
}

void kt_mutant_link(struct xbox *x, u32 mutant, u32 kthread) {
    u32 entry = mutant + MUTANT_LIST_ENTRY, head = kthread + KTHREAD_MUTANT_LIST, last, ahead;
    if (!kthread || !xbox_peek(x, head + 4u, 4u, &last) || !xbox_peek(x, last, 4u, &ahead) || ahead != head) return;
    if (!list_unlink(x, entry)) return;
    if (!xbox_peek(x, head + 4u, 4u, &last)) return;
    xbox_poke(x, entry, 4u, head);
    xbox_poke(x, entry + 4u, 4u, last);
    xbox_poke(x, last, 4u, entry);
    xbox_poke(x, head + 4u, 4u, entry);
}

void kt_mutant_unlink(struct xbox *x, u32 mutant) { list_unlink(x, mutant + MUTANT_LIST_ENTRY); }

/* The mutants an ending thread owns, abandoned (as NT's KeRundownThread): each one free and signaled, its Abandoned
 * flag set (the next thread to take it hears STATUS_ABANDONED), off the list; 4096 at most, a broken list given up. */
static void mutants_abandon(struct xbox *x, u32 kthread) {
    u32 head = kthread + KTHREAD_MUTANT_LIST;
    for (u32 n = 0; n < 4096u; ++n) {
        u32 entry, next, owner, mutant;
        if (!xbox_peek(x, head, 4u, &entry) || entry == head) break;
        if (!list_unlink(x, entry) || !xbox_peek(x, head, 4u, &next) || next == entry) break;
        mutant = entry - MUTANT_LIST_ENTRY;
        if (xbox_peek(x, mutant + MUTANT_OWNER, 4u, &owner) && owner == kthread) {
            xbox_poke(x, mutant + DH_SIGNAL, 4u, 1u);
            xbox_poke(x, mutant + MUTANT_OWNER, 4u, 0);
            xbox_poke(x, mutant + MUTANT_ABANDONED, 1u, 1u);
        }
    }
    xbox_poke(x, head, 4u, head);
    xbox_poke(x, head + 4u, 4u, head);
}

/* ================================================================ the DPCs */

static void thread_free(struct xbox *x, u32 i);
static u32 thread_new(struct xbox *x, u32 stack_bytes, u32 extension, u32 tls_asked, u32 internal);

/* The DPC thread's registers set for the next queued DPC (its routine, its stack holding the return to
 * XBOX_TRAP_DPC_DONE and the routine's four arguments). 0 when there was none left to run. */
static u32 dpc_start_next(struct xbox *x) {
    u32 d = x->k.dpc_thread;
    while (x->k.dpc_count) {
        u32 dpc = x->k.dpc[x->k.dpc_head], f[5];
        x->k.dpc_head = (x->k.dpc_head + 1u) % XBOX_DPCS;
        x->k.dpc_count--;
        u8 b[20];
        if (!mem_get(x, dpc + DPC_ROUTINE, b, 16u)) continue;
        xbox_poke(x, dpc + DPC_INSERTED, 1u, 0);
        f[0] = XBOX_TRAP_ADDRESS(XBOX_TRAP_DPC_DONE);
        f[1] = dpc;
        f[2] = le32(b + 4);             /* DeferredContext */
        f[3] = le32(b + 8);             /* SystemArgument1 */
        f[4] = le32(b + 12);            /* SystemArgument2 */
        u32 routine = le32(b), esp = x->k.own[KO_DPC_STACK_TOP] - 20u;
        for (u32 i = 0; i < 5u; ++i) put32(b + 4u * i, f[i]);
        if (!mem_put(x, esp, b, 20u)) continue;
        struct x86 *r = x->k.current == d ? &x->cpu : &TH(x, d)->cpu;
        x86_thread_state(r, routine, esp, TH(x, d)->kpcr);
        x->k.own[KO_DPC_NOW] = dpc;
        TH(x, d)->state = XBOX_THREAD_READY;
        TH(x, d)->wait_count = 0;
        return 1;
    }
    return 0;
}

/* The DPC thread, made when the first DPC is queued. 1 when it exists. */
static u32 dpc_thread_ensure(struct xbox *x) {
    if (x->k.dpc_thread < NONE) return 1;
    u32 i = thread_new(x, 16384u, 0, 0, 1u);
    if (i >= NONE) return 0;
    struct xbox_thread *t = TH(x, i);
    t->state = XBOX_THREAD_WAITING;     /* idle: no object, no end */
    t->wait_until = K_FOREVER;
    x86_thread_state(&t->cpu, 0, t->stack_base, t->kpcr);
    x->k.own[KO_DPC_STACK_TOP] = t->stack_base;
    x->k.dpc_thread = i;
    return 1;
}

/* KeInsertQueueDpc's work: 1 when queued (0: already queued, the queue full, or no DPC thread). */
static u32 dpc_insert(struct xbox *x, u32 dpc, u32 argument1, u32 argument2) {
    u32 inserted;
    if (!xbox_peek(x, dpc + DPC_INSERTED, 1u, &inserted) || inserted) return 0;
    if (x->k.dpc_count >= XBOX_DPCS || !dpc_thread_ensure(x)) {
        x->k.dpcs_refused++;                            /* (the journal says it: the queue is full) */
        return 0;
    }
    xbox_poke(x, dpc + DPC_INSERTED, 1u, 1u);
    xbox_poke(x, dpc + DPC_ARGUMENT1, 4u, argument1);
    xbox_poke(x, dpc + DPC_ARGUMENT2, 4u, argument2);
    x->k.dpc[(x->k.dpc_head + x->k.dpc_count) % XBOX_DPCS] = dpc;
    x->k.dpc_count++;
    TH(x, x->k.dpc_thread)->state = XBOX_THREAD_READY;  /* it takes the DPC off the queue when it runs it */
    return 1;
}

/* The DPC thread with nothing queued and nothing running goes back to waiting. */
static void dpc_idle_check(struct xbox *x) {
    u32 d = x->k.dpc_thread;
    if (d < NONE && !x->k.dpc_count && !x->k.own[KO_DPC_NOW]) {
        TH(x, d)->state = XBOX_THREAD_WAITING;
        TH(x, d)->wait_count = 0;
        TH(x, d)->wait_until = K_FOREVER;
    }
}

static u32 dpc_remove(struct xbox *x, u32 dpc) {
    u32 n = x->k.dpc_count, found = 0;
    for (u32 j = 0; j < n; ++j) {
        u32 at = (x->k.dpc_head + j) % XBOX_DPCS;
        if (!found && x->k.dpc[at] == dpc) found = 1;
        if (found && j + 1u < n) x->k.dpc[at] = x->k.dpc[(at + 1u) % XBOX_DPCS];
    }
    if (!found) return 0;
    x->k.dpc_count--;
    xbox_poke(x, dpc + DPC_INSERTED, 1u, 0);
    dpc_idle_check(x);
    return 1;
}

/* ================================================================ the timers */

static struct xbox_timer *timer_find(struct xbox *x, u32 timer) {
    for (u32 i = 0; i < XBOX_TIMERS; ++i)
        if (x->k.timer[i].used && x->k.timer[i].timer == timer) return &x->k.timer[i];
    return 0;
}

/* The timers due by now: signaled, their DPC queued, the periodic ones armed again. Returns how many fired. */
static u32 timers_expire(struct xbox *x) {
    u64 now = x->k.interrupt_time;
    u32 fired = 0;
    for (u32 i = 0; i < XBOX_TIMERS; ++i) {
        struct xbox_timer *e = &x->k.timer[i];
        if (!e->used || e->due > now) continue;
        u32 timer = e->timer, dpc = e->dpc;
        xbox_poke(x, timer + DH_SIGNAL, 4u, 1u);
        if (e->period) {
            u64 p = (u64)e->period * 10000u;
            e->due += p;
            if (e->due <= now) e->due = now + p;        /* the periods missed are not made up */
            put64_guest(x, timer + TIMER_DUE, e->due);
        } else {
            e->used = 0;
            xbox_poke(x, timer + DH_INSERTED, 1u, 0);
        }
        if (dpc) dpc_insert(x, dpc, (u32)x->k.time, (u32)(x->k.time >> 32));
        ++fired;
    }
    x->k.own[KO_TIMERS_FIRED] += fired;
    return fired;
}

u32 kt_timer_set(struct xbox *x, u32 timer, s64 due, u32 period_ms, u32 dpc, struct kcall *c) {
    u8 h[8];
    if (!mem_get(x, timer, h, 8u)) return 0;
    kt_time(x);
    struct xbox_timer *e = timer_find(x, timer);
    u32 was = e != 0;
    if (!e)
        for (u32 i = 0; i < XBOX_TIMERS && !e; ++i)
            if (!x->k.timer[i].used) e = &x->k.timer[i];
    if (!e) {                                           /* every entry taken: refused, counted, said by the journal */
        x->k.timers_refused++;
        return K_TIMER_REFUSED;
    }
    u64 when;
    timeout_until(x, due, &when);
    if (period_ms > 0x7FFFFFFFu) period_ms = 0x7FFFFFFFu;
    e->used = 1;
    e->timer = timer;
    e->dpc = dpc;
    e->period = period_ms;
    e->due = when;
    xbox_poke(x, timer + DH_SIGNAL, 4u, 0);
    xbox_poke(x, timer + DH_INSERTED, 1u, 1u);
    put64_guest(x, timer + TIMER_DUE, when);
    xbox_poke(x, timer + TIMER_DPC, 4u, dpc);
    xbox_poke(x, timer + TIMER_PERIOD, 4u, period_ms);
    if (when <= x->k.interrupt_time && timers_expire(x)) {
        kt_wake(x, c);
        if (x->k.dpc_thread < NONE && runnable(TH(x, x->k.dpc_thread))) preempt_check(x, K_DPC_PRIORITY, c);
    }
    return was;
}

u32 kt_timer_cancel(struct xbox *x, u32 timer) {
    struct xbox_timer *e = timer_find(x, timer);
    if (!e) return 0;
    e->used = 0;
    xbox_poke(x, timer + DH_INSERTED, 1u, 0);
    return 1;
}

u64 kt_timer_remaining(struct xbox *x, u32 timer) {
    struct xbox_timer *e = timer_find(x, timer);
    kt_time(x);
    return e && e->due > x->k.interrupt_time ? e->due - x->k.interrupt_time : 0u;
}

/* ================================================================ the threads */

static u32 round_up(u32 n, u32 to) { return (n + to - 1u) & ~(to - 1u); }

/* A new thread: its slot, its stack (`stack_bytes`, whole pages), its block (KPCR, then for a game thread its object
 * header, ETHREAD, extension and TLS area). Not ready yet, no registers. Its index, or NONE (no slot, no memory). */
static u32 thread_new(struct xbox *x, u32 stack_bytes, u32 extension, u32 tls_asked, u32 internal) {
    u32 i = 0;
    while (i < NONE && TH(x, i)->state != XBOX_THREAD_FREE) ++i;
    if (i >= NONE) return NONE;
    if (stack_bytes > (32u << 20) || extension > (1u << 20) || tls_asked > (16u << 20)) return NONE;
    stack_bytes = round_up(stack_bytes, XBOX_PAGE);
    extension = round_up(extension, 16u);
    u32 tls = 0, template_bytes = 0, zero_fill = 0;
    if (!internal) {
        if (x->xbe.tls) {
            if (x->xbe.tls_end >= x->xbe.tls_start && x->xbe.tls_end - x->xbe.tls_start <= (16u << 20))
                template_bytes = x->xbe.tls_end - x->xbe.tls_start;
            zero_fill = x->xbe.tls_zero <= (16u << 20) ? x->xbe.tls_zero : 0u;
            tls = 4u + template_bytes + zero_fill;
            if (tls_asked > tls) tls = tls_asked;
        } else {
            tls = tls_asked;
        }
        tls = round_up(tls, 16u);
    }
    u32 block = KPCR_BYTES + (internal ? 0u : OBJECT_HEADER_BYTES + ETHREAD_BYTES + extension + tls);
    u32 stack = mem_system_alloc(x, stack_bytes, XBOX_PAGE_READWRITE);
    if (!stack) return NONE;
    u32 base = mem_system_alloc(x, round_up(block, XBOX_PAGE), XBOX_PAGE_READWRITE);
    if (!base) {
        mem_free(x, stack);
        return NONE;
    }
    struct xbox_thread *t = TH(x, i);
    u64 kept = t->instructions;         /* a slot's count goes on from one thread to the next (the journal's sums) */
    zero_bytes(t, (u32)sizeof(*t));
    t->instructions = kept;
    t->state = XBOX_THREAD_WAITING;     /* until it is given its registers */
    t->kpcr = base;
    t->ethread = internal ? 0u : base + KPCR_BYTES + OBJECT_HEADER_BYTES;
    t->stack_limit = stack;
    t->stack_base = stack + stack_bytes;
    t->tls = tls ? t->ethread + ETHREAD_BYTES + extension : 0u;
    t->priority = internal ? K_DPC_PRIORITY : 8;
    t->internal = internal;
    t->wait_until = K_FOREVER;
    if (!internal) {
        t->id = x->k.next_id;
        x->k.next_id += 4u;
    }
    x->k.own[KO_THREAD_SEQUENCE + i] = 0;
    x->k.own[KO_THREAD_MISC + i] = internal ? 2u << 8 : 0u;
    /* Its KPCR. */
    xbox_poke(x, base + KPCR_EXCEPTION_LIST, 4u, 0xFFFFFFFFu);
    xbox_poke(x, base + KPCR_STACK_BASE, 4u, t->stack_base);
    xbox_poke(x, base + KPCR_STACK_LIMIT, 4u, t->stack_limit);
    xbox_poke(x, base + KPCR_SELF, 4u, base);
    xbox_poke(x, base + KPCR_SELF_PCR, 4u, base);
    xbox_poke(x, base + KPCR_PRCB, 4u, base + 0x28u);
    xbox_poke(x, base + KPCR_IRQL, 1u, internal ? 2u : 0u);
    xbox_poke(x, base + KPCR_CURRENT_THREAD, 4u, t->ethread);
    if (internal) return i;
    /* Its object header and ETHREAD. */
    u32 e = t->ethread, h = e - OBJECT_HEADER_BYTES;
    xbox_poke(x, h + OH_POINTERS, 4u, 1u);             /* the thread's own reference while it lives */
    xbox_poke(x, h + OH_HANDLES, 4u, 0);
    xbox_poke(x, h + OH_TYPE, 4u, KV_TYPE(KT_THREAD));
    xbox_poke(x, e + DH_TYPE, 1u, XBOX_THREAD_OBJECT);
    xbox_poke(x, e + 2u, 1u, KTHREAD_BYTES / 4u);
    xbox_poke(x, e + DH_WAIT_LIST, 4u, e + DH_WAIT_LIST);
    xbox_poke(x, e + DH_WAIT_LIST + 4u, 4u, e + DH_WAIT_LIST);
    xbox_poke(x, e + KTHREAD_MUTANT_LIST, 4u, e + KTHREAD_MUTANT_LIST);
    xbox_poke(x, e + KTHREAD_MUTANT_LIST + 4u, 4u, e + KTHREAD_MUTANT_LIST);
    xbox_poke(x, e + KTHREAD_STACK_BASE, 4u, t->stack_base);
    xbox_poke(x, e + KTHREAD_STACK_LIMIT, 4u, t->stack_limit);
    xbox_poke(x, e + KTHREAD_KERNEL_STACK, 4u, t->stack_base);
    xbox_poke(x, e + KTHREAD_TLS_DATA, 4u, t->tls);
    xbox_poke(x, e + KTHREAD_PRIORITY, 1u, 8u);
    xbox_poke(x, e + KTHREAD_BASE_PRIORITY, 1u, 8u);
    put64_guest(x, e + ETHREAD_CREATE_TIME, x->k.time);
    xbox_poke(x, e + ETHREAD_UNIQUE_THREAD, 4u, t->id);
    /* Its TLS: the first word points at the block that follows it, a copy of the XBE's template, then zeros. */
    if (t->tls && x->xbe.tls) {
        u8 b[256];
        xbox_poke(x, t->tls, 4u, t->tls + 4u);
        for (u32 done = 0; done < template_bytes;) {
            u32 n = template_bytes - done > 256u ? 256u : template_bytes - done;
            if (!mem_get(x, x->xbe.tls_start + done, b, n)) break;
            mem_put(x, t->tls + 4u + done, b, n);
            done += n;
        }
    }
    return i;
}

/* Its registers: EIP, and the words `push` on its stack (the first at ESP). 1 when done. */
static u32 thread_registers(struct xbox *x, u32 i, u32 eip, const u32 *push, u32 pushes) {
    struct xbox_thread *t = TH(x, i);
    u32 esp = t->stack_base - 4u * pushes;
    u8 b[16];
    for (u32 j = 0; j < pushes && j < 4u; ++j) put32(b + 4u * j, push[j]);
    if (pushes && !mem_put(x, esp, b, 4u * pushes)) return 0;
    x86_thread_state(&t->cpu, eip, esp, t->kpcr);
    return 1;
}

/* Its stack and block given back, its slot free. */
static void thread_free(struct xbox *x, u32 i) {
    struct xbox_thread *t = TH(x, i);
    u64 kept = t->instructions;         /* kept: the sum over the slots stays every instruction run */
    if (t->stack_limit) mem_free(x, t->stack_limit);
    if (t->kpcr) mem_free(x, t->kpcr);
    zero_bytes(t, (u32)sizeof(*t));
    t->instructions = kept;
    t->wait_until = K_FOREVER;
    if (x->k.current == i) x->k.current = NONE;
    if (x->k.dpc_thread == i) x->k.dpc_thread = NONE;
}

void kt_thread_object_gone(struct xbox *x, u32 index) {
    if (index < NONE && TH(x, index)->state == XBOX_THREAD_ENDED) thread_free(x, index);
}

/* The thread ends (PsTerminateSystemThread, its routine returned): signaled, its waiters woken; the machine ends
 * with the last of the game's threads; its memory goes once no reference names it. */
static void thread_end(struct xbox *x, u32 i, u32 status, struct kcall *c) {
    struct xbox_thread *t = TH(x, i);
    if (t->state == XBOX_THREAD_FREE || t->state == XBOX_THREAD_ENDED || t->internal) return;
    kt_time(x);
    t->state = XBOX_THREAD_ENDED;
    t->exit_status = status;
    t->wait_count = 0;
    u32 e = t->ethread;
    xbox_poke(x, e + ETHREAD_EXIT_STATUS, 4u, status);
    put64_guest(x, e + ETHREAD_EXIT_TIME, x->k.time);
    xbox_poke(x, e + KTHREAD_HAS_TERMINATED, 1u, 1u);
    xbox_poke(x, e + DH_SIGNAL, 4u, 1u);
    mutants_abandon(x, e);                               /* its waiters hear STATUS_ABANDONED */
    if (x->k.alive) x->k.alive--;
    if (!x->k.alive) k_end(x, XBOX_END_THREADS, status, x->cpu.eip, 0);
    if (x->k.current == i) x->k.current = NONE;         /* x->cpu holds nobody's registers now */
    kt_wake(x, c);
    k_object_dereference(x, e);                          /* its own reference: freed if no handle names it */
}

/* The next thread to run (NONE: none can). */
static u32 pick(struct xbox *x) {
    s32 best = -1;
    for (u32 i = 0; i < NONE; ++i)
        if (runnable(TH(x, i)) && TH(x, i)->priority > best) best = TH(x, i)->priority;
    if (best < 0) return NONE;
    u32 cur = x->k.current;
    if (cur < NONE && runnable(TH(x, cur))) {
        if (x->k.irql >= 2u && !TH(x, cur)->internal) return cur;   /* not preempted at DISPATCH_LEVEL */
        if (TH(x, cur)->priority == best && x->k.own[KO_TURN] && !x->k.own[KO_YIELD]) return cur;
    }
    u32 start = cur < NONE ? cur + 1u : 0u;
    for (u32 j = 0; j < NONE; ++j) {
        u32 i = (start + j) % NONE;
        if (runnable(TH(x, i)) && TH(x, i)->priority == best) return i;
    }
    return NONE;
}

static void thread_switch(struct xbox *x, u32 next) {
    u32 cur = x->k.current;
    if (cur == next) return;
    if (cur < NONE && TH(x, cur)->state != XBOX_THREAD_FREE) {
        TH(x, cur)->cpu = x->cpu;
        thread_irql_set(x, cur, x->k.irql);
    }
    x->cpu = TH(x, next)->cpu;
    x->k.current = next;
    x->k.irql = thread_irql(x, next);
}

/* No thread can run: the time jumps to the next timeout or timer (never past `end`); none: the machine is stuck
 * and the budget passes empty. */
static void idle(struct xbox *x, u64 end) {
    u64 next = K_FOREVER;
    for (u32 i = 0; i < NONE; ++i) {
        const struct xbox_thread *t = TH(x, i);
        if (t->state == XBOX_THREAD_WAITING && !t->internal && t->wait_until < next) next = t->wait_until;
    }
    for (u32 i = 0; i < XBOX_TIMERS; ++i)
        if (x->k.timer[i].used && x->k.timer[i].due < next) next = x->k.timer[i].due;
    if (next == K_FOREVER) {
        x->state = XBOX_STUCK;
        x->cycles = end;
        return;
    }
    u64 now = x->k.interrupt_time, n = next > now ? cycles_for(x, next - now) : 1u;
    if (!n) n = 1u;
    if (n > end - x->cycles) n = end - x->cycles;
    x->cycles += n;
}

/* ================================================================ the exports of this file */

/* PsCreateSystemThreadEx's work. */
static void create_thread(struct xbox *x, struct kcall *c, u32 handle_at, u32 extension, u32 stack, u32 tls,
                          u32 id_at, u32 start, u32 context, u32 suspended, u32 system_routine) {
    if ((handle_at && !xbox_poke(x, handle_at, 4u, 0)) || (id_at && !xbox_poke(x, id_at, 4u, 0))) {
        c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        return;
    }
    u32 bytes = stack ? stack : x->xbe.stack_bytes, least = stack ? 16384u : 65536u;
    if (bytes < least) bytes = least;
    u32 i = thread_new(x, bytes, extension, tls, 0);
    if (i >= NONE) {
        c->eax = XBOX_STATUS_INSUFFICIENT_RESOURCES;
        return;
    }
    struct xbox_thread *t = TH(x, i);
    u32 words[3], n;
    words[0] = XBOX_TRAP_ADDRESS(XBOX_TRAP_THREAD_END);
    if (system_routine) {
        words[1] = start;
        words[2] = context;
        n = 3;
    } else {
        words[1] = context;
        n = 2;
    }
    if (!thread_registers(x, i, system_routine ? system_routine : start, words, n)) {
        thread_free(x, i);
        c->eax = XBOX_STATUS_NO_MEMORY;
        return;
    }
    if (handle_at) {
        u32 h = k_handle_new(x, KH_THREAD, t->ethread, i);
        if (!h) {
            thread_free(x, i);
            c->eax = XBOX_STATUS_INSUFFICIENT_RESOURCES;
            return;
        }
        xbox_poke(x, t->ethread - OBJECT_HEADER_BYTES + OH_POINTERS, 4u, 2u);
        xbox_poke(x, t->ethread - OBJECT_HEADER_BYTES + OH_HANDLES, 4u, 1u);
        t->handles = 1;
        xbox_poke(x, handle_at, 4u, h);
    }
    if (id_at) xbox_poke(x, id_at, 4u, t->id);
    xbox_poke(x, t->ethread + ETHREAD_START_ADDRESS, 4u, start);
    t->suspend = suspended ? 1u : 0u;
    xbox_poke(x, t->ethread + KTHREAD_SUSPEND_COUNT, 1u, t->suspend);
    t->state = XBOX_THREAD_READY;
    x->k.alive++;
    c->eax = XBOX_STATUS_SUCCESS;
    if (!suspended) preempt_check(x, t->priority, c);
}

static void priority_publish(struct xbox *x, u32 i, u32 base_too) {
    struct xbox_thread *t = TH(x, i);
    if (t->internal || !t->ethread) return;
    xbox_poke(x, t->ethread + KTHREAD_PRIORITY, 1u, (u32)t->priority);
    if (base_too) {
        s32 inc = base_increment(x, i);
        xbox_poke(x, t->ethread + KTHREAD_BASE_PRIORITY, 1u, (u32)t->priority);
        xbox_poke(x, t->ethread + KTHREAD_SATURATION, 1u, inc >= 16 ? 1u : inc <= -16 ? 0xFFu : 0u);
    }
}

static u32 suspend_change(struct xbox *x, u32 i, s32 by, struct kcall *c) {
    struct xbox_thread *t = TH(x, i);
    u32 old = t->suspend;
    if (by > 0 && t->suspend < 127u) t->suspend++;
    if (by < 0 && t->suspend) t->suspend--;
    xbox_poke(x, t->ethread + KTHREAD_SUSPEND_COUNT, 1u, t->suspend);
    reschedule_check(x, c);
    if (t->suspend == 0 && runnable(t)) preempt_check(x, t->priority, c);
    return old;
}

/* TIME_FIELDS: Year, Month, Day, Hour, Minute, Second, Milliseconds, Weekday (s16 each). */
static u32 leap(u32 y) { return (y % 4u == 0 && y % 100u != 0) || y % 400u == 0; }
static u32 month_days(u32 y, u32 m) {
    static const u8 days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2u ? 28u + leap(y) : days[(m - 1u) % 12u];
}
static void time_to_fields(u64 t, u8 out[16]) {
    u32 rem;
    u64 ms = xbox_udiv64(t, 10000u, 0);
    u64 seconds = xbox_udiv64(ms, 1000u, &rem);
    u32 milli = rem;
    u32 days = (u32)xbox_udiv64(seconds, 86400u, &rem), sod = rem;
    u32 weekday = (days + 1u) % 7u;     /* 1 January 1601 was a Monday */
    u32 q400 = days / 146097u, d = days % 146097u;
    u32 q100 = d / 36524u;
    if (q100 == 4u) q100 = 3u;
    d -= q100 * 36524u;
    u32 q4 = d / 1461u;
    d %= 1461u;
    u32 q1 = d / 365u;
    if (q1 == 4u) q1 = 3u;
    d -= q1 * 365u;
    u32 year = 1601u + 400u * q400 + 100u * q100 + 4u * q4 + q1, month = 1;
    while (month < 12u && d >= month_days(year, month)) {
        d -= month_days(year, month);
        ++month;
    }
    u16 f[8] = {(u16)year, (u16)month, (u16)(d + 1u), (u16)(sod / 3600u), (u16)(sod % 3600u / 60u),
                (u16)(sod % 60u), (u16)milli, (u16)weekday};
    for (u32 i = 0; i < 8u; ++i) put16(out + 2u * i, f[i]);
}
static u32 fields_to_time(const u8 in[16], u64 *t) {
    s32 f[8];
    for (u32 i = 0; i < 8u; ++i) f[i] = (s16)le16(in + 2u * i);
    if (f[0] < 1601 || f[0] > 30827 || f[1] < 1 || f[1] > 12 || f[2] < 1 ||
        f[2] > (s32)month_days((u32)f[0], (u32)f[1]) || f[3] < 0 || f[3] > 23 || f[4] < 0 || f[4] > 59 ||
        f[5] < 0 || f[5] > 59 || f[6] < 0 || f[6] > 999)
        return 0;
    u32 n = (u32)f[0] - 1601u, days = n * 365u + n / 4u - n / 100u + n / 400u;
    for (u32 m = 1; m < (u32)f[1]; ++m) days += month_days((u32)f[0], m);
    days += (u32)f[2] - 1u;
    u64 seconds = (u64)days * 86400u + (u32)f[3] * 3600u + (u32)f[4] * 60u + (u32)f[5];
    *t = (seconds * 1000u + (u32)f[6]) * 10000u;
    return 1;
}

/* The objects of an Nt wait's handles; 0 and c->eax when one names nothing. */
static u32 handles_objects(struct xbox *x, struct kcall *c, u32 count, u32 at, u32 *objects) {
    u8 b[4u * XBOX_WAIT_MOST];
    if (!count || count > XBOX_WAIT_MOST) {
        c->eax = XBOX_STATUS_INVALID_PARAMETER;
        return 0;
    }
    if (!mem_get(x, at, b, 4u * count)) {
        c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        return 0;
    }
    for (u32 i = 0; i < count; ++i) {
        u32 status = k_handle_waitable(x, le32(b + 4u * i), &objects[i]);
        if (status) {
            c->eax = status;
            return 0;
        }
    }
    return 1;
}

void kt_irql_set(struct xbox *x, u32 irql, struct kcall *c) {
    x->k.irql = irql & 0xFFu;
    struct xbox_thread *t = current(x);
    if (t) {
        thread_irql_set(x, x->k.current, x->k.irql);
        xbox_poke(x, t->kpcr + KPCR_IRQL, 1u, x->k.irql);
    }
    if (x->k.irql < 2u && t && !t->internal && best_other(x) > t->priority && c) c->stop = XBOX_STOP_KERNEL;
}

u32 kt_export(struct xbox *x, struct kcall *c) {
    const u32 *a = c->a;
    struct xbox_thread *t = current(x);
    switch (c->number) {
    /* ---- threads */
    case XK_PsCreateSystemThreadEx:
        create_thread(x, c, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7] & 0xFFu, a[9]);
        return 1;
    case XK_PsCreateSystemThread:
        create_thread(x, c, a[0], 0, 0, 0, a[1], a[2], a[3], 0, 0);
        return 1;
    case XK_PsTerminateSystemThread:
        if (t && !t->internal) thread_end(x, x->k.current, a[0], c);
        c->stop = XBOX_STOP_KERNEL;
        return 1;
    case XK_PsQueryStatistics: {
        u32 length, handles = 0;
        if (!xbox_peek(x, a[0], 4u, &length)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else if (length != 12u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
        } else {
            for (u32 i = 0; i < XBOX_HANDLES; ++i) handles += x->k.handle[i].kind != KH_FREE;
            xbox_poke(x, a[0] + 4u, 4u, x->k.alive);
            xbox_poke(x, a[0] + 8u, 4u, handles);
            c->eax = XBOX_STATUS_SUCCESS;
        }
        return 1;
    }
    case XK_PsSetCreateThreadNotifyRoutine:
        x->k.own[KO_THREAD_NOTIFY] = a[0];
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    case XK_KeGetCurrentThread:
        c->eax = kt_current_kthread(x);
        return 1;
    case XK_KeDelayExecutionThread: {
        s64 v;
        if (!k_guest_s64(x, a[2], &v)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else if (v == 0) {
            x->k.own[KO_YIELD] = 1;
            c->eax = XBOX_STATUS_SUCCESS;
            c->stop = XBOX_STOP_KERNEL;
        } else {
            kt_wait(x, c, 0, 0, 0, a[2], a[1] & 0xFFu);
        }
        return 1;
    }
    case XK_NtYieldExecution: {
        s32 best = best_other(x);
        if (t && best >= t->priority) {
            x->k.own[KO_YIELD] = 1;
            c->eax = XBOX_STATUS_SUCCESS;
            c->stop = XBOX_STOP_KERNEL;
        } else {
            c->eax = XBOX_STATUS_NO_YIELD_PERFORMED;
        }
        return 1;
    }
    case XK_KeSetBasePriorityThread: {
        u32 i = thread_by_kthread(x, a[0]);
        if (i >= NONE) return 1;
        s32 inc = (s32)a[1], p;
        if (inc > 100) inc = 100;
        if (inc < -100) inc = -100;
        if (inc >= -2 && inc <= 2) p = 8 + inc;
        else if (inc == 16) p = 15;
        else if (inc == -16) p = 1;
        else p = 8 + inc < 1 ? 1 : 8 + inc > 15 ? 15 : 8 + inc;
        c->eax = (u32)base_increment(x, i);
        base_increment_set(x, i, inc);
        TH(x, i)->priority = p;
        priority_publish(x, i, 1);
        reschedule_check(x, c);
        return 1;
    }
    case XK_KeQueryBasePriorityThread: {
        u32 i = thread_by_kthread(x, a[0]);
        c->eax = i < NONE ? (u32)base_increment(x, i) : 0u;
        return 1;
    }
    case XK_KeSetPriorityThread: {
        u32 i = thread_by_kthread(x, a[0]);
        if (i >= NONE) return 1;
        s32 p = (s32)a[1];
        p = p < 1 ? 1 : p > 31 ? 31 : p;
        c->eax = (u32)TH(x, i)->priority;
        TH(x, i)->priority = p;
        priority_publish(x, i, 0);
        reschedule_check(x, c);
        return 1;
    }
    case XK_KeSetPriorityProcess:
        c->eax = 8;
        return 1;
    case XK_KeSetDisableBoostThread:
    case XK_KeBoostPriorityThread:
        c->eax = 0;
        return 1;
    case XK_KeSuspendThread:
    case XK_KeResumeThread:
    case XK_KeAlertResumeThread: {
        u32 i = thread_by_kthread(x, a[0]);
        if (i < NONE) c->eax = suspend_change(x, i, c->number == XK_KeSuspendThread ? 1 : -1, c);
        return 1;
    }
    case XK_NtSuspendThread:
    case XK_NtResumeThread: {
        u32 i = thread_by_handle(x, a[0]);
        if (i >= NONE) {
            c->eax = XBOX_STATUS_INVALID_HANDLE;
            return 1;
        }
        u32 old = suspend_change(x, i, c->number == XK_NtSuspendThread ? 1 : -1, c);
        if (a[1]) xbox_poke(x, a[1], 4u, old);
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_KeStallExecutionProcessor:
        x->cycles += (u64)a[0] * 733u;
        return 1;
    case XK_KeSaveFloatingPointState:
    case XK_KeRestoreFloatingPointState:
        c->eax = XBOX_STATUS_SUCCESS;     /* each thread keeps its own x87, MMX and SSE state */
        return 1;
    /* ---- waits */
    case XK_KeWaitForSingleObject:
        kt_wait(x, c, &a[0], 1, 0, a[4], a[3] & 0xFFu);
        return 1;
    case XK_KeWaitForMultipleObjects: {
        u32 objects[XBOX_WAIT_MOST];
        u8 b[4u * XBOX_WAIT_MOST];
        if (!a[0] || a[0] > XBOX_WAIT_MOST || a[2] > 1u) {
            c->eax = XBOX_STATUS_INVALID_PARAMETER;
        } else if (!mem_get(x, a[1], b, 4u * a[0])) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
        } else {
            for (u32 i = 0; i < a[0]; ++i) objects[i] = le32(b + 4u * i);
            kt_wait(x, c, objects, a[0], a[2] == XBOX_WAIT_ALL, a[6], a[5] & 0xFFu);
        }
        return 1;
    }
    case XK_NtWaitForSingleObject:
    case XK_NtWaitForSingleObjectEx: {
        u32 object, status = k_handle_waitable(x, a[0], &object);
        u32 ex = c->number == XK_NtWaitForSingleObjectEx;
        if (status) c->eax = status;
        else nt_wait(x, c, &object, 1, 0, ex ? a[3] : a[2], (ex ? a[2] : a[1]) & 0xFFu);
        return 1;
    }
    case XK_NtWaitForMultipleObjectsEx: {
        u32 objects[XBOX_WAIT_MOST];
        if (a[2] > 1u) c->eax = XBOX_STATUS_INVALID_PARAMETER;
        else if (handles_objects(x, c, a[0], a[1], objects))
            nt_wait(x, c, objects, a[0], a[2] == XBOX_WAIT_ALL, a[5], a[4] & 0xFFu);
        return 1;
    }
    case XK_NtSignalAndWaitForSingleObjectEx: {
        u32 object, status = k_handle_waitable(x, a[1], &object);
        if (status) {
            c->eax = status;
            return 1;
        }
        k_object_reference(x, object);                  /* (held across the signal: nt_wait takes its own) */
        status = k_signal_handle(x, a[0], c);
        if (!status) nt_wait(x, c, &object, 1, 0, a[4], a[3] & 0xFFu);
        else c->eax = status;
        k_object_dereference(x, object);
        return 1;
    }
    /* ---- time */
    case XK_KeQuerySystemTime:
        kt_time(x);
        put64_guest(x, a[0], x->k.time);
        return 1;
    case XK_KeQueryInterruptTime:
        kt_time(x);
        c->eax = (u32)x->k.interrupt_time;
        c->edx = (u32)(x->k.interrupt_time >> 32);
        return 1;
    case XK_KeQueryPerformanceCounter:
        c->eax = (u32)x->cycles;
        c->edx = (u32)(x->cycles >> 32);
        return 1;
    case XK_KeQueryPerformanceFrequency:
        c->eax = XBOX_CPU_HZ;
        c->edx = 0;
        return 1;
    case XK_NtSetSystemTime: {
        s64 v = 0;
        kt_time(x);
        if (a[0] && !k_guest_s64(x, a[0], &v)) {
            c->eax = XBOX_STATUS_ACCESS_VIOLATION;
            return 1;
        }
        if (a[1]) {
            u8 b[8];
            put64(b, x->k.time);
            if (!mem_put(x, a[1], b, 8u)) {
                c->eax = XBOX_STATUS_ACCESS_VIOLATION;
                return 1;
            }
        }
        if (a[0]) {
            if (v < 0) {
                c->eax = XBOX_STATUS_INVALID_PARAMETER;
                return 1;
            }
            x->k.time = (u64)v;
            time_publish(x);
        }
        c->eax = XBOX_STATUS_SUCCESS;
        return 1;
    }
    case XK_RtlTimeToTimeFields: {
        s64 v;
        u8 f[16];
        if (k_guest_s64(x, a[0], &v)) {
            time_to_fields((u64)v, f);
            mem_put(x, a[1], f, 16u);
        }
        return 1;
    }
    case XK_RtlTimeFieldsToTime: {
        u8 f[16], b[8];
        u64 v;
        c->eax = 0;
        if (mem_get(x, a[0], f, 16u) && fields_to_time(f, &v)) {
            put64(b, v);
            c->eax = mem_put(x, a[1], b, 8u) ? 1u : 0u;
        }
        return 1;
    }
    /* ---- timers */
    case XK_KeInitializeTimerEx: {
        u8 h[0x28];
        kt_timer_cancel(x, a[0]);
        zero_bytes(h, sizeof(h));
        h[DH_TYPE] = (u8)(XBOX_TIMER_NOTIFICATION_OBJECT + (a[1] & 1u));
        h[2] = 0x28u / 4u;
        put32(h + DH_WAIT_LIST, a[0] + DH_WAIT_LIST);
        put32(h + DH_WAIT_LIST + 4u, a[0] + DH_WAIT_LIST);
        mem_put(x, a[0], h, sizeof(h));
        return 1;
    }
    case XK_KeSetTimer:
    case XK_KeSetTimerEx: {
        u32 ex = c->number == XK_KeSetTimerEx;
        s64 due = (s64)((u64)a[1] | ((u64)a[2] << 32));
        u32 was = kt_timer_set(x, a[0], due, ex ? a[3] : 0u, ex ? a[4] : a[3], c);
        c->eax = was == K_TIMER_REFUSED ? 0u : was;
        return 1;
    }
    case XK_KeCancelTimer:
        c->eax = kt_timer_cancel(x, a[0]);
        return 1;
    /* ---- DPCs */
    case XK_KeInitializeDpc: {
        u8 d[0x1C];
        zero_bytes(d, sizeof(d));
        put16(d, (u16)DPC_TYPE_VALUE);
        put32(d + DPC_ROUTINE, a[1]);
        put32(d + DPC_CONTEXT, a[2]);
        mem_put(x, a[0], d, sizeof(d));
        return 1;
    }
    case XK_KeInsertQueueDpc:
        c->eax = dpc_insert(x, a[0], a[1], a[2]);
        if (c->eax && x->k.current != x->k.dpc_thread) preempt_check(x, K_DPC_PRIORITY, c);
        return 1;
    case XK_KeRemoveQueueDpc:
        c->eax = dpc_remove(x, a[0]);
        return 1;
    case XK_KeIsExecutingDpc:
        c->eax = x->k.current == x->k.dpc_thread && x->k.dpc_thread < NONE && x->k.own[KO_DPC_NOW] ? 1u : 0u;
        return 1;
    /* ---- IRQL */
    case XK_KeGetCurrentIrql:
        c->eax = x->k.irql;
        return 1;
    case XK_KfRaiseIrql:
        c->eax = x->k.irql;
        kt_irql_set(x, a[0] & 0xFFu, c);
        return 1;
    case XK_KfLowerIrql:
        kt_irql_set(x, a[0] & 0xFFu, c);
        return 1;
    case XK_KeRaiseIrqlToDpcLevel:
    case XK_KeRaiseIrqlToSynchLevel:
        c->eax = x->k.irql;
        kt_irql_set(x, 2u, c);
        return 1;
    case XK_KeEnterCriticalRegion:
    case XK_KeLeaveCriticalRegion:
        return 1;
    default:
        return 0;
    }
}

u32 kt_trap(struct xbox *x, u32 number) {
    struct kcall c;
    zero_bytes(&c, (u32)sizeof(c));
    struct xbox_thread *t = current(x);
    if (number == XBOX_TRAP_THREAD_END) {
        if (!t || t->internal) {
            k_end(x, XBOX_END_MISSING, number, x->cpu.eip, 0);
            return XBOX_STOP_KERNEL;
        }
        thread_end(x, x->k.current, x->cpu.r[X86_EAX], &c);
        return XBOX_STOP_KERNEL;
    }
    if (number == XBOX_TRAP_DPC_DONE) {
        if (!t || x->k.current != x->k.dpc_thread) {
            k_end(x, XBOX_END_MISSING, number, x->cpu.eip, 0);
            return XBOX_STOP_KERNEL;
        }
        x->k.own[KO_DPC_NOW] = 0;
        x->k.own[KO_DPCS_RUN]++;
        if (dpc_start_next(x)) return 0;
        t->state = XBOX_THREAD_WAITING;         /* idle until the next DPC */
        t->wait_count = 0;
        t->wait_until = K_FOREVER;
        return XBOX_STOP_KERNEL;
    }
    k_end(x, XBOX_END_MISSING, number, x->cpu.eip, 0);
    return XBOX_STOP_KERNEL;
}

/* ================================================================ the machine */

void xbox_start(struct xbox *x, u8 *ram, u32 *pages, const struct xbox_host *host) {
    zero_bytes(x, (u32)sizeof(*x));
    x->ram = ram;
    x->pages = pages;
    if (host) x->host = *host;
    mem_start(x);
    x86_reset(x);
    k_build_memory(x);
    u32 utc = x->host.utc ? x->host.utc(x->host.self) : 0u;
    /* 1 January 2002 (146 462 days after 1 January 1601) when the host does not know the time. */
    x->k.time = utc ? ((u64)utc + 11644473600ull) * 10000000ull : 146462ull * 864000000000ull;
    x->k.current = NONE;
    x->k.dpc_thread = NONE;
    x->k.next_id = 4;
    for (u32 i = 0; i < NONE; ++i) x->k.thread[i].wait_until = K_FOREVER;
    own64_set(x, KO_NEXT_FRAME_LO, XBOX_FRAME_CYCLES);
    time_publish(x);
    x->state = XBOX_OFF;
}

static u32 boot(struct xbox *x) {
    struct xbox_dirent f;
    if (!x->host.disc_read || !x->host.disc_bytes) return XBOX_BOOT_NO_DISC;
    if (!xiso_open(x)) return XBOX_BOOT_NO_VOLUME;
    if (!xiso_find(x, 0, "default.xbe", &f) || (f.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY))
        return XBOX_BOOT_NO_XBE;
    if (xbe_load(x, &f) != XBOX_XBE_OK) return XBOX_BOOT_BAD_XBE;
    k_link_make(x, "\\??\\D:", "\\Device\\CdRom0");
    u32 stack = x->xbe.stack_bytes < 65536u ? 65536u : x->xbe.stack_bytes;
    u32 i = thread_new(x, stack, 0, 0, 0);
    if (i >= NONE) return XBOX_BOOT_NO_MEMORY;
    u32 back = XBOX_TRAP_ADDRESS(XBOX_TRAP_THREAD_END);
    if (!thread_registers(x, i, x->xbe.entry, &back, 1)) {
        thread_free(x, i);
        return XBOX_BOOT_NO_MEMORY;
    }
    struct xbox_thread *t = TH(x, i);
    xbox_poke(x, t->ethread + ETHREAD_START_ADDRESS, 4u, x->xbe.entry);
    t->state = XBOX_THREAD_READY;
    x->k.alive = 1;
    x->k.current = i;
    x->cpu = t->cpu;
    x->k.irql = 0;
    x->k.own[KO_TURN] = XBOX_SLICE;
    return XBOX_BOOT_OK;
}

u32 xbox_boot(struct xbox *x) {
    if (x->state != XBOX_OFF) return XBOX_BOOT_NO_MEMORY;
    u32 code = boot(x);
    if (code == XBOX_BOOT_OK) {
        x->state = XBOX_RUNNING;
    } else {
        x->state = XBOX_ENDED;
        x->end.reason = XBOX_END_BOOT;
        x->end.code = code;
        x->end.thread = NONE;
    }
    return code;
}

u32 xbox_run(struct xbox *x, u32 cycles) {
    if (x->state != XBOX_RUNNING && x->state != XBOX_STUCK) return x->state;
    u64 end = x->cycles + cycles, before = x->cycles;
    u32 spins = 0;
    while (x->state != XBOX_ENDED && x->cycles < end) {
        kt_time(x);
        frames_count(x);
        timers_expire(x);
        waits_check(x);
        u32 next = pick(x);
        x->k.own[KO_YIELD] = 0;
        if (next < NONE && next == x->k.dpc_thread && !x->k.own[KO_DPC_NOW] && !dpc_start_next(x)) {
            dpc_idle_check(x);         /* every DPC queued was taken back: nothing to run */
            continue;
        }
        if (next >= NONE) {
            idle(x, end);
            kt_time(x);
            frames_count(x);
            time_publish(x);
            continue;
        }
        if (x->state == XBOX_STUCK) x->state = XBOX_RUNNING;
        if (next != x->k.current) {
            thread_switch(x, next);
            x->k.own[KO_TURN] = XBOX_SLICE;
        } else if (!x->k.own[KO_TURN]) {
            x->k.own[KO_TURN] = XBOX_SLICE;
        }
        u64 left = end - x->cycles;
        u32 n = x->k.own[KO_TURN];
        if (n > left) n = (u32)left;
        before = x->cycles;
        u32 r = x86_run(x, n);
        TH(x, next)->instructions += x->executed;    /* (its slot's count, even if it ended and was freed) */
        x->k.own[KO_TURN] = x->executed >= x->k.own[KO_TURN] ? 0u : x->k.own[KO_TURN] - x->executed;
        switch (r) {
        case XBOX_STOP_HALT:
            x->k.own[KO_YIELD] = 1;
            break;
        case XBOX_STOP_INT3:
            k_end(x, XBOX_END_INT3, 3, x->cpu.eip - 1u, 0);
            break;
        case XBOX_STOP_FAULT:
            k_end(x, XBOX_END_FAULT, x->fault.vector, x->fault.eip, x->fault.address);
            break;
        default:
            break;
        }
        /* A run that does not move the time (another part stopping it at once, again and again) still ends. */
        if (x->cycles == before && ++spins > 100000u) x->cycles += 1u;
        kt_time(x);
        frames_count(x);
        time_publish(x);
    }
    kt_time(x);
    frames_count(x);
    time_publish(x);
    return x->state;
}

u32 xbox_run_frame(struct xbox *x) {
    frames_count(x);
    u64 next = own64(x, KO_NEXT_FRAME_LO);
    u64 d = next > x->cycles ? next - x->cycles : 1u;
    if (d > XBOX_FRAME_CYCLES) d = XBOX_FRAME_CYCLES;
    return xbox_run(x, (u32)d);
}
