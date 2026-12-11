#include "team.h"
#include "user.h"
#include "vm.h"
#include "zones.h"

/* See include/team.h. As in kernel/smp.c, an aligned word is written whole
 * and `sync` orders what one thread writes for the others. */
#ifdef __powerpc__
#define barrier() __asm__ volatile("sync" ::: "memory")
#else
#define barrier() ((void)0)
#endif

_Static_assert(XO_TASK_STACK(0) >= XO_APP_USER_SHIFT + XO_APP_END + XO_VM_USER_PAGE, "nothing below the first stack");
_Static_assert(XO_TASK_STACK(1) >= XO_TASK_STACK(0) + XO_TASK_STACK_BYTES + XO_VM_USER_PAGE, "nothing between the stacks");
_Static_assert(XO_TASK_STACK(XO_TASKS_MOST) <= XO_LEND_BASE + XO_USER_HEAP_SHIFT, "below the memory lent");

/* ---- which program each thread works for: the program plus one ---- */
#define FIRST_THREAD 2u                         /* Threads 0 and 1 are the kernel's own core. */
#define LAST_THREAD 5u
static volatile u32 claims[XO_VM_THREADS];

u32 xo_team_claim(u32 program, u32 thread) {
    if (program >= XO_PROGRAMS || thread < FIRST_THREAD || thread > LAST_THREAD || claims[thread]) return 0;
    u32 neighbour = claims[thread ^ 1u];        /* The other thread of its core. */
    if (neighbour && neighbour != program + 1u) return 0;
    claims[thread] = program + 1u;
    barrier();
    return 1;
}

u32 xo_team_claimed(u32 thread) { return thread < XO_VM_THREADS ? claims[thread] : 0; }

/* ---- the teams ---- */
/* A cache line for each, as the threads' own in kernel/smp.c. */
struct member {
    u32 thread;                                 /* Thread 0. */
    volatile u32 leave;
    volatile u32 wanted, entry, work, argument; /* The program's thread, */
    u32 held;                                   /* held: started, its result not collected yet. */
    volatile u32 ready, done, result, fault;    /* The member. */
} __attribute__((aligned(128)));

static struct {
    struct member members[XO_TASKS_MOST];
    u32 size, main_thread;                      /* Thread 0. */
} teams[XO_PROGRAMS];

static u32 running(const struct member *m) { return m->wanted != m->done; }

/* A member that may be there (its thread takes the job before it counts),
 * or 0. */
static struct member *member(u32 program, u32 index) {
    return program < XO_PROGRAMS && index < XO_TASKS_MOST ? &teams[program].members[index] : 0;
}

void xo_team_reset(u32 program) {
    if (program >= XO_PROGRAMS) return;
    teams[program].size = teams[program].main_thread = 0;
    for (u32 i = 0; i < XO_TASKS_MOST; ++i) {
        struct member *m = &teams[program].members[i];
        m->thread = m->leave = m->wanted = m->entry = m->work = m->argument = 0;
        m->held = m->ready = m->done = m->result = m->fault = 0;
    }
    for (u32 thread = 0; thread < XO_VM_THREADS; ++thread)
        if (claims[thread] == program + 1u) claims[thread] = 0;
    barrier();
}

u32 xo_team_main(u32 program, u32 thread) {
    if (program >= XO_PROGRAMS || xo_team_claimed(thread) != program + 1u) return 0;
    teams[program].main_thread = thread;
    barrier();
    return 1;
}

u32 xo_team_size(u32 program) { return program < XO_PROGRAMS ? teams[program].size : 0; }

u32 xo_team_add(u32 program, u32 thread) {
    u32 size = xo_team_size(program);
    if (size >= XO_TASKS_MOST || !xo_team_claim(program, thread)) return XO_TASKS_MOST;
    teams[program].members[size].thread = thread;
    barrier();
    teams[program].size = size + 1u;
    return size;
}

void xo_team_remove(u32 program) {
    u32 size = xo_team_size(program);
    if (!size) return;
    struct member *m = &teams[program].members[size - 1u];
    teams[program].size = size - 1u;
    claims[m->thread] = 0;
    m->thread = 0;
}

u32 xo_team_is_ready(u32 program, u32 index) {
    return index < xo_team_size(program) && teams[program].members[index].ready;
}

u32 xo_team_thread(u32 program, u32 index) {
    return index < xo_team_size(program) ? teams[program].members[index].thread : 0;
}

void xo_team_leave(u32 program, u32 index) {
    if (index >= xo_team_size(program)) return;
    teams[program].members[index].leave = 1;
    barrier();
}

u32 xo_team_fault(u32 program, u32 *code) {
    for (u32 i = 0; i < xo_team_size(program); ++i) {
        const struct member *m = &teams[program].members[i];
        if (!m->fault) continue;
        *code = m->fault;
        return m->thread;
    }
    return 0;
}

u32 xo_team_running(u32 program) {
    for (u32 i = 0; i < xo_team_size(program); ++i)
        if (running(&teams[program].members[i])) return teams[program].members[i].thread;
    barrier();
    return 0;
}

u32 xo_team_may(u32 program, u32 thread, u32 request) {
    if (xo_team_claimed(thread) != program + 1u || program >= XO_PROGRAMS) return 0;
    if (!teams[program].main_thread || thread != teams[program].main_thread)
        return request == XO_REQUEST_EXIT || request == XO_REQUEST_TASK_WORK;
    if (request == XO_REQUEST_TASK_WORK) return 0;
    if (!xo_team_running(program)) return 1;
    switch (request) {
    case XO_REQUEST_EXIT:
    case XO_REQUEST_TASKS:
    case XO_REQUEST_TASK_START:
    case XO_REQUEST_TASK_DONE:
    case XO_REQUEST_TASK_WAIT:
    case XO_REQUEST_PAD:                        /* Written to, never read. */
    case XO_REQUEST_PLAYER_PAD:                 /* V1.14.0: the same. */
    case XO_REQUEST_MOUSE:
    case XO_REQUEST_SLEEP:
    case XO_REQUEST_UPTIME:
    /* V1.23.0 (the user's "Oui, sans les noms", 7 December 2026, for the video player's decoding on several
     * threads): what takes data only, never a name nor a structure the kernel would read twice, and changes
     * no page: the sound to play, how much is left, the picture to show and the 3D object to draw (numbers),
     * a piece of the document copied into the program's memory, the guide's orders, the console's text (only
     * shown and sent to the journal: the player's measures). A task can at most spoil what its own program
     * sends; a name (a file, a save, a site) still waits, as WIFI.SAV's reason says. */
    case XO_REQUEST_CLEAR:
    case XO_REQUEST_LOCATE:
    case XO_REQUEST_COLOR:
    case XO_REQUEST_PUTS:
    case XO_REQUEST_DEC:
    case XO_REQUEST_HEX:
    case XO_REQUEST_SOUND_PCM:
    case XO_REQUEST_SOUND_WAITING:
    case XO_REQUEST_GFX_BLIT:
    case XO_REQUEST_GFX_PRESENT:
    case XO_REQUEST_DOC_READ:
    case XO_REQUEST_DOC_READ_FAR:               /* V1.40.0. */
    case XO_REQUEST_ORDERS:
    case XO_REQUEST_G3D_DRAW:
    case XO_REQUEST_G3D_SHOW:
    case XO_REQUEST_FILM_SHOW:                  /* V1.25.0: numbers; the picture is read by the chip, never by the kernel. */
        return 1;
    default:
        return 0;
    }
}

u32 xo_team_start(u32 program, u32 entry, u32 work, u32 argument) {
    for (u32 i = 0; i < xo_team_size(program); ++i) {
        struct member *m = &teams[program].members[i];
        if (m->held || m->leave || !m->ready || running(m)) continue;
        m->held = 1;
        m->entry = entry;
        m->work = work;
        m->argument = argument;
        barrier();                              /* And all the program wrote before. */
        m->wanted = m->wanted + 1u;
        barrier();
        return i + 1u;
    }
    return 0;
}

u32 xo_team_state(u32 program, u32 task) {
    if (!task || task > xo_team_size(program) || !teams[program].members[task - 1u].held) return XO_TASK_NONE;
    if (running(&teams[program].members[task - 1u])) return XO_TASK_RUNNING;
    barrier();                                  /* What the task wrote before is seen after. */
    return XO_TASK_ENDED;
}

u32 xo_team_collect(u32 program, u32 task) {
    if (xo_team_state(program, task) != XO_TASK_ENDED) return 0;
    teams[program].members[task - 1u].held = 0;
    return teams[program].members[task - 1u].result;
}

void xo_team_ready(u32 program, u32 index) {
    struct member *m = member(program, index);
    if (!m) return;
    barrier();
    m->ready = 1;
    barrier();
}

u32 xo_team_next(u32 program, u32 index, struct xo_task *task) {
    struct member *m = member(program, index);
    if (!m) return XO_TEAM_LEAVE;
    if (running(m)) {                           /* Given before it is asked to go: that is still to be ended. */
        barrier();
        task->entry = m->entry;
        task->stack = XO_TASK_STACK(index) + XO_TASK_STACK_BYTES;
        return XO_TEAM_RUN;
    }
    return m->leave ? XO_TEAM_LEAVE : XO_TEAM_WAIT;
}

u32 xo_team_work(u32 program, u32 thread, u32 *out) {
    for (u32 i = 0; i < xo_team_size(program); ++i) {
        const struct member *m = &teams[program].members[i];
        if (m->thread != thread || !running(m)) continue;
        out[0] = m->work;
        out[1] = m->argument;
        return 1;
    }
    return 0;
}

void xo_team_end(u32 program, u32 index, u32 result, u32 fault) {
    struct member *m = member(program, index);
    if (!m) return;
    m->result = result;
    if (fault && !m->fault) m->fault = fault;
    barrier();                                  /* And all the task wrote before. */
    m->done = m->wanted;
    barrier();
}
