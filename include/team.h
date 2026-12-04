#ifndef XENONOS_TEAM_H
#define XENONOS_TEAM_H
#include "xenonos.h"
#include "xo_app.h"

/* The threads of the programs without rights (docs/PROTECTION.md, steps 6
 * and 7): which program each one works for, and the tasks of each program.
 *
 * Up to XO_PROGRAMS programs can be open at once. Each has its own team:
 * nothing here is shared between two of them, and every function takes the
 * program first. One that does not exist is refused, and does nothing.
 *
 * Beside its own thread, such a program may have up to XO_TASKS_MOST
 * others, its "members": threads of the kernel's that wait for it in
 * kernel mode and run, without rights and with the program's own pages,
 * the functions it hands them. Here is who may do what and when, in plain
 * words of memory, apart from the processor so that the PC tests run it;
 * kernel/main.c does the rest.
 *
 * Every word has one writer: thread 0, the program's thread (the kernel's
 * side of its requests) or the member itself. */
#define XO_TASK_STACK_BYTES XO_VM_USER_PAGE
/* A stack for each member, one page of the program's, with a page of
 * nothing below it: a task that runs out of stack is a fault. Two programs
 * have theirs at the same addresses, in memory of their own. */
#define XO_TASK_STACK(index) (XO_APP_USER_SHIFT + XO_APP_END + 0x10000u + (index) * 0x20000u)

/* ---- thread 0: which program each thread works for ----
 * The two threads of a core share the translations the processor
 * remembers, and a translation does not say which program it is of: if
 * two programs ran on one core, each could reach the other's memory. A
 * thread is therefore only given to a program when the other thread of its
 * core works for nobody, or for that same program. The kernel's own core
 * (threads 0 and 1) is never given. xo_team_claim returns 0 when it
 * refuses; a thread already given is refused, to its own program too. */
u32 xo_team_claim(u32 program, u32 thread);
u32 xo_team_claimed(u32 thread);                /* The program it works for, plus one; 0: none. */

/* ---- thread 0: a program's team ---- */
/* No thread of its own, no member, no thread given to it: before a program
 * starts, and once all its threads have gone. */
void xo_team_reset(u32 program);
/* The program's own thread, which must have been given to it: before that
 * nothing it asks is served. Returns 0 when it was not. */
u32 xo_team_main(u32 program, u32 thread);
/* One more member, on `thread`, which is given to the program: its index,
 * or XO_TASKS_MOST when the team is full or the thread is refused.
 * xo_team_remove takes the last one off again, and its thread back, when
 * that thread could not be had. */
u32 xo_team_add(u32 program, u32 thread);
void xo_team_remove(u32 program);
u32 xo_team_is_ready(u32 program, u32 index);
u32 xo_team_size(u32 program);
u32 xo_team_thread(u32 program, u32 index);     /* 0 when there is no such member. */
void xo_team_leave(u32 program, u32 index);     /* The member is asked to go. */
/* The thread of the first task the kernel stopped for a fault or an
 * unexpected interrupt, and why (XO_USER_FAULT, XO_USER_INTERRUPTED); 0
 * when there was none. Kept until the next reset. */
u32 xo_team_fault(u32 program, u32 *code);

/* ---- any thread ---- */
/* The thread of a task that has started and not ended, 0 when there is
 * none: nothing of the program's but its own thread is then running, and
 * what its tasks wrote is there for everybody. */
u32 xo_team_running(u32 program);

/* ---- the program's thread, in the kernel's side of its requests ---- */
/* Whether `thread` may ask for `request` now, for that program. A task may
 * only learn what it has to do, and end. While a task runs, what the
 * program hands over could change between the kernel's check and its use:
 * the program may then only ask for what reads none of its memory, and its
 * pages do not change. A thread that was not given to the program may ask
 * for nothing at all. */
u32 xo_team_may(u32 program, u32 thread, u32 request);
/* Hands work(argument) to a member, to be started at `entry`: the task's
 * number, from 1, or 0 when none is free. A member is free once its last
 * task was collected. */
u32 xo_team_start(u32 program, u32 entry, u32 work, u32 argument);
enum { XO_TASK_NONE, XO_TASK_RUNNING, XO_TASK_ENDED };
u32 xo_team_state(u32 program, u32 task);
u32 xo_team_collect(u32 program, u32 task);     /* An ended task's result, and its member is free. */

/* ---- a member's own thread ---- */
struct xo_task {
    u32 entry, stack;                           /* Where it starts, and the end of its stack. */
};
enum { XO_TEAM_WAIT, XO_TEAM_RUN, XO_TEAM_LEAVE };
void xo_team_ready(u32 program, u32 index);
u32 xo_team_next(u32 program, u32 index, struct xo_task *task);
/* What the task running on `thread` has to do: out[0] the function, out[1]
 * its argument. 0, writing nothing, when there is none. */
u32 xo_team_work(u32 program, u32 thread, u32 *out);
/* Its end. `fault`: why the kernel stopped it, or 0. */
void xo_team_end(u32 program, u32 index, u32 result, u32 fault);

#endif
