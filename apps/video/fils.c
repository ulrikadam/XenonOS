/* CINEMA.XOA's threads (V1.23.0, the user's "oui pour les deux correction vidéo": the H.264 of a 720p
 * film decoded on several threads). FFmpeg's frame threads need what POSIX gives; here they get it over
 * the program's tasks (include/xo_app.h, version 9): a thread is a task, run on a stack of its own taken
 * in the program's memory (a task's own is 64 KiB, too small for FFmpeg). While its tasks run, the
 * program itself may ask only for what takes data (V1.23.0, kernel/team.c): the sound, the pictures, the
 * film's bytes, the time, the pad.
 *
 * A mutex is a word taken by turns (an atomic exchange); a condition is a number that each signal moves
 * on, waited for until it moves. A waiter lowers its thread's priority (the processor's hint) while it
 * waits, so that the other thread of its core goes on at full speed. Nothing here asks the kernel for
 * anything but to start a task and wait for its end. */
#include "video.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define FILS_MOST 4
#define PILE_FIL (1u << 20)                     /* A thread's stack: 1 MiB. */

static struct fil {
    void *(*debut)(void *);
    void *argument, *resultat;
    char *pile;
    uint32_t tache;
    int pris;
} fils[FILS_MOST];

#if defined(__powerpc__)
/* f(argument) on the stack whose top is `haut`, then back on the task's own (SysV PowerPC 32 bits:
 * the return address kept in the caller's frame, r31 kept in this one). */
void *fil_sur_pile(void *(*f)(void *), void *argument, char *haut);
__asm__(".text\n"
        ".align 2\n"
        ".globl fil_sur_pile\n"
        ".type fil_sur_pile, @function\n"
        "fil_sur_pile:\n"
        "    mflr 0\n"
        "    stw 0, 4(1)\n"
        "    stwu 1, -16(1)\n"
        "    stw 31, 12(1)\n"
        "    mr 31, 1\n"
        "    clrrwi 5, 5, 4\n"
        "    li 0, 0\n"
        "    stwu 0, -16(5)\n"
        "    mr 1, 5\n"
        "    mtctr 3\n"
        "    mr 3, 4\n"
        "    bctrl\n"
        "    mr 1, 31\n"
        "    lwz 31, 12(1)\n"
        "    addi 1, 1, 16\n"
        "    lwz 0, 4(1)\n"
        "    mtlr 0\n"
        "    blr\n"
        ".size fil_sur_pile, . - fil_sur_pile\n");

static void priorite_basse(void) { __asm__ volatile("or 1,1,1" ::: "memory"); }
static void priorite_normale(void) { __asm__ volatile("or 2,2,2" ::: "memory"); }
static void un_temps(void) { __asm__ volatile("nop" ::: "memory"); }
#else
static void priorite_basse(void) {}
static void priorite_normale(void) {}
static void un_temps(void) { __builtin_ia32_pause(); }
#endif

static uint32_t fil_lance(void *p) {
    struct fil *x = p;
#if defined(__powerpc__)
    x->resultat = fil_sur_pile(x->debut, x->argument, x->pile + PILE_FIL);
#else
    x->resultat = x->debut(x->argument);
#endif
    return 0;
}

int video_fils_pris(void) {
    int n = 0;
    for (int i = 0; i < FILS_MOST; ++i) n += fils[i].pris;
    return n;
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *argument) {
    (void)attr;
    for (int i = 0; i < FILS_MOST; ++i) {
        struct fil *x = &fils[i];
        if (x->pris) continue;
#if defined(__powerpc__)
        if (!x->pile) x->pile = malloc(PILE_FIL);      /* Kept for the next film. */
        if (!x->pile) return EAGAIN;
#endif
        x->debut = start;
        x->argument = argument;
        x->resultat = 0;
        x->tache = video_tache_demarre(fil_lance, x);
        if (!x->tache) return EAGAIN;
        x->pris = 1;
        *thread = (pthread_t)(i + 1);
        return 0;
    }
    return EAGAIN;
}

int pthread_join(pthread_t thread, void **result) {
    if (thread < 1u || thread > FILS_MOST || !fils[thread - 1u].pris) return EINVAL;
    struct fil *x = &fils[thread - 1u];
    video_tache_attend(x->tache);
    x->pris = 0;
    if (result) *result = x->resultat;
    return 0;
}

pthread_t pthread_self(void) { return 0; }

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr) {
    (void)attr;
    __atomic_store_n(&mutex->verrou, 0, __ATOMIC_RELEASE);
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex) { (void)mutex; return 0; }

int pthread_mutex_lock(pthread_mutex_t *mutex) {
    while (__atomic_exchange_n(&mutex->verrou, 1, __ATOMIC_ACQUIRE)) {
        priorite_basse();
        while (__atomic_load_n(&mutex->verrou, __ATOMIC_RELAXED)) un_temps();
        priorite_normale();
    }
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *mutex) {
    __atomic_store_n(&mutex->verrou, 0, __ATOMIC_RELEASE);
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *attr) { attr->type = PTHREAD_MUTEX_NORMAL; return 0; }
int pthread_mutexattr_destroy(pthread_mutexattr_t *attr) { (void)attr; return 0; }
int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type) { attr->type = type; return 0; }

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr) {
    (void)attr;
    __atomic_store_n(&cond->sequence, 0u, __ATOMIC_RELEASE);
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *cond) { (void)cond; return 0; }

/* The number is read while the mutex is held: a signal given after, even before the wait starts, moves it. */
int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex) {
    unsigned vu = __atomic_load_n(&cond->sequence, __ATOMIC_ACQUIRE);
    pthread_mutex_unlock(mutex);
    priorite_basse();
    while (__atomic_load_n(&cond->sequence, __ATOMIC_ACQUIRE) == vu) un_temps();
    priorite_normale();
    return pthread_mutex_lock(mutex);
}

/* Not used by what CINEMA.XOA builds of FFmpeg: as a wait (a waiter may always wake for nothing). */
int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const struct timespec *until) {
    (void)until;
    return pthread_cond_wait(cond, mutex);
}

int pthread_cond_signal(pthread_cond_t *cond) {
    __atomic_add_fetch(&cond->sequence, 1u, __ATOMIC_RELEASE);
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *cond) {
    __atomic_add_fetch(&cond->sequence, 1u, __ATOMIC_RELEASE);
    return 0;
}

int pthread_once(pthread_once_t *once, void (*routine)(void)) {
    int libre = 0;
    if (__atomic_load_n(&once->etat, __ATOMIC_ACQUIRE) == 2) return 0;
    if (__atomic_compare_exchange_n(&once->etat, &libre, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        routine();
        __atomic_store_n(&once->etat, 2, __ATOMIC_RELEASE);
        return 0;
    }
    while (__atomic_load_n(&once->etat, __ATOMIC_ACQUIRE) != 2) un_temps();
    return 0;
}
