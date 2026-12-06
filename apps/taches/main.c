/* TACHES.XOA: one program on several processor threads, without rights
 * (docs/PROTECTION.md, step 6).
 *
 *   A     : the same calculation on 1, 2, 3, then 4 threads, then what
 *           tasks share and what they may not ask
 *   Y     : a task writes a word in the kernel's memory
 *   X     : a task reads memory the program has given back
 *   START : a task that needs more than its stack
 *   LB    : a task without end, which the program waits for
 *   RB    : leaves with a task without end still running (result 4321)
 *   B     : leave
 *
 * Y, X and START must each end with the kernel stopping the program and
 * saying which thread it was. After LB, the Guide button's panel must stop
 * it. After each of them the console goes on, and the program starts
 * again as if nothing had happened.
 */
#define XO_APP_TASKS 3
#define XO_APP_NEEDS 9                   /* Tasks (V1.14.0's version 10 not needed). */
#include "xo_app.h"

#define KERNEL_ADDRESS 0x00100000u      /* Where the kernel's first instruction is. */
#define BLOCK 0x10000u                  /* Memory is lent by blocks of 64 KiB. */
#define THREADS (XO_TASKS_MOST + 1u)    /* The program's own, and the tasks. */
#define ITEMS 1200u                     /* Shared equally by 1, 2, 3 or 4. */
#define ROUNDS 200000u
#define HELD 77u
#define LEFT 4321u

/* A cache line each: no two threads write the same one. */
struct part {
    u32 first, count, sum, unused[29];
} __attribute__((aligned(128)));
static struct part parts[THREADS];
static const struct xo_api *kernel;
static volatile u32 go;

static u32 calculate(void *argument) {
    struct part *part = (struct part *)argument;
    u32 sum = 0;
    for (u32 i = 0; i < part->count; ++i) {
        u32 x = (part->first + i) * 0x9e3779b1u | 1u;
        for (u32 round = 0; round < ROUNDS; ++round) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
        }
        sum += x;
    }
    part->sum = sum;
    return sum >> 8;                    /* Never one of the results kept for the kernel. */
}

/* The whole calculation on that many threads: how long it took. */
static u32 shared(const struct xo_api *api, u32 threads, u32 *sum, u32 *good) {
    u32 task[THREADS], started = api->uptime_ms();
    for (u32 i = 0; i < threads; ++i) {
        parts[i].first = i * (ITEMS / threads);
        parts[i].count = ITEMS / threads;
        parts[i].sum = 0;
    }
    for (u32 i = 1; i < threads; ++i) task[i] = api->task_start(calculate, &parts[i]);
    calculate(&parts[0]);
    *good = 1;
    *sum = parts[0].sum;
    for (u32 i = 1; i < threads; ++i) {
        if (!task[i]) {                 /* Not taken: done here, and said. */
            calculate(&parts[i]);
            *good = 0;
        } else if (api->task_wait(task[i]) != parts[i].sum >> 8) {
            *good = 0;
        }
        *sum += parts[i].sum;
    }
    return api->uptime_ms() - started;
}

static void line(const struct xo_api *api, u32 row, u32 color, const char *text) {
    api->locate(row, 0);
    api->color(color);
    api->puts("                                                              ");
    api->locate(row, 0);
    api->puts(text);
}

static void verdict(const struct xo_api *api, u32 row, const char *what, u32 good) {
    line(api, row, good == 2u ? XO_COLOR_GREY : good ? XO_COLOR_GREEN : XO_COLOR_RED, what);
    api->puts(good == 2u ? " : PAS REGARDE ICI" : good ? " : OUI" : " : NON");
}

static u32 pattern(u32 block, u32 i) { return (i + 1u) * 0x01000193u ^ block; }

static u32 fill(void *argument) {
    u32 *words = (u32 *)argument;       /* The first word says which block it is. */
    u32 block = words[0];
    for (u32 i = 0; i < BLOCK / 4u; ++i) words[i] = pattern(block, i);
    return block;
}

/* Memory the program was lent, filled by the tasks, read by the program. */
static u32 memory_shared(const struct xo_api *api) {
    u32 *memory = (u32 *)api->memory_take(XO_TASKS_MOST * BLOCK), task[XO_TASKS_MOST], good = 1;
    if (!memory) return 0;
    for (u32 i = 0; i < api->tasks; ++i) {
        memory[i * (BLOCK / 4u)] = i + 1u;
        task[i] = api->task_start(fill, memory + i * (BLOCK / 4u));
    }
    for (u32 i = 0; i < api->tasks; ++i) {
        if (!task[i] || api->task_wait(task[i]) != i + 1u) {
            good = 0;
            continue;
        }
        for (u32 k = 0; k < BLOCK / 4u; ++k) good &= memory[i * (BLOCK / 4u) + k] == pattern(i + 1u, k);
    }
    api->memory_give(memory);
    return good;
}

/* Runs until the program says so, and asks for services meanwhile: a task
 * is answered 0 to everything. */
static u32 hold(void *argument) {
    (void)argument;
#if defined(__powerpc__)
    u32 answered = kernel->uptime_ms() | (u32)kernel->memory_take(1);
    while (!go) {}
    return answered ? 0 : HELD;
#else
    return HELD;
#endif
}

/* While a task runs, the kernel must refuse the program itself what reads
 * its memory or changes its pages; it must answer again afterwards.
 * 2 where it cannot be known: the PC runs a task before it goes on. */
static u32 refused(const struct xo_api *api) {
    go = 0;
    u32 task = api->task_start(hold, 0);
    if (!task) return 0;
    void *during = api->memory_take(1);
    u32 ended = api->task_done(task), time = api->uptime_ms();      /* This one is served. */
    go = 1;
    u32 result = api->task_wait(task);
    void *after = api->memory_take(1);
    if (during) api->memory_give(during);
    if (after) api->memory_give(after);
#if defined(__powerpc__)
    return !during && !ended && time && result == HELD && after;
#else
    (void)ended;
    (void)time;
    (void)result;
    return 2;
#endif
}

static void measure(const struct xo_api *api) {
    u32 alone = 0, expected = 0;
    for (u32 row = 16; row < 22u; ++row) line(api, row, XO_COLOR_WHITE, "");
    for (u32 threads = 1; threads <= api->tasks + 1u && threads <= THREADS; ++threads) {
        u32 sum = 0, good = 0;
        line(api, 15u + threads, XO_COLOR_WHITE, "CALCUL...");
        api->sleep_ms(50);                              /* The line is shown first. */
        u32 ms = shared(api, threads, &sum, &good);
        if (threads == 1u) {
            alone = ms;
            expected = sum;
        }
        good &= sum == expected;
        line(api, 15u + threads, good ? XO_COLOR_GREEN : XO_COLOR_RED, "");
        api->put_dec(threads);
        api->puts(threads == 1u ? " FIL  : " : " FILS : ");
        api->put_dec(ms);
        api->puts(" MS");
        if (threads > 1u && ms) {
            u32 gain = alone * 100u / ms;
            api->puts(", ");
            api->put_dec(gain / 100u);
            api->puts(gain % 100u < 10u ? ",0" : ",");
            api->put_dec(gain % 100u);
            api->puts(" FOIS PLUS VITE");
        }
        api->puts(good ? ", RESULTAT BON" : ", RESULTAT FAUX");
    }
    if (!api->tasks) {
        line(api, 20, XO_COLOR_AMBER, "LE NOYAU N'A DONNE AUCUNE TACHE : RIEN D'AUTRE A ESSAYER.");
        return;
    }
    verdict(api, 20, "MEMOIRE REMPLIE PAR LES TACHES, RELUE PAR LE PROGRAMME", memory_shared(api));
    verdict(api, 21, "SERVICES REFUSES PENDANT UNE TACHE", refused(api));
}

/* What must not go through. On the PC nothing is tried. */
static u32 poke(void *argument) {
    (void)argument;
#if defined(__powerpc__)
    *(volatile u32 *)KERNEL_ADDRESS = 0;
#endif
    return 1;
}

static u32 touch(void *argument) {
    volatile u32 *word = (volatile u32 *)argument;
    *word = 0x12345678u;
    return *word == 0x12345678u;
}

static u32 read_again(void *argument) {
#if defined(__powerpc__)
    return *(volatile u32 *)argument >> 8;
#else
    (void)argument;
    return 1;
#endif
}

static u32 endless(void *argument) {
    (void)argument;
#if defined(__powerpc__)
    for (;;) __asm__ volatile ("");
#endif
    return 1;
}

/* Each call keeps a kilobyte of its own, which the next one is shown: no
 * two of them can share it. */
static u32 deeper(volatile u32 *before, u32 left) {
    volatile u32 here[256];
    here[left & 255u] = before[left & 255u] + left;
    return left ? deeper(here, left - 1u) + here[left & 255u] : 1u;
}

static u32 too_deep(void *argument) {
    (void)argument;
#if defined(__powerpc__)
    volatile u32 first[256];
    for (u32 i = 0; i < 256u; ++i) first[i] = i;
    return deeper(first, 1000u) >> 8;   /* A megabyte, where there are 64 KiB. */
#else
    (void)deeper;
    return 1;
#endif
}

/* Runs one of them and says it went through, which must never be read on
 * the console. */
static void try(const struct xo_api *api, const char *what, u32 (*work)(void *), void *argument) {
    line(api, 20, XO_COLOR_WHITE, "");
    line(api, 21, XO_COLOR_WHITE, "");
    u32 task = api->task_start(work, argument);
    if (!task) {
        line(api, 20, XO_COLOR_AMBER, "LE NOYAU N'A PAS DONNE DE TACHE.");
        return;
    }
    api->task_wait(task);
#if defined(__powerpc__)
    line(api, 20, XO_COLOR_RED, what);
    api->puts(" : C'EST PASSE !");
#else
    line(api, 20, XO_COLOR_GREY, what);
    api->puts(" : PAS TENTE ICI.");
#endif
}

/* The task's core used this memory: it must have forgotten it. */
static void given_back(const struct xo_api *api) {
    void *memory = api->memory_take(BLOCK);
    u32 task = memory ? api->task_start(touch, memory) : 0;
    line(api, 20, XO_COLOR_WHITE, "");
    line(api, 21, XO_COLOR_WHITE, "");
    if (!task || api->task_wait(task) != 1u) {
        line(api, 20, XO_COLOR_AMBER, "PAS DE MEMOIRE OU PAS DE TACHE : RIEN ESSAYE.");
        if (memory) api->memory_give(memory);
        return;
    }
    line(api, 20, XO_COLOR_GREEN, "MEMOIRE UTILISEE PAR UNE TACHE, PUIS RENDUE...");
    api->sleep_ms(1500);                /* Long enough to be read. */
    api->memory_give(memory);
    try(api, "MEMOIRE RENDUE RELUE", read_again, memory);
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    u32 held = 0xffffffffu;
    kernel = api;
    api->clear();
    line(api, 0, XO_COLOR_TITLE, "TACHES : UN PROGRAMME SUR PLUSIEURS FILS");
    line(api, 2, XO_COLOR_WHITE, "TACHES DONNEES PAR LE NOYAU, EN PLUS DU PROGRAMME : ");
    api->put_dec(api->tasks);
    line(api, 4, XO_COLOR_GREY, "A     : LE MEME CALCUL SUR 1, 2, 3 PUIS 4 FILS");
    line(api, 5, XO_COLOR_GREY, "Y     : UNE TACHE ECRIT DANS LE NOYAU");
    line(api, 6, XO_COLOR_GREY, "X     : UNE TACHE RELIT UNE MEMOIRE RENDUE");
    line(api, 7, XO_COLOR_GREY, "START : UNE TACHE DEPASSE SA PILE");
    line(api, 8, XO_COLOR_GREY, "LB    : UNE TACHE SANS FIN, QUE LE PROGRAMME ATTEND");
    line(api, 9, XO_COLOR_GREY, "RB    : QUITTER EN LAISSANT UNE TACHE SANS FIN");
    line(api, 10, XO_COLOR_GREY, "B     : QUITTER");
    line(api, 12, XO_COLOR_AMBER, "Y, X, START : LE NOYAU DOIT ARRETER CE PROGRAMME.");
    line(api, 13, XO_COLOR_AMBER, "LB : BOUTON GUIDE, PUIS \"ARRETER LE PROGRAMME\".");
    line(api, 14, XO_COLOR_AMBER, "RB : LE PROGRAMME DOIT FINIR AVEC LE RESULTAT 4321.");

    for (;;) {
        u32 buttons = api->pad(&pad) ? pad.buttons : 0, pressed = buttons & ~held;
        held = buttons;
        if (pressed & XO_PAD_B) return 0;
        if (pressed & XO_PAD_A) measure(api);
        if (pressed & XO_PAD_Y) try(api, "ECRITURE DANS LE NOYAU", poke, 0);
        if (pressed & XO_PAD_X) given_back(api);
        if (pressed & XO_PAD_START) try(api, "PILE DEPASSEE", too_deep, 0);
        if (pressed & XO_PAD_LB) {
            line(api, 20, XO_COLOR_AMBER, "UNE TACHE SANS FIN...");
            api->sleep_ms(100);         /* The line is shown before the program waits. */
            try(api, "TACHE SANS FIN", endless, 0);
        }
        if (pressed & XO_PAD_RB) {
            if (api->task_start(endless, 0)) return LEFT;
            line(api, 20, XO_COLOR_AMBER, "LE NOYAU N'A PAS DONNE DE TACHE.");
        }
        api->sleep_ms(20);
    }
}

XO_APP(run);
