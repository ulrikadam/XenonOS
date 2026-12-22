/* XBOX.XOA (GPL-2.0): trial program noyau_fils: the kernel's threads.
 *
 * Three threads (PsCreateSystemThreadEx, two without a SystemRoutine, one with) each add 1 to a shared counter 1000
 * times inside a critical section, giving their turn away (KeDelayExecutionThread with 0) every 100 times while they
 * hold it, so that the others must wait for the critical section; one ends by PsTerminateSystemThread, the others by
 * returning. The main thread waits for the three (NtWaitForMultipleObjectsEx, WaitAll): 3000. Their numbers and
 * KTHREADs are distinct, each one's fs:[0x28] is its KeGetCurrentThread(); a thread of higher priority runs before
 * the main thread goes on; suspend and resume; PsCreateSystemThread; and, built with NOYAU_TLS (essai_noyau.py then
 * gives the XBE a TLS directory: tls_modele, then 32 zeros), each thread's TLS block; two threads that compute
 * without ever calling the kernel share the processor (turns of XBOX_SLICE instructions). Says "OK ..." or
 * "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

#define THREADS 3u
#define TURNS 1000u

static int failures;
static u32 cs[7];                       /* RTL_CRITICAL_SECTION (0x1C bytes) */
static volatile u32 counter, wrong_fs, started;
static volatile u32 kthread_of[THREADS], tls_of[THREADS], tls_good[THREADS];
static volatile u32 high_ran, high_saw, main_step, little_ran, spin[2], spin_seen[2];
__attribute__((used)) u32 tls_modele[4] = {0x21534C54u, 0x11111111u, 0x22222222u, 0x33333333u};
__attribute__((used)) u32 tls_index;

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static u32 fs_word(u32 offset) {
    u32 v;
    __asm__ volatile("movl %%fs:(%1), %0" : "=r"(v) : "r"(offset));
    return v;
}

/* This thread's TLS block as TlsData's slot 0 gives it (0: none), and whether it holds the template then zeros. */
static u32 tls_block(u32 *good) {
    u32 kthread = fs_word(0x28u), data = *(volatile u32 *)(kthread + 0x28u);
    *good = 0;
    if (!data) return 0;
    volatile u32 *block = (volatile u32 *)*(volatile u32 *)data;
    u32 ok = (u32)block == data + 4u;
    for (u32 i = 0; i < 4u && ok; ++i) ok = block[i] == tls_modele[i];
    for (u32 i = 4u; i < 12u && ok; ++i) ok = block[i] == 0;
    *good = ok;
    return (u32)block;
}

static u32 XBOX_STDCALL worker(u32 n) {
    s64 zero = 0;
    u32 good;
    kthread_of[n] = KeGetCurrentThread();
    if (fs_word(0x28u) != kthread_of[n]) wrong_fs++;
    tls_of[n] = tls_block(&good);
    tls_good[n] = good;
    if (tls_of[n]) ((volatile u32 *)tls_of[n])[5] = 0x100u + n;     /* its own copy: the others must not see it */
    started++;
    for (u32 i = 0; i < TURNS; ++i) {
        RtlEnterCriticalSection((u32)cs);
        u32 v = counter;
        if (i % 100u == 0) KeDelayExecutionThread(0, 0, (u32)&zero);  /* holding it: the others wait for it */
        counter = v + 1u;
        RtlLeaveCriticalSection((u32)cs);
    }
    if (tls_of[n] && ((volatile u32 *)tls_of[n])[5] != 0x100u + n) wrong_fs |= 0x10000u;
    if (n == 1u) PsTerminateSystemThread(0x201u);
    return 0x200u + n;
}

/* A SystemRoutine: the kernel calls it with the start routine and its context. */
static u32 XBOX_STDCALL system_routine(u32 start, u32 context) {
    return ((u32 (XBOX_STDCALL *)(u32))start)(context) + 0x10u;
}

static u32 XBOX_STDCALL high(u32 unused) {
    (void)unused;
    high_saw = main_step;
    high_ran = 1;
    return 0;
}

static u32 XBOX_STDCALL little(u32 unused) {
    (void)unused;
    little_ran++;
    return 0;
}

/* A thread that only computes: at its halfway point it notes how far the other one got. */
static u32 XBOX_STDCALL spinner(u32 n) {
    for (u32 i = 0; i < 1000000u; ++i) {
        spin[n] = i + 1u;
        if (i == 500000u) spin_seen[n] = spin[1u - n];
    }
    return 0;
}

static u32 exit_status(u32 handle) {
    u32 ethread = 0, status;
    if (ObReferenceObjectByHandle(handle, (u32)&PsThreadObjectType, (u32)&ethread)) return 0xFFFFFFFFu;
    status = *(volatile u32 *)(ethread + 0x120u);
    ObfDereferenceObject(ethread);
    return status;
}

int main(void) {
    u32 handle[THREADS], id[THREADS], status, main_kthread = KeGetCurrentThread();
    s64 zero = 0;
    check(fs_word(0x28u) == main_kthread && main_kthread != 0, "fs:[0x28] du fil principal", fs_word(0x28u),
          main_kthread);
    check(fs_word(0x18u) == fs_word(0x1Cu) && fs_word(0x20u) == fs_word(0x1Cu) + 0x28u, "KPCR : Self, SelfPcr, Prcb",
          fs_word(0x18u), fs_word(0x20u));
    check(fs_word(0x00u) == 0xFFFFFFFFu, "KPCR : fin de la chaine SEH", fs_word(0), 0);
    check(*(volatile u32 *)(main_kthread + 0x1Cu) == fs_word(0x04u) && fs_word(0x04u) > fs_word(0x08u),
          "pile du fil principal (KTHREAD et KPCR)", fs_word(0x04u), fs_word(0x08u));
    RtlInitializeCriticalSection((u32)cs);
    for (u32 n = 0; n < THREADS; ++n) {
        status = PsCreateSystemThreadEx((u32)&handle[n], 0, 16384u, 0, (u32)&id[n], (u32)worker, n, 0, 0,
                                        n == 2u ? (u32)system_routine : 0u);
        check(status == 0, "PsCreateSystemThreadEx", status, n);
    }
    status = NtWaitForMultipleObjectsEx(THREADS, (u32)handle, XBOX_WAIT_ALL, 0, 0, 0);
    check(status == 0, "NtWaitForMultipleObjectsEx (WaitAll) des trois fils", status, 0);
    check(counter == THREADS * TURNS, "compteur partage (3000)", counter, THREADS * TURNS);
    check(started == THREADS, "les trois fils ont tourne", started, THREADS);
    check(id[0] != id[1] && id[1] != id[2] && id[0] != id[2] && id[0] && id[1] && id[2], "numeros des fils distincts",
          id[0], id[2]);
    check(kthread_of[0] != kthread_of[1] && kthread_of[1] != kthread_of[2] && kthread_of[0] != kthread_of[2] &&
              kthread_of[0] != main_kthread && kthread_of[0] && kthread_of[1] && kthread_of[2],
          "KeGetCurrentThread distincts", kthread_of[0], kthread_of[1]);
    check(wrong_fs == 0, "fs:[0x28] == KeGetCurrentThread dans chaque fil", wrong_fs, 0);
    check(*(volatile u32 *)(kthread_of[0] + 0x12Cu) == id[0], "ETHREAD.UniqueThread", id[0], 0);
    check(exit_status(handle[0]) == 0x200u, "statut de sortie (retour)", exit_status(handle[0]), 0x200u);
    check(exit_status(handle[1]) == 0x201u, "statut de sortie (PsTerminateSystemThread)", exit_status(handle[1]),
          0x201u);
    check(exit_status(handle[2]) == 0x212u, "statut de sortie (SystemRoutine)", exit_status(handle[2]), 0x212u);
    check(NtWaitForSingleObject(handle[0], 0, (u32)&zero) == 0, "un fil fini reste signale", 0, 0);
    for (u32 n = 0; n < THREADS; ++n) check(NtClose(handle[n]) == 0, "NtClose d'un fil fini", n, 0);
#ifdef NOYAU_TLS
    {
        u32 good, mine = tls_block(&good);
        check(mine != 0 && good, "TLS du fil principal (modele puis zeros)", mine, good);
        check(tls_good[0] && tls_good[1] && tls_good[2], "TLS des trois fils", tls_good[0], tls_good[2]);
        check(tls_of[0] != tls_of[1] && tls_of[1] != tls_of[2] && tls_of[0] != mine, "blocs TLS distincts", tls_of[0],
              tls_of[1]);
        check(tls_index == 0, "index TLS ecrit 0 par le chargeur", tls_index, 0);
    }
#else
    check(*(volatile u32 *)(main_kthread + 0x28u) == 0, "sans TLS : TlsData 0", *(volatile u32 *)(main_kthread + 0x28u),
          0);
#endif
    /* A thread of higher priority, created suspended, runs as soon as it is resumed. */
    {
        u32 h, kthread = 0, old;
        status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)high, 0, 1, 0, 0);
        check(status == 0, "fil suspendu cree", status, 0);
        KeDelayExecutionThread(0, 0, (u32)&zero);
        check(high_ran == 0, "un fil suspendu ne tourne pas", high_ran, 0);
        status = ObReferenceObjectByHandle(h, (u32)&PsThreadObjectType, (u32)&kthread);
        check(status == 0 && kthread != 0, "ObReferenceObjectByHandle (fil)", status, kthread);
        old = KeSetBasePriorityThread(kthread, 2);
        check(old == 0 && KeQueryBasePriorityThread(kthread) == 2, "KeSetBasePriorityThread / Query", old,
              KeQueryBasePriorityThread(kthread));
        old = KeSetPriorityThread(kthread, 20);
        check(old == 10, "KeSetPriorityThread (ancienne priorite 10)", old, 10);
        main_step = 1;
        NtResumeThread(h, (u32)&old);
        main_step = 2;
        check(old == 1, "NtResumeThread : compte precedent 1", old, 1);
        check(high_ran == 1 && high_saw == 1, "le fil de plus haute priorite passe d'abord", high_ran, high_saw);
        ObfDereferenceObject(kthread);
        check(NtWaitForSingleObject(h, 0, 0) == 0, "attente du fil prioritaire", 0, 0);
        NtClose(h);
    }
    /* PsCreateSystemThread (its five arguments), and a thread without a handle. */
    {
        u32 h, tid = 0;
        status = PsCreateSystemThread((u32)&h, (u32)&tid, (u32)little, 0, 0);
        check(status == 0 && tid != 0, "PsCreateSystemThread", status, tid);
        check(NtWaitForSingleObject(h, 0, 0) == 0 && little_ran == 1, "PsCreateSystemThread : le fil a tourne",
              little_ran, 1);
        NtClose(h);
        status = PsCreateSystemThreadEx(0, 0, 0, 0, 0, (u32)little, 0, 0, 0, 0);
        KeDelayExecutionThread(0, 0, (u32)&zero);
        check(status == 0 && little_ran == 2, "fil sans poignee", status, little_ran);
    }
    /* Two threads that never call the kernel take turns all the same. */
    {
        u32 pair[2];
        PsCreateSystemThreadEx((u32)&pair[0], 0, 0, 0, 0, (u32)spinner, 0, 0, 0, 0);
        PsCreateSystemThreadEx((u32)&pair[1], 0, 0, 0, 0, (u32)spinner, 1, 0, 0, 0);
        status = NtWaitForMultipleObjectsEx(2, (u32)pair, XBOX_WAIT_ALL, 0, 0, 0);
        check(status == 0 && spin[0] == 1000000u && spin[1] == 1000000u, "deux fils qui calculent ont fini", spin[0],
              spin[1]);
        check(spin_seen[0] > 0 && spin_seen[0] < 1000000u && spin_seen[1] > 0 && spin_seen[1] < 1000000u,
              "ils se partagent le processeur (a mi-chemin, l'autre a avance)", spin_seen[0], spin_seen[1]);
        NtClose(pair[0]);
        NtClose(pair[1]);
    }
    check(KeGetCurrentThread() == main_kthread, "le fil principal est toujours le meme", KeGetCurrentThread(),
          main_kthread);
    return failures;
}
