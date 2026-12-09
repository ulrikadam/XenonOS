"""The programs' threads of kernel/main.c, run on real PC threads.

kernel/main.c is not built for the PC, but the functions that make the
threads of a program ready, hand them its tasks, stop them and put the
processor back are taken from it as they stand, with kernel/team.c,
kernel/user.c and kernel/vm.c, and run here by several threads at once
(a 32-bit Windows program, as the kernel keeps addresses in 32-bit words).
One program is played, then the same for the second one, then both at once.

The processor and thread 0 are played by stand-ins as unkind as they can
be. What user_ready sets is shared by the two threads of a core. So are the
translations it remembers, and one does not say which program it is of, as
on the console. Whatever a program reads or writes goes through them, and
else through the tables the kernel's code has filled: it must always be
that program's own memory. Pieces of memory on request come from one place
for both programs, the first free one, so that they keep passing from one
to the other. Each rule of docs/PROTECTION.md, steps 6 and 7, is checked
while all this runs; a broken one ends the program, which says which. It
says nothing of the real processor, nor of the order in which its threads
see each other's words: a PC's threads are stricter there.

FAULTS are protections of the kernel taken out one at a time: each time a
rule must be found broken. The quick ones for two programs are tried with
the other tests; `python tests/test_team_threads.py --faults` tries all.
"""
import os
import subprocess
import sys
import unittest
from pathlib import Path

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)
SOURCE = r'''
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xenonos.h"
#include "xo_app.h"
#include "smp.h"
#include "spread.h"
#include "user.h"
#include "vm.h"
#include "team.h"
#include "zones.h"
#include "app.h"
#include "ticker.h"
#define IRQ_CONTROLLER 0x50000u
#define IRQ_PRIORITY 8u
#define IRQ_NONE 0x7cu
#define XO_IRQ_PERIOD 498750u
#define FAIL(...) do { printf("BROKEN RULE line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fflush(stdout); TerminateProcess(GetCurrentProcess(), 3); } while (0)
#define MUST(x) do { if (!(x)) FAIL("%s", #x); } while (0)

static u32 irq_active = 1, vm_running;
static DWORD key;
#define self ((u32)TlsGetValue(key))
static struct { u32 version, columns, rows, width, height; } remote_api = {9, 64, 23, 1280, 720};
enum { CALL_MEMORY_TAKE = XO_REQUEST_MEMORY_TAKE, CALL_MEMORY_GIVE = XO_REQUEST_MEMORY_GIVE };
static u32 hurry = 1;                                /* Seconds go by that many times faster. */
static u32 timebase_low(void) {
    LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f);
    return (u32)((c.QuadPart / f.QuadPart * 49875000ull + c.QuadPart % f.QuadPart * 49875000ull / f.QuadPart) * hurry);
}
/* Sleep(1) may last sixteen milliseconds. */
static void pause_ms(u32 ms) {
    LARGE_INTEGER from, now, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&from);
    do { SwitchToThread(); QueryPerformanceCounter(&now); } while ((now.QuadPart - from.QuadPart) * 1000 < (LONGLONG)ms * f.QuadPart);
}
void xo_delay_ms(u32 ms) { pause_ms(ms); }
/* Long enough for another thread to do several things between two looks. */
void xo_smp_pause(void) { for (u32 n = timebase_low() >> 2 & 255u; n--;) YieldProcessor(); }

@RECORDS@

/* ---- the threads */
static struct pool { volatile LONG wanted, done; xo_smp_job job; void *arg; u32 result; } pool[8];
static volatile LONG keep_busy;                      /* Threads to be found busy. */
static DWORD WINAPI worker(void *p) {
    TlsSetValue(key, p);
    for (;;) {
        if (pool[self].wanted != pool[self].done) {
            pool[self].result = pool[self].job(pool[self].arg);
            InterlockedExchange(&pool[self].done, pool[self].wanted);
        } else SwitchToThread();
    }
}
u32 xo_smp_alive(void) { return 0x3f; }
u32 xo_smp_busy(void) {
    u32 mask = keep_busy;
    for (u32 t = 1; t < 6; ++t) if (pool[t].wanted != pool[t].done) mask |= 1u << t;
    return mask;
}
u32 xo_smp_run_on(u32 t, xo_smp_job job, void *a) {
    MUST(!self);
    if ((xo_smp_busy() >> t) & 1u) return 0;
    pool[t].job = job; pool[t].arg = a; InterlockedIncrement(&pool[t].wanted); return t;
}
u32 xo_smp_done(u32 t, u32 *r) { if (pool[t].wanted != pool[t].done) return 0; *r = pool[t].result; return 1; }
u32 xo_smp_wait(u32 t, u32 *r, u32 ms) {
    for (u32 start = GetTickCount();; SwitchToThread()) {
        if (xo_smp_done(t, r)) return 1;
        if (GetTickCount() - start >= ms / hurry) return 0;
    }
}

/* ---- memory: the programs' areas and the pieces on request, at addresses the PC can give, where the kernel's
 * own code writes them. */
#define AREA(program) (0x12000000u + (program) * 0x01000000u)
#define AREA_BYTES (XO_APP_END - XO_APP_BASE)
#define BLOCKS 48u
static volatile u32 block_owner[BLOCKS], block_run[BLOCKS];
static volatile LONG heap_lock;
static u32 *block(u32 i) { return (u32 *)(XO_LEND_BASE + i * XO_BLOCK_BYTES); }
u32 xo_app_base(u32 program) { return program < XO_PROGRAMS ? AREA(program) : 0; }
u32 xo_app_needs(u32 program) { (void)program; return 12; }    /* V1.20.0: no vector unit here. */
u8 *xo_app_memory(u32 a, u32 n) { (void)n; return (u8 *)a; }
void *xo_heap_take(u32 bytes, u32 owner);
void *xo_heap_take_above(u32 bytes, u32 owner, u32 lowest) { (void)lowest; return xo_heap_take(bytes, owner); }
void *xo_heap_take(u32 bytes, u32 owner) {           /* The first free place, full of what was left there. */
    u32 wanted = (bytes + XO_BLOCK_BYTES - 1u) / XO_BLOCK_BYTES, at = BLOCKS;
    MUST(wanted && (owner == XO_OWNER_OF(0) || owner == XO_OWNER_OF(1)));
    while (InterlockedExchange(&heap_lock, 1)) YieldProcessor();
    for (u32 i = 0, found = 0; i < BLOCKS && at == BLOCKS; ++i) {
        found = block_owner[i] ? 0 : found + 1u;
        if (found == wanted) at = i + 1u - wanted;
    }
    MUST(at < BLOCKS);
    for (u32 i = 0; i < wanted; ++i) block_owner[at + i] = owner;
    block_run[at] = wanted;
    InterlockedExchange(&heap_lock, 0);
    return block(at);
}
static void heap_give(u32 place) {
    u32 at = (place - XO_LEND_BASE) / XO_BLOCK_BYTES;
    MUST(at < BLOCKS && block_run[at] && place == (u32)block(at));
    memset(block(at), 0xee, block_run[at] * XO_BLOCK_BYTES);
    while (InterlockedExchange(&heap_lock, 1)) YieldProcessor();
    for (u32 i = 0; i < block_run[at]; ++i) block_owner[at + i] = 0;
    block_run[at] = 0;
    InterlockedExchange(&heap_lock, 0);
}
static void heap_give_all(u32 owner) {
    for (u32 i = 0; i < BLOCKS; ++i) if (block_run[i] && block_owner[i] == owner) heap_give((u32)block(i));
}
void xo_spread_fill(volatile u32 *to, u32 words, u32 value) { for (u32 i = 0; i < words; ++i) to[i] = value; }
/* Whose memory it is: the program plus one, or 0. */
static u32 owner_of(u32 memory) {
    for (u32 p = 0; p < XO_PROGRAMS; ++p) if (memory - AREA(p) < AREA_BYTES) return p + 1u;
    u32 at = (memory - XO_LEND_BASE) / XO_BLOCK_BYTES;
    if (memory < XO_LEND_BASE || at >= BLOCKS || !block_owner[at]) return 0;
    return block_owner[at] == XO_OWNER_OF(0) ? 1u : 2u;
}

/* ---- the processor */
#define FOUND 0x1111u
#define SET 0x2222u
static volatile LONG core_reg[4] = {FOUND, FOUND, FOUND, FOUND}, translating[8];
static u32 kept[8];
static volatile LONG setups, restores, drops;
static struct { u32 reached, by_tables, unused[30]; } counted[8];
static volatile LONG unwilling;                      /* A thread that never ends what puts it back. */
/* What each core remembers: the page as the program sees it, and where it is. Not which program it is of. */
#define REMEMBERED 64u
static volatile u32 remembered[4][REMEMBERED];
static void forget(void) { for (u32 i = 0; i < REMEMBERED; ++i) remembered[self / 2][i] = 0; }
u32 xo_cpu_thread(void) { return self; }
static u32 any(void) { u32 m = 0; for (u32 t = 0; t < 8; ++t) m |= translating[t] ? 1u << t : 0; return m; }
/* Nothing of this core's, and nothing of this thread's program, translates. */
static void quiet(const char *what) {
    u32 mine = xo_team_claimed(self);
    if (!mine) FAIL("thread %u is %s for nobody", self, what);
    for (u32 t = 0; t < 8; ++t)
        if (translating[t] && (t / 2 == self / 2 || xo_team_claimed(t) == mine)) FAIL("thread %u %s while %u translates", self, what, t);
}
void xo_vm_setup(void) {
    quiet("set up");
    if (xo_vm_tables[self][3] != 0xffffffffu || xo_vm_program[self] + 1u != xo_team_claimed(self)) FAIL("set up before its table");
    kept[self] = core_reg[self / 2]; core_reg[self / 2] = SET; forget(); InterlockedIncrement(&setups);
}
void xo_vm_restore(void) {
    quiet("put back");
    while (unwilling == (LONG)self) SwitchToThread();
    core_reg[self / 2] = kept[self]; forget(); InterlockedIncrement(&restores);
}
void xo_vm_drop(void) { forget(); InterlockedIncrement(&drops); }
void xo_flush_code(u32 a, u32 b) { (void)a; (void)b; }
static void xo_mmio_write64be(u32 a, u32 h, u32 l) { MUST(a == 0x50008u + self * 0x1000u && !h && l == 0x7c); }
static u32 masked_of[8], timer_of[8];
#define masked masked_of[self]
#define timer timer_of[self]
void xo_cpu_irq_off(void) { masked = 1; }
void xo_cpu_dec_set(u32 v) { timer = v; }
void xo_cpu_hdec_set(u32 v) { (void)v; }
u32 xo_cpu_msr(u32 *high) { (void)high; return 1; }
u32 xo_cpu_lpcr(u32 *high) { (void)high; return 2; }
u32 xo_cpu_hid6(u32 *high) { *high = 3; return 0; }
u32 xo_cpu_tscr(u32 *high) { (void)high; return 4; }
void xo_irq_user_reset(u32 thread) { if (xo_team_claimed(thread)) FAIL("the measures of thread %u, which is a program's", thread); }
const u32 xo_vm_stub[3] = {1}, xo_user_stub[3] = {2}, xo_vector_stub[3] = {3};
static const u32 *volatile vector_at[16] = {[3] = xo_vector_stub, [4] = xo_vector_stub, [12] = xo_vector_stub};
static volatile LONG installs;
static void vector_install(u32 v, const u32 *stub) {
    MUST(!self && (v == 0x300u || v == 0x400u || v == 0xc00u));
    if (any()) FAIL("vector %x written while %x translate", v, any());
    vector_at[v >> 8] = stub; InterlockedIncrement(&installs);
}

/* ---- thread 0 carries a request out: none may come while a task runs unless it reads nothing, or (V1.23.0)
 * only data, never a name. */
static u32 data_only(u32 call) {
    return call == XO_REQUEST_SOUND_PCM || call == XO_REQUEST_SOUND_WAITING || call == XO_REQUEST_GFX_BLIT
        || call == XO_REQUEST_GFX_PRESENT || call == XO_REQUEST_DOC_READ || call == XO_REQUEST_ORDERS
        || call == XO_REQUEST_G3D_DRAW || call == XO_REQUEST_G3D_SHOW || call == XO_REQUEST_CLEAR
        || call == XO_REQUEST_LOCATE || call == XO_REQUEST_COLOR || call == XO_REQUEST_PUTS || call == XO_REQUEST_DEC
        || call == XO_REQUEST_HEX;
}
static volatile LONG relayed[XO_PROGRAMS];
static u32 relay(u32 call, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    u32 program = program_of(xo_cpu_thread());
    (void)b; (void)c; (void)d; (void)e; (void)f;
    if (xo_team_claimed(self) != program + 1u || translating[self]) FAIL("request %u for program %u from thread %u", call, program, self);
    InterlockedIncrement(&relayed[program]);
    if (xo_team_running(program) && call != XO_REQUEST_PAD && call != XO_REQUEST_SLEEP && call != XO_REQUEST_UPTIME
        && call != XO_REQUEST_PLAYER_PAD && call != XO_REQUEST_MOUSE && !data_only(call))
        FAIL("request %u carried out while a task runs", call);
    if (call == XO_REQUEST_MEMORY_TAKE) {
        u32 *place = xo_heap_take(a, XO_OWNER_OF(program));
        memset(place, 0, block_run[((u32)place - XO_LEND_BASE) / XO_BLOCK_BYTES] * XO_BLOCK_BYTES);
        return (u32)place;
    }
    if (call == XO_REQUEST_MEMORY_GIVE) {
        if (owner_of(a) != program + 1u) FAIL("program %u gives back memory of %u", program, owner_of(a));
        u32 bytes = block_run[(a - XO_LEND_BASE) / XO_BLOCK_BYTES] * XO_BLOCK_BYTES;
        for (u32 i = 0; i < REMEMBERED; ++i)
            if (remembered[self / 2][i] && (remembered[self / 2][i] << 16) - a < bytes) FAIL("core %u still remembers memory given back", self / 2);
        heap_give(a);
        return 0;
    }
    return 1;
}

/* ---- problem state */
static void *way_out_of[8][5];
static u32 exit_code_of[8], inside_of[8];
#define way_out way_out_of[self]
#define exit_code exit_code_of[self]
#define inside inside_of[self]
__declspec(noinline) void xo_user_exit(u32 code) { MUST(inside); exit_code = code; InterlockedExchange(&translating[self], 0); __builtin_longjmp(way_out, 1); }
static void check(void) {                           /* At any time in problem state. */
    u32 mine = xo_team_claimed(self), other = xo_team_claimed(self ^ 1u);
    if (core_reg[self / 2] != SET) FAIL("thread %u translates with the settings put back", self);
    if (!mine || mine != xo_vm_program[self] + 1u || mine != program_of(self) + 1u) FAIL("thread %u works for nobody, or for another program", self);
    if (other && other != mine) FAIL("two programs on core %u", self / 2);
    if (vector_at[3] != xo_vm_stub || vector_at[4] != xo_vm_stub || vector_at[12] != xo_user_stub) FAIL("the vectors of thread %u are gone", self);
}
/* A read or a write of the running code's: where it goes, or 0 (a fault). */
static u32 *reach(u32 address) {
    u32 page = (address - XO_VM_USER_BASE) / XO_VM_USER_PAGE, memory;
    check();
    MUST(translating[self]);
    if (address < XO_VM_USER_BASE || address >= XO_VM_USER_END) return 0;
    volatile u32 *entry = &remembered[self / 2][page % REMEMBERED];
    u32 known = *entry;
    ++counted[self].reached;
    if (known >> 16 == (0x8000u | page)) memory = known << 16;
    else {
        MUST(xo_vm_tables[self][3] == 0xffffffffu);
        u32 word = xo_vm_user_pages[xo_vm_program[self] & 1u][page];        /* As the reload code does. */
        if (!word) return 0;
        MUST((word & 0xffffu) == XO_VM_CACHED);
        ++counted[self].by_tables;
        *entry = 0x80000000u | page << 16 | word >> 16;
        memory = word & 0xffff0000u;
    }
    if (owner_of(memory) != xo_team_claimed(self))
        FAIL("thread %u, of program %u, reaches %x at %x: %u's", self, xo_team_claimed(self), memory, address, owner_of(memory));
    return (u32 *)(memory | (address & 0xffffu));
}
static volatile u32 *at(u32 address) {
    u32 *place = reach(address);
    if (!place) FAIL("thread %u cannot reach %x", self, address);
    return place;
}
/* What the loader leaves in a program's memory, at the same addresses for both. */
#define DATA(offset) (XO_APP_USER_SHIFT + XO_APP_BASE + (offset))
#define IDENTITY 0x1000u                             /* 100 + the program. */
#define WANTED 0x1004u                               /* The tasks it must have; ANY. */
#define ROUNDS 0x1008u
#define ENDLESS 0x100cu
#define NUMBER(i) (0x1100u + 4u * (i))
#define EMPTY 0x2000u                                /* Zeros: an empty text, a place for the pad. */
#define ANY 0xffffffffu
#define TOO_FEW 999u                                 /* The result of a program that has not enough tasks. */
static u32 me(void) { return *at(DATA(IDENTITY)); }

static volatile LONG stubborn;                       /* A thread whose timer does nothing. */
static void tick(void) {                             /* The timer: it looks at its program's `stop`. */
    check();
    if (programs[program_of(self)].stop && stubborn != (LONG)self) xo_user_exit(0xffffffffu);
}
static u32 ask(u32 n, u32 a, u32 b, u32 c) {          /* The "system call". */
    u32 request[7] = {n, a, b, c, 0, 0, 0};
    tick();
    InterlockedExchange(&translating[self], 0);
    u32 answer = xo_user_service(request);
    check();
    InterlockedExchange(&translating[self], 1);
    if (timebase_low() & 8u) tick();                  /* The timer comes when it wants, not always at once. */
    return answer;
}
typedef u32 (*code)(void *);
static u32 my_index(void) {                          /* Its place in its program's team, or XO_TASKS_MOST. */
    u32 index = 0;
    while (index < XO_TASKS_MOST && xo_team_thread(xo_team_claimed(self) - 1u, index) != self) ++index;
    return index;
}
static u32 task_main(void *unused) {
    (void)unused;
    /* The words come back in the task's own stack, through the kernel's check of it. */
    u32 here = XO_TASK_STACK(my_index()) + 0x8000u;
    MUST(!*at(here - 4u) || *at(here - 4u) == me());  /* Its own program's tasks only were there. */
    MUST(ask(XO_REQUEST_TASK_WORK, here, 0, 0) == 1);
    *at(here - 4u) = me();
    return ((code)*at(here))((void *)*at(here + 4u));
}
u32 xo_user_call(u32 entry, u32 stack, u32 vector) {
    (void)vector;                                   /* V1.20.0. */
    u32 index = my_index();
    MUST(masked && timer == XO_IRQ_PERIOD);
    MUST(stack == (index < XO_TASKS_MOST ? XO_TASK_STACK(index) + XO_TASK_STACK_BYTES : XO_APP_USER_SHIFT + XO_APP_END));
    for (u32 i = 0; i < REMEMBERED; ++i) {
        u32 known = remembered[self / 2][i];
        if (known && owner_of(known << 16) != xo_team_claimed(self)) FAIL("core %u still remembers memory of %u", self / 2, owner_of(known << 16));
    }
    if (__builtin_setjmp(way_out)) { inside = 0; timer = 0; return exit_code; }
    inside = 1;
    check();
    InterlockedExchange(&translating[self], 1);
    for (u32 i = 1; i <= 4; ++i) { MUST(!*at(stack - 4u * i)); *at(stack - 4u * i) = 0xdead0000u + i; }
    u32 result = ((code)entry)(0);
    ask(XO_REQUEST_EXIT, result, 0, 0);
    FAIL("exit came back");
    return 0;
}

@KERNEL@

/* ---- programs: the same functions for both, which only know themselves by what is in their memory */
static u32 add(void *p) { u32 n = (u32)p; check(); *at(DATA(NUMBER(n & 3))) = n * 7u + me(); return n * 3u + me(); }
static u32 forever(void *p) { (void)p; InterlockedIncrement((volatile LONG *)at(DATA(ENDLESS))); for (u32 id = me();;) { tick(); MUST(me() == id); } }
static u32 wrong(void *p) { (void)p; for (volatile u32 i = 0; i < 20000; ++i) {} check(); xo_user_exit(XO_USER_FAULT); return 0; }
static u32 strange(void *p) { (void)p; check(); xo_user_exit(XO_USER_INTERRUPTED); return 0; }
static u32 asks(void *p) {
    (void)p;
    volatile LONG *mine = &relayed[me() - 100u];
    LONG before = *mine;
    u32 answers = 0;
    for (u32 n = 1; n < 128; ++n) if (n != XO_REQUEST_TASK_WORK) answers |= ask(n, DATA(EMPTY), 4, 0);
    return answers ? 0 : (*mine == before) + 41u;
}
/* Memory lent to the program: its tag is there, and it can be written. */
static u32 uses(void *p) {
    for (u32 i = 0; i < 64; ++i) MUST(at((u32)p)[i] == me() * 1000u + i);
    *at((u32)p + 0x100u) = me();
    return 5;
}
static u32 cannot(void *p) { return reach((u32)p) ? 0 : 6; }
#define START(f, a) ask(XO_REQUEST_TASK_START, (u32)task_main, (u32)(f), (u32)(a))
#define WAIT_(t) ask(XO_REQUEST_TASK_WAIT, t, 0, 0)
static u32 members(void) {
    u32 n = ask(XO_REQUEST_TASKS, 0, 0, 0), wanted = *at(DATA(WANTED));
    MUST(wanted == ANY || n == wanted);
    return n;
}

static void round_of_work(u32 round, u32 want) {
    u32 task[4] = {0};
    for (u32 i = 0; i < want; ++i) { task[i] = START(add, round * 4u + i); MUST(task[i] == i + 1u); }
    MUST(!START(add, 0));                             /* No more than that. */
    for (u32 i = 0; i < want; ++i) {
        while (round % 3u == 0 && !ask(XO_REQUEST_TASK_DONE, task[i], 0, 0)) {}
        MUST(WAIT_(task[i]) == (round * 4u + i) * 3u + me());
        MUST(*at(DATA(NUMBER(i))) == (round * 4u + i) * 7u + me());
        MUST(!WAIT_(task[i]));
    }
    if (round % 10u == 0) MUST(ask(XO_REQUEST_CLEAR, 0, 0, 0) == 1);
}
static void round_of_memory(u32 round, u32 want) {
    u32 bytes = XO_BLOCK_BYTES * (1u + round % 3u), m = ask(XO_REQUEST_MEMORY_TAKE, bytes, 0, 0);
    MUST(m >= XO_LEND_BASE + XO_USER_HEAP_SHIFT);
    for (u32 page = 0; page < bytes; page += XO_BLOCK_BYTES)
        for (u32 i = 0; i < XO_BLOCK_BYTES / 4u; i += 509u) { MUST(!*at(m + page + 4u * i)); *at(m + page + 4u * i) = me(); }
    for (u32 i = 0; i < 64; ++i) at(m)[i] = me() * 1000u + i;
    if (want) {
        u32 t = START(uses, m);
        MUST(WAIT_(t) == 5 && *at(m + 0x100u) == me());
    }
    for (u32 i = 1; i < 64; ++i) MUST(at(m)[i] == me() * 1000u + i);
    ask(XO_REQUEST_MEMORY_GIVE, m, 0, 0);
    MUST(!reach(m));
    MUST(!ask(XO_REQUEST_PUTS, m, 0, 0));             /* Nor does the kernel read it for the program. */
    if (want) {
        u32 t = START(cannot, m);
        MUST(WAIT_(t) == 6);
    }
}
static u32 p_rounds(void *u) {                        /* Shares work again and again. */
    u32 want = members(), rounds = *at(DATA(ROUNDS));
    (void)u;
    for (u32 round = 0; round < rounds; ++round) { MUST(members() == want); round_of_work(round, want); }
    return 900u + me();
}
static u32 p_memory(void *u) {
    u32 want = members();
    (void)u;
    for (u32 round = 0; round < 12; ++round) { round_of_memory(round, want); round_of_work(round, want); }
    return 66;
}
static u32 p_leaves(void *u) {
    u32 want = members();
    (void)u;
    for (u32 i = 0; i < want; ++i) MUST(START(forever, 0));
    while (*at(DATA(ENDLESS)) < want) check();
    return 4321;
}
static u32 p_waits_fault(void *u) { (void)u; if (!members()) return TOO_FEW; u32 t = START(wrong, 0); WAIT_(t); FAIL("a faulty task was waited for"); return 1; }
static u32 p_works_fault(void *u) { (void)u; if (!members()) return TOO_FEW; START(wrong, 0); for (;;) tick(); }
static u32 p_works_strange(void *u) { (void)u; if (members() < 2) return TOO_FEW; START(forever, 0); START(strange, 0); for (;;) tick(); }
static u32 p_own_fault(void *u) { (void)u; START(forever, 0); START(forever, 0); check(); xo_user_exit(XO_USER_FAULT); return 0; }
static u32 p_waits_forever(void *u) { (void)u; if (!members()) return TOO_FEW; u32 t = START(forever, 0); WAIT_(t); FAIL("came back"); return 1; }
static u32 p_endless(void *u) { return forever(u); }
static u32 p_guarded(void *u) {
    (void)u;
    if (!members()) return TOO_FEW;
    MUST(ask(XO_REQUEST_CLEAR, 0, 0, 0) == 1);
    u32 t = START(forever, 0), seen = 0;
    while (!*at(DATA(ENDLESS))) check();
    volatile LONG *mine = &relayed[me() - 100u];
    LONG before = *mine;
    for (u32 n = 0; n < 128; ++n) {
        if (n == XO_REQUEST_EXIT || (n >= XO_REQUEST_TASKS && n <= XO_REQUEST_TASK_WORK)) continue;
        if (ask(n, DATA(EMPTY), 4, 0)) {
            ++seen;
            MUST(n == XO_REQUEST_PAD || n == XO_REQUEST_SLEEP || n == XO_REQUEST_UPTIME || n == XO_REQUEST_MOUSE
                 || data_only(n));
        }
    }
    MUST(*mine - before == (LONG)seen && seen >= 4);           /* V1.14.0: the mouse too; V1.23.0: data, as asked. */
    (void)t;
    return 55;
}
static u32 p_asking_task(void *u) { (void)u; if (!members()) return TOO_FEW; u32 t = START(asks, 0); return WAIT_(t); }
/* Runs until it is let go, while the other one starts, ends, fails. */
static volatile LONG let_go, turns;
static u32 p_companion(void *u) {
    u32 want = members(), id = me();
    (void)u;
    for (u32 round = 0; !let_go; ++round) {
        round_of_memory(round, want);
        round_of_work(round, want);
        MUST(me() == id && members() == want);
        InterlockedIncrement(&turns);
    }
    return 7000u + id;
}

/* What each must give: its result, what the kernel says of its tasks, the tasks it needs. */
static const struct kind { code entry; u32 result, why, needs, stopped; } kinds[] = {
    {p_rounds, 0, 0, 0, 0}, {p_memory, 66, 0, 0, 0}, {p_leaves, 4321, 0, 0, 0},
    {p_waits_fault, 0xffffffffu, XO_USER_FAULT, 1, 0}, {p_works_fault, 0xffffffffu, XO_USER_FAULT, 1, 0},
    {p_works_strange, 0xffffffffu, XO_USER_INTERRUPTED, 2, 0}, {p_own_fault, XO_USER_FAULT, 0, 0, 0},
    {p_waits_forever, 0xffffffffu, 0, 1, 1}, {p_endless, 0xffffffffu, 0, 0, 1}, {p_guarded, 55, 0, 1, 0},
    {p_asking_task, 42, 0, 1, 0},
};
#define KINDS (sizeof kinds / sizeof *kinds)

/* What thread 0 found at the end of one that had `size` members. One that is also stopped from the pad may be
 * stopped before it sees that it has too few. */
static void expect(u32 p, const struct kind *k, u32 size, u32 result, u32 thread, u32 why) {
    u32 few = size < k->needs, wanted = few ? TOO_FEW : k->entry == p_rounds ? 1000u + p : k->result;
    if ((result != wanted && !(few && k->stopped && result == 0xffffffffu)) || why != (few ? 0 : k->why) || !thread != !why)
        FAIL("program %u, kind %u, %u members: result %u, why %x, thread %u", p, (u32)(k - kinds), size, result, why, thread);
}

/* ---- thread 0 */
static u32 begin(u32 p, code entry, u32 tasks, u32 wanted, u32 rounds) {
    u32 *area = (u32 *)AREA(p);
    MUST(!programs[p].running);
    memset(area, 0, 0x4000);
    memset((u8 *)area + AREA_BYTES - 64u, 0xa5, 64);
    area[IDENTITY / 4u] = 100u + p;
    area[WANTED / 4u] = wanted;
    area[ROUNDS / 4u] = rounds;
    return user_start(p, (u32)entry, tasks);
}
/* As run_program: the thread that did not go, or 100 + the thread of a task's fault. */
static u32 finish(u32 p, u32 *why) {
    u32 thread = team_close(p);
    *why = 0;
    if (thread) return thread;
    thread = xo_team_fault(p, why);
    user_end(p);
    heap_give_all(XO_OWNER_OF(p));
    return thread ? 100u + thread : 0;
}
static u32 run(u32 p, code entry, u32 tasks, u32 stop_after_ms, u32 *thread, u32 *why) {
    u32 result = 0, stopped = 0, start = GetTickCount(), own = begin(p, entry, tasks, programs_open() ? tasks != 0 : tasks, 300);
    MUST(own);
    while (!xo_smp_done(own, &result)) {
        if (stop_after_ms && !stopped && GetTickCount() - start >= stop_after_ms) { programs[p].stop = 1; stopped = 1; }
        if (GetTickCount() - start > 20000) FAIL("the program does not end");
        Sleep(0);
    }
    *thread = finish(p, why);
    return result;
}
static void clean(const char *what) {                /* Whatever is no program's is as it was found. */
    for (u32 t = 2; t < 6; ++t) {
        if (xo_team_claimed(t)) continue;
        if (translating[t]) FAIL("%s: thread %u still translates", what, t);
        if (user_stage[t] != USER_NONE && user_stage[t] != USER_GONE) FAIL("%s: thread %u at step %u", what, t, user_stage[t]);
        for (u32 i = 0; i < 16; ++i) if (xo_vm_tables[t][i]) FAIL("%s: thread %u keeps a table", what, t);
        if (xo_vm_program[t]) FAIL("%s: thread %u keeps its program", what, t);
        if ((xo_smp_busy() & ~(u32)keep_busy) >> t & 1u) FAIL("%s: thread %u is still busy", what, t);
        if (!xo_team_claimed(t ^ 1u) && core_reg[t / 2] != FOUND) FAIL("%s: core %u not put back", what, t / 2);
    }
    for (u32 p = 0; p < XO_PROGRAMS; ++p) {
        if (programs[p].running) continue;
        for (u32 i = 0; i < BLOCKS; ++i) if (block_owner[i] == XO_OWNER_OF(p)) FAIL("%s: program %u keeps memory", what, p);
        for (u32 i = 0; i < XO_VM_USER_PAGES; ++i) if (xo_vm_user_pages[p][i]) FAIL("%s: program %u keeps a page", what, p);
    }
    if (programs_open()) return;
    if (any() || setups != restores) FAIL("%s: %x translate, %ld set up, %ld put back", what, any(), setups, restores);
    if (vector_at[3] != xo_vector_stub || vector_at[4] != xo_vector_stub || vector_at[12] != xo_vector_stub) FAIL("%s: the report has not its vectors", what);
}

static void one_at_a_time(u32 p) {
    u32 thread = 0, why = 0, r;
    for (u32 tasks = 0; tasks <= 3; ++tasks) {
        r = run(p, p_rounds, tasks, 0, &thread, &why); MUST(r == 1000 + p && !thread); clean("rounds");
        r = run(p, p_leaves, tasks, 0, &thread, &why); MUST(r == 4321 && !thread); clean("leaves");
        r = run(p, p_memory, tasks, 0, &thread, &why); MUST(r == 66 && !thread); clean("memory");
    }
    for (u32 i = 0; i < 25; ++i) { r = run(p, p_waits_fault, 3, 0, &thread, &why); MUST(r == 0xffffffffu && thread == 104 && why == XO_USER_FAULT); clean("fault, waiting"); }
    r = run(p, p_works_fault, 3, 0, &thread, &why); MUST(r == 0xffffffffu && thread == 104 && why == XO_USER_FAULT); clean("fault, working");
    r = run(p, p_works_strange, 3, 0, &thread, &why); MUST(r == 0xffffffffu && thread == 103 && why == XO_USER_INTERRUPTED); clean("interrupted");
    r = run(p, p_own_fault, 3, 0, &thread, &why); MUST(r == XO_USER_FAULT && !thread); clean("own fault");
    r = run(p, p_waits_forever, 3, 15, &thread, &why); MUST(r == 0xffffffffu && !thread); clean("stopped from the pad");
    r = run(p, p_guarded, 3, 0, &thread, &why); MUST(r == 55 && !thread); clean("guarded");
    r = run(p, p_asking_task, 3, 0, &thread, &why); MUST(r == 42 && !thread); clean("a task that asks");
    keep_busy = 1 << 4 | 1 << 5;                      /* Only one core is free: it asked for three and is given one. */
    r = begin(p, p_leaves, 3, 1, 0);
    MUST(r == 2 && xo_team_size(p) == 1 && xo_team_thread(p, 0) == 3);
    MUST(!user_start(p, (u32)p_rounds, 0));           /* Not while it runs: nothing of it changes. */
    while (!xo_smp_done(2, &r)) Sleep(0);
    MUST(r == 4321 && !finish(p, &why)); clean("one core only");
    keep_busy = 1 << 2 | 1 << 3 | 1 << 4 | 1 << 5;
    MUST(!begin(p, p_rounds, 3, 0, 0) && !finish(p, &why)); clean("no thread");
    keep_busy = 0;
    irq_active = 0; MUST(!begin(p, p_rounds, 3, 0, 0) && !finish(p, &why)); irq_active = 1; clean("no timer");
    MUST(!user_start(XO_PROGRAMS, (u32)p_rounds, 0) && !programs_open()); clean("no such program");
}

/* One runs on, on one core, while the other does all it can, again and again, on the other core. */
static void beside(u32 p, u32 core, u32 size) {
    u32 other = 1u - p, thread = 0, why = 0, r, own;
    let_go = turns = 0;
    keep_busy = core == 1 ? 1 << 4 | 1 << 5 : 1 << 2 | 1 << 3;
    own = begin(p, p_companion, size, size, 0);
    keep_busy = 0;
    MUST(own == 2 * core && xo_team_size(p) == size && xo_team_thread(p, 0) == (size ? own + 1u : 0));
    u32 free = own ^ 6u, written = installs;
    /* The other thread of its core may be free: the other program asks for it all the same. */
    for (u32 tasks = 0; tasks <= 1; ++tasks)
        for (u32 k = 0; k < KINDS; ++k) {
            LONG before = turns;
            r = run(other, kinds[k].entry, tasks ? 3 : 0, kinds[k].stopped ? 5 : 0, &thread, &why);
            expect(other, &kinds[k], tasks, r, thread, why);
            MUST(!thread || thread == 100 + free + 1);
            clean("beside another program");
            for (u32 start = GetTickCount(); turns == before; SwitchToThread())
                if (GetTickCount() - start > 5000) FAIL("the other program stands still");
        }
    keep_busy = 1 << free | 1 << (free ^ 1u);         /* Alone on its core, it leaves a thread free: not for the other one. */
    MUST(!begin(other, p_rounds, 3, 0, 0) && !finish(other, &why)); clean("no core for it");
    keep_busy = 0;
    MUST(installs == written && !xo_smp_done(own, &r));       /* And the vectors were never written again. */
    InterlockedExchange(&let_go, 1);
    while (!xo_smp_done(own, &r)) Sleep(0);
    MUST(r == 7100 + p && !finish(p, &why)); clean("the one that ran on");
}

/* Both start, end, fail and are stopped at any moment, with any number of tasks, whatever threads are free. */
static void at_any_moment(u32 ends) {
    struct { u32 own, kind, tasks, size, began, stop_after, stopped; } s[XO_PROGRAMS] = {0};
    u32 both = 0, refused = 0, shared = 0, ended = 0, why = 0;
    while (ended < ends || s[0].own || s[1].own) {
        for (u32 p = 0; p < XO_PROGRAMS; ++p) {
            u32 now = GetTickCount(), r = 0;
            if (!s[p].own) {
                if (ended >= ends || rand() % 3) continue;
                u32 k = rand() % KINDS, tasks = rand() % 4, could = 0, most = 0;
                keep_busy = rand() % 2 ? 0 : rand() & 0x3c;
                for (u32 t = 5; t >= 2; --t)          /* The first thread it can have, and how many. */
                    if (!(xo_smp_busy() >> t & 1u) && !xo_team_claimed(t) && !xo_team_claimed(t ^ 1u)) { could = t; ++most; }
                u32 own = begin(p, kinds[k].entry, tasks, ANY, 60);
                keep_busy = 0;
                if (own != could) FAIL("started on thread %u, not %u", own, could);
                if (!own) { ++refused; MUST(!finish(p, &why)); clean("refused"); continue; }
                u32 size = xo_team_size(p);
                MUST(size == (tasks < most - 1u ? tasks : most - 1u));
                s[p].own = own; s[p].kind = k; s[p].size = size; s[p].began = now; s[p].stopped = 0;
                s[p].stop_after = kinds[k].stopped ? rand() % 8 : 0;
                if (s[1 - p].own) ++both;
                if (s[1 - p].own && size && s[1 - p].size) ++shared;
            } else if (xo_smp_done(s[p].own, &r)) {
                u32 thread = finish(p, &why);
                expect(p, &kinds[s[p].kind], s[p].size, r, thread, why);
                s[p].own = 0; ++ended;
                clean("at any moment");
            } else if (kinds[s[p].kind].stopped && !s[p].stopped && now - s[p].began >= s[p].stop_after) {
                programs[p].stop = 1; s[p].stopped = 1;
            } else if (now - s[p].began > 20000) FAIL("program %u, kind %u, does not end", p, s[p].kind);
        }
        SwitchToThread();
    }
    printf("at any moment: %u ends, %u starts beside the other, %u with tasks on both sides, %u refused\n", ended, both, shared, refused);
    MUST(both > ends / 8 && shared && refused);
}

/* A program that does not stop keeps its core, its memory and the vectors; the other one goes on as before. */
static void one_is_lost(u32 p) {
    u32 other = 1u - p, why = 0, thread = 0, r, own, held = 0;
    keep_busy = 1 << 4 | 1 << 5;
    own = begin(p, p_endless, 1, 1, 0);
    keep_busy = 0;
    MUST(own == 2);
    stubborn = 2;
    while (!*(volatile u32 *)(AREA(p) + ENDLESS)) Sleep(0);
    programs[p].stop = 1;
    Sleep(20);
    for (u32 i = 0; i < BLOCKS; ++i) held += block_owner[i] == XO_OWNER_OF(p);
    MUST(!xo_smp_done(own, &r) && translating[2] && held == 1);
    for (u32 k = 0; k < KINDS; ++k) {
        r = begin(other, kinds[k].entry, 3, 1, 60);
        MUST(r == 4 && xo_team_size(other) == 1 && xo_team_thread(other, 0) == 5);
        if (kinds[k].stopped) { pause_ms(2); programs[other].stop = 1; }
        for (u32 start = GetTickCount(); !xo_smp_done(4, &r); Sleep(0)) if (GetTickCount() - start > 20000) FAIL("kind %u does not end", k);
        thread = finish(other, &why);
        expect(other, &kinds[k], 1, r, thread, why);
        clean("beside a lost program");
        MUST(translating[2] && xo_team_claimed(2) == p + 1u && xo_team_claimed(3) == p + 1u && programs[p].stop);
    }
    u32 still = 0;
    for (u32 i = 0; i < BLOCKS; ++i) still += block_owner[i] == XO_OWNER_OF(p);
    MUST(still == held && programs_open() == 1);
    stubborn = 0;                                     /* It stops after all, and everything is put back. */
    while (!xo_smp_done(own, &r)) Sleep(1);
    MUST(r == 0xffffffffu && !finish(p, &why)); clean("a program that was lost");
}

static void does_not_go(u32 p) {
    u32 thread, why, r, own;
    LONG before = restores;
    hurry = 5;
    /* A task that does not stop: nothing is put back, its thread is named; once it stops, all is. */
    stubborn = 4;
    own = begin(p, p_leaves, 3, 3, 0);
    while (!xo_smp_done(own, &r)) Sleep(1);
    MUST(r == 4321 && restores == before);
    thread = team_close(p);
    MUST(thread == 4 && restores == before && core_reg[2] == SET);
    /* What the measures would say: the task's thread inside, the program's out, the others ready. */
    MUST(lost_why == LOST_TASK && user_stage[4] == USER_INSIDE && user_stage[2] == USER_OUT);
    MUST(user_stage[3] == USER_READY && user_stage[5] == USER_READY);
    MUST(user_registers[4].msr == 1 && user_registers[4].lpcr == 2 && user_registers[4].hid6 == 3 && user_registers[4].tscr == 4);
    MUST(team_close(p) == 4 && restores == before);
    MUST(!begin(1u - p, p_rounds, 0, 0, 0) && !finish(1u - p, &why));       /* No core is left for the other. */
    stubborn = 0;
    Sleep(50);
    MUST(team_close(p) == 0);
    /* The program's own thread gave up waiting, and put nothing back: its members did, the last of them first. */
    MUST(restores - before == 3 && core_reg[1] == FOUND && core_reg[2] == FOUND && !any());
    user_end(p);
    heap_give_all(XO_OWNER_OF(p));
    setups = restores = 0;
    /* The program waits for such a task: it is stopped all the same, and the task is named. */
    stubborn = 4;
    own = begin(p, p_waits_forever, 3, 3, 0);
    while (!*(volatile u32 *)(AREA(p) + ENDLESS)) Sleep(0);
    programs[p].stop = 1;
    for (u32 start = GetTickCount(); !xo_smp_done(own, &r); SwitchToThread())
        if (GetTickCount() - start > 3000) FAIL("a program waits for ever for its task");
    MUST(r == 0xffffffffu && team_close(p) == 4 && lost_why == LOST_TASK);
    stubborn = 0;
    Sleep(50);
    MUST(!finish(p, &why));
    setups = restores = 0;
    /* A member that does not finish leaving: it is named, and told apart from a task that runs on. */
    unwilling = 5;
    own = begin(p, p_rounds, 3, 3, 100);
    while (!xo_smp_done(own, &r)) Sleep(1);
    MUST(r == 1000 + p && team_close(p) == 5 && lost_why == LOST_MEMBER);
    MUST(user_stage[5] == USER_LEAVING && user_stage[2] == USER_GONE && user_stage[3] == USER_READY && user_stage[4] == USER_READY);
    unwilling = 0;
    Sleep(50);
    MUST(!finish(p, &why));
    clean("a member slow to leave");
    hurry = 1;
}

int main(int argc, char **argv) {
    u32 rounds = argc > 1 ? atoi(argv[1]) : 10;
    srand(argc > 2 ? atoi(argv[2]) : 1);
    key = TlsAlloc();
    MUST(VirtualAlloc((void *)XO_LEND_BASE, BLOCKS * XO_BLOCK_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) == (void *)XO_LEND_BASE);
    for (u32 p = 0; p < XO_PROGRAMS; ++p)
        MUST(VirtualAlloc((void *)AREA(p), AREA_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) == (void *)AREA(p));
    memset((void *)XO_LEND_BASE, 0xee, BLOCKS * XO_BLOCK_BYTES);
    for (u32 t = 1; t < 6; ++t) CreateThread(0, 0, worker, (void *)t, 0, 0);
    for (u32 n = 0; n < rounds; ++n) {
        for (u32 p = 0; p < XO_PROGRAMS; ++p) {
            one_at_a_time(p);
            beside(p, 1, p);
            beside(p, 2, 1u - p);
            one_is_lost(p);
        }
        at_any_moment(250);
    }
    u32 reached = 0, by_tables = 0;
    for (u32 t = 0; t < 8; ++t) { reached += counted[t].reached; by_tables += counted[t].by_tables; }
    printf("rules kept: %u rounds, %ld set up, %ld put back, %ld forgotten, %ld + %ld relayed, %u reached, %u of them by the tables\n",
           rounds, setups, restores, drops, relayed[0], relayed[1], reached, by_tables);
    for (u32 p = 0; p < XO_PROGRAMS; ++p) does_not_go(p);
    printf("ALL GOOD\n");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}
'''

MAIN, TEAM, VM, USER = "kernel/main.c", "kernel/team.c", "kernel/vm.c", "kernel/user.c"
# Protections taken out: name, file, what is there, what is put instead. QUICK: tried with the other tests.
QUICK = ("two programs on a core", "vectors put back too soon", "one table for both",
         "its end frees the other's threads", "memory taken for the first one")
FAULTS = [
    # ---- V1.23.0: while a task runs, data only, never a name
    ("a save while a task runs", TEAM, "    case XO_REQUEST_G3D_SHOW:\n        return 1;",
     "    case XO_REQUEST_G3D_SHOW:\n    case XO_REQUEST_SAVE_READ:\n        return 1;"),
    ("the image taken while a task runs", TEAM, "    case XO_REQUEST_ORDERS:\n",
     "    case XO_REQUEST_ORDERS:\n    case XO_REQUEST_GFX_START:\n"),
    # ---- two programs (step 7)
    ("two programs on a core", TEAM, "if (neighbour && neighbour != program + 1u) return 0;", ""),
    ("a thread given twice", TEAM, "thread > LAST_THREAD || claims[thread]) return 0;", "thread > LAST_THREAD) return 0;"),
    ("vectors put back too soon", MAIN, "    programs[program].running = 0;\n    if (!programs_open()) {",
     "    programs[program].running = 0;\n    {"),
    ("vectors written again", MAIN, "    if (!programs_open()) {                     /* Another one already needs them. */", "    {"),
    ("one table for both", VM, "xo_vm_program[thread] = there ? program : 0;", "xo_vm_program[thread] = 0;"),
    ("its end frees the other's threads", TEAM, "if (claims[thread] == program + 1u) claims[thread] = 0;", "claims[thread] = 0;"),
    ("memory taken for the first one", MAIN,
     "(u32)xo_heap_take_above(tasks * XO_TASK_STACK_BYTES, XO_OWNER_OF(program), XO_LEND_BASE) : 0;",
     "(u32)xo_heap_take_above(tasks * XO_TASK_STACK_BYTES, XO_OWNER_OF(0), XO_LEND_BASE) : 0;"),
    ("every thread counts as the first one's", MAIN, "    return program < XO_PROGRAMS ? program : 0;\n}", "    return 0;\n}"),
    ("its end stops the first one", MAIN, "    u32 thread, unused = 0, start = timebase_low();\n    programs[program].stop = 1;",
     "    u32 thread, unused = 0, start = timebase_low();\n    programs[program].stop = programs[0].stop = 1;"),
    ("its fault stops the first one", MAIN, "if (fault) programs[program].stop = 1;", "if (fault) programs[program].stop = programs[0].stop = 1;"),
    ("its start lets the first one go on", MAIN, "    programs[program].stop = 0;\n    programs[program].entry = entry;",
     "    programs[program].stop = programs[0].stop = 0;\n    programs[program].entry = entry;"),
    ("its end takes the first one's pages", MAIN, "    xo_user_reset(program);\n    xo_team_reset(program);",
     "    xo_user_reset(0);\n    xo_user_reset(program);\n    xo_team_reset(program);"),
    ("a program started twice", MAIN, "if (!base || programs[program].running) return 0;", "if (!base) return 0;"),
    ("requests judged as the first one's", MAIN, "if (!xo_team_may(program, thread, request[0])) return 0;",
     "if (!xo_team_may(0, thread, request[0])) return 0;"),
    ("the second one's area for both", MAIN, "xo_vm_user_map(program, XO_APP_USER_SHIFT + XO_APP_BASE, base, bytes,",
     "xo_vm_user_map(program, XO_APP_USER_SHIFT + XO_APP_BASE, xo_app_base(1), bytes,"),
    # ---- tasks (step 6)
    ("a member put back while another runs", MAIN, "if (!xo_team_running(program)) user_unready(thread);", "user_unready(thread);"),
    ("members let go before the tasks end", MAIN,
     "    while ((thread = xo_team_running(program)) != 0 && timebase_low() - start < 2u * XO_TIMEBASE_HZ) {}\n    if (thread) return thread;", ""),
    ("members let go in their order", MAIN, "for (u32 index = xo_team_size(program); index--;) {",
     "for (u32 index = 0; index < xo_team_size(program); ++index) {"),
    ("members not waited for", MAIN,
     "        for (u32 ms = 0; ms < 1000u && !xo_team_is_ready(program, index); ++ms) xo_delay_ms(1);\n"
     "        if (!xo_team_is_ready(program, index)) return 0;\n", ""),
    ("a task starts with what its core remembers", MAIN, "        xo_vm_drop();\n        xo_cpu_hdec_set(0x7fffffffu);",
     "        xo_cpu_hdec_set(0x7fffffffu);"),
    ("memory given back and still remembered", MAIN, "        if (!place) return 0;\n        xo_vm_drop();", "        if (!place) return 0;"),
    ("a task may ask", TEAM, "        return request == XO_REQUEST_EXIT || request == XO_REQUEST_TASK_WORK;", "        return 1;"),
    ("all is served while a task runs", TEAM, "    if (!xo_team_running(program)) return 1;", "    return 1;"),
    ("a wait that nothing ends", MAIN, "            if (programs[program].stop) xo_user_exit(0xffffffffu);\n            xo_smp_pause();",
     "            xo_smp_pause();"),
    ("a fault of a task is waited for", MAIN, "        if (programs[program].stop) xo_user_exit(0xffffffffu);      /* It may have ended on a fault. */\n", ""),
    ("its tasks do not end with it", MAIN, "    programs[program].stop = 1;\n    for (u32 start = timebase_low();", "    for (u32 start = timebase_low();"),
]


def build(name, changes=()):
    """The program, with `changes` (file, old, new) made to the kernel's text first."""
    texts = {path: (ROOT / path).read_text(encoding="utf-8") for path in (MAIN, TEAM, VM, USER)}
    for path, old, new in changes:
        assert texts[path].count(old) == 1, (path, old, texts[path].count(old))
        texts[path] = texts[path].replace(old, new)
    main = texts[MAIN]
    start = main.index("/* What is kept of each program that can be open")
    records = main[start:main.index("/* The interrupted code is a program without rights", start)]
    start = main.index("u32 xo_user_service(u32 *request) {")
    kernel = main[start:main.index("/* The job: on its own thread, the program from its first instruction", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program, sources = out / (name + ".c"), out / (name + ".exe"), []
    source.write_text(SOURCE.replace("@RECORDS@", records).replace("@KERNEL@", kernel), encoding="utf-8", newline=NL)
    for path in (TEAM, VM, USER):
        sources.append(out / (name + "_" + Path(path).name))
        sources[-1].write_text(texts[path], encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-fno-strict-aliasing",
                             "-I", str(ROOT / "include"), str(source), *map(str, sources), "-o", str(program)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr
    return program


def play(program, rounds=1, seed=1):
    """Its exit code (3: a rule is broken; None: it did not end) and what it says."""
    try:
        result = subprocess.run([str(program), str(rounds), str(seed)], capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return None, ""
    return result.returncode, result.stdout


def try_fault(number):
    name, *change = FAULTS[number]
    return name, play(build("team_threads_fault%d" % number, [change]), rounds=3)


@unittest.skipUnless(os.name == "nt", "a Windows program")
class ThreadsTests(unittest.TestCase):
    def test_every_rule_holds_with_real_threads(self):
        code, said = play(build("team_threads"), 2)
        self.assertEqual(code, 0, said)
        self.assertTrue(said.rstrip().endswith("ALL GOOD"), said)

    def test_a_rule_broken_between_two_programs_is_noticed(self):
        names = [fault[0] for fault in FAULTS]
        self.assertEqual(len(set(names)), len(names))
        for name in QUICK:
            _, (code, said) = try_fault(names.index(name))
            self.assertEqual(code, 3, (name, said))
            self.assertIn("BROKEN RULE", said, name)


if __name__ == "__main__":
    if "--faults" in sys.argv:
        for i in range(len(FAULTS)):
            fault, (ended, words) = try_fault(i)
            print("%-45s %s" % (fault, "NOT NOTICED" if ended == 0 else words.strip().split(NL)[-1][:120] or ended), flush=True)
    else:
        unittest.main()
