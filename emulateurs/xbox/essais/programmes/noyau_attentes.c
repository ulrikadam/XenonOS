/* XBOX.XOA (GPL-2.0): trial program noyau_attentes: the kernel's objects and waits.
 *
 * Notification and synchronization events, semaphores (their count, their limit), mutants (recursion, owner), a
 * ping-pong of two threads on two events, a 10 ms relative timeout (STATUS_TIMEOUT, the interrupt time advanced by
 * 10 ms at least), zero-timeout polls, WaitAny's index, WaitAll, a periodic timer of 5 ms counted over 50 ms, a delay
 * of 100 ms, a pulse, NtSignalAndWaitForSingleObjectEx, the DPCs (queued at DISPATCH_LEVEL, run when it is lowered; a
 * timer's DPC), suspend and resume. Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

static int failures;
static u32 ev_a[4], ev_b[4], sync_ev[4], third[4];
static u32 sem[5];
static volatile u32 pings, helper_saw, dpc_ran, dpc_args[3], timer_dpc_ran, pulse_woke, suspended_ran;
static u32 dpc[7], dpc_timer[7], ktimer[10];
static u32 mutant_handle;

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static u32 poll(u32 object) {
    s64 zero = 0;
    return KeWaitForSingleObject(object, 0, 0, 0, (u32)&zero);
}

static u32 XBOX_STDCALL ponger(u32 unused) {
    (void)unused;
    for (u32 i = 0; i < 10u; ++i) {
        KeWaitForSingleObject((u32)ev_a, 0, 0, 0, 0);
        pings++;
        KeSetEvent((u32)ev_b, 0, 0);
    }
    return 0;
}

static u32 XBOX_STDCALL mutant_other(u32 unused) {
    s64 zero = 0;
    u32 previous;
    (void)unused;
    helper_saw = NtWaitForSingleObject(mutant_handle, 0, (u32)&zero);
    helper_saw |= NtReleaseMutant(mutant_handle, (u32)&previous) == XBOX_STATUS_MUTANT_NOT_OWNED ? 0x10000u : 0u;
    return 0;
}

static u32 XBOX_STDCALL pulse_waiter(u32 event) {
    KeWaitForSingleObject(event, 0, 0, 0, 0);
    pulse_woke++;
    return 0;
}

static u32 XBOX_STDCALL signal_helper(u32 unused) {
    (void)unused;
    KeWaitForSingleObject((u32)ev_a, 0, 0, 0, 0);
    KeSetEvent((u32)ev_b, 0, 0);
    return 0;
}

static u32 XBOX_STDCALL suspended_one(u32 unused) {
    (void)unused;
    suspended_ran++;
    return 0;
}

static void XBOX_STDCALL dpc_routine(u32 kdpc, u32 context, u32 argument1, u32 argument2) {
    (void)kdpc;
    dpc_args[0] = context;
    dpc_args[1] = argument1;
    dpc_args[2] = argument2;
    dpc_ran++;
}

static void XBOX_STDCALL timer_dpc_routine(u32 kdpc, u32 context, u32 argument1, u32 argument2) {
    (void)kdpc;
    (void)context;
    (void)argument1;
    (void)argument2;
    timer_dpc_ran++;
}

int main(void) {
    u32 status, h, previous;
    u64 t0, t1;
    s64 zero = 0, ten_ms = -100000, twenty_ms = -200000, hundred_ms = -1000000;

    /* Events. */
    KeInitializeEvent((u32)ev_a, 0, 0);
    check(poll((u32)ev_a) == XBOX_STATUS_TIMEOUT, "evenement de notification non signale : TIMEOUT", 0, 0);
    check(KeSetEvent((u32)ev_a, 0, 0) == 0, "KeSetEvent : etat precedent 0", 0, 0);
    check(poll((u32)ev_a) == 0 && poll((u32)ev_a) == 0, "notification : reste signale", 0, 0);
    check(KeResetEvent((u32)ev_a) == 1 && poll((u32)ev_a) == XBOX_STATUS_TIMEOUT, "KeResetEvent", 0, 0);
    KeInitializeEvent((u32)sync_ev, 1, 1);
    check(poll((u32)sync_ev) == 0 && poll((u32)sync_ev) == XBOX_STATUS_TIMEOUT,
          "synchronisation : une attente l'eteint", 0, 0);
    status = NtCreateEvent((u32)&h, 0, 0, 1);
    check(status == 0, "NtCreateEvent", status, 0);
    {
        u32 info[2] = {9, 9};
        check(NtQueryEvent(h, (u32)info) == 0 && info[0] == 0 && info[1] == 1, "NtQueryEvent", info[0], info[1]);
        check(NtClearEvent(h) == 0 && NtWaitForSingleObject(h, 0, (u32)&zero) == XBOX_STATUS_TIMEOUT, "NtClearEvent",
              0, 0);
        check(NtSetEvent(h, (u32)&previous) == 0 && previous == 0, "NtSetEvent", previous, 0);
        check(NtClose(h) == 0 && NtClose(h) == XBOX_STATUS_INVALID_HANDLE, "NtClose, puis poignee fermee", 0, 0);
    }

    /* Two threads in turn on two events: the waits that block, the wakes. */
    KeInitializeEvent((u32)ev_a, 1, 0);
    KeInitializeEvent((u32)ev_b, 1, 0);
    status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)ponger, 0, 0, 0, 0);
    for (u32 i = 0; i < 10u; ++i) {
        KeSetEvent((u32)ev_a, 0, 0);
        KeWaitForSingleObject((u32)ev_b, 0, 0, 0, 0);
    }
    check(status == 0 && pings == 10u, "ping-pong de deux fils (10)", pings, 10);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);

    /* Semaphores. */
    KeInitializeSemaphore((u32)sem, 2, 3);
    check(poll((u32)sem) == 0 && poll((u32)sem) == 0 && poll((u32)sem) == XBOX_STATUS_TIMEOUT,
          "semaphore : 2 puis vide", 0, 0);
    check(KeReleaseSemaphore((u32)sem, 0, 3, 0) == 0 && sem[1] == 3u, "KeReleaseSemaphore", sem[1], 3);
    check(KeReleaseSemaphore((u32)sem, 0, 1, 0) == 3 && sem[1] == 3u, "KeReleaseSemaphore au-dela de la limite",
          sem[1], 3);
    status = NtCreateSemaphore((u32)&h, 0, 1, 2);
    check(status == 0, "NtCreateSemaphore", status, 0);
    check(NtReleaseSemaphore(h, 1, (u32)&previous) == 0 && previous == 1, "NtReleaseSemaphore", previous, 1);
    status = NtReleaseSemaphore(h, 1, (u32)&previous);
    check(status == XBOX_STATUS_SEMAPHORE_LIMIT_EXCEEDED, "NtReleaseSemaphore : limite depassee", status, 0);
    {
        u32 info[2] = {0, 0};
        check(NtQuerySemaphore(h, (u32)info) == 0 && info[0] == 2 && info[1] == 2, "NtQuerySemaphore", info[0],
              info[1]);
    }
    NtClose(h);

    /* Mutants. */
    status = NtCreateMutant((u32)&mutant_handle, 0, 0);
    check(status == 0, "NtCreateMutant", status, 0);
    check(NtWaitForSingleObject(mutant_handle, 0, 0) == 0 && NtWaitForSingleObject(mutant_handle, 0, 0) == 0,
          "mutant pris deux fois par son proprietaire", 0, 0);
    {
        u32 info[2] = {0, 0};
        check(NtQueryMutant(mutant_handle, (u32)info) == 0 && info[0] == 0xFFFFFFFFu && (info[1] & 0xFFu) == 1,
              "NtQueryMutant (-1, a l'appelant)", info[0], info[1]);
    }
    status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)mutant_other, 0, 0, 0, 0);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);
    check(helper_saw == (XBOX_STATUS_TIMEOUT | 0x10000u), "un autre fil n'a pas le mutant", helper_saw, 0);
    check(NtReleaseMutant(mutant_handle, (u32)&previous) == 0 && previous == 0xFFFFFFFFu, "NtReleaseMutant (-1)",
          previous, 0);
    check(NtReleaseMutant(mutant_handle, (u32)&previous) == 0 && previous == 0, "NtReleaseMutant (0)", previous, 0);
    status = NtReleaseMutant(mutant_handle, (u32)&previous);
    check(status == XBOX_STATUS_MUTANT_NOT_OWNED, "NtReleaseMutant d'un mutant libre", status, 0);
    NtClose(mutant_handle);

    /* A relative timeout of 10 ms, a poll. */
    KeInitializeEvent((u32)ev_a, 0, 0);
    t0 = KeQueryInterruptTime();
    status = KeWaitForSingleObject((u32)ev_a, 0, 0, 0, (u32)&ten_ms);
    t1 = KeQueryInterruptTime();
    check(status == XBOX_STATUS_TIMEOUT, "attente de 10 ms : TIMEOUT", status, 0);
    check(t1 - t0 >= 100000u && t1 - t0 < 200000u, "attente de 10 ms : temps ecoule", (u32)(t1 - t0), 100000);
    t0 = KeQueryInterruptTime();
    check(poll((u32)ev_a) == XBOX_STATUS_TIMEOUT && KeQueryInterruptTime() - t0 < 10000u,
          "attente nulle : tout de suite", (u32)(KeQueryInterruptTime() - t0), 0);

    /* WaitAny's index, WaitAll. */
    {
        u32 objects[3] = {(u32)ev_a, (u32)ev_b, (u32)third}, blocks[3 * 6];
        KeInitializeEvent((u32)ev_a, 0, 0);
        KeInitializeEvent((u32)ev_b, 0, 0);
        KeInitializeEvent((u32)third, 1, 0);
        KeSetEvent((u32)ev_b, 0, 0);
        KeSetEvent((u32)third, 0, 0);
        status = KeWaitForMultipleObjects(3, (u32)objects, XBOX_WAIT_ANY, 0, 0, 0, (u32)&zero, (u32)blocks);
        check(status == 1, "WaitAny : l'indice du premier signale", status, 1);
        status = KeWaitForMultipleObjects(3, (u32)objects, XBOX_WAIT_ALL, 0, 0, 0, (u32)&zero, (u32)blocks);
        check(status == XBOX_STATUS_TIMEOUT, "WaitAll : un manque", status, 0);
        KeSetEvent((u32)ev_a, 0, 0);
        status = KeWaitForMultipleObjects(3, (u32)objects, XBOX_WAIT_ALL, 0, 0, 0, (u32)&zero, (u32)blocks);
        check(status == 0 && third[1] == 0 && ev_a[1] == 1, "WaitAll : tous, la synchronisation s'eteint", status,
              third[1]);
    }

    /* A periodic timer of 5 ms over 50 ms. */
    status = NtCreateTimer((u32)&h, 0, 1);
    check(status == 0, "NtCreateTimer", status, 0);
    {
        s64 due = -50000;
        u32 count = 0, state = 9;
        status = NtSetTimerEx(h, (u32)&due, 0, 0, 0, 0, 5, (u32)&state);
        check(status == 0 && state == 0, "NtSetTimerEx (5 ms)", status, state);
        t0 = KeQueryInterruptTime();
        while (KeQueryInterruptTime() - t0 < 500000u)
            if (NtWaitForSingleObject(h, 0, (u32)&twenty_ms) == 0) count++;
        DbgPrint("MINUTERIE %d DECLENCHEMENTS EN 50 MS\n", count);
        check(count >= 9u && count <= 11u, "minuterie periodique : 9 a 11 en 50 ms", count, 10);
        check(NtCancelTimer(h, (u32)&state) == 0, "NtCancelTimer", 0, 0);
        NtClose(h);
    }

    /* A delay of 100 ms. */
    {
        u32 ticks = KeTickCount;
        t0 = KeQueryInterruptTime();
        status = KeDelayExecutionThread(0, 0, (u32)&hundred_ms);
        t1 = KeQueryInterruptTime();
        check(status == 0 && t1 - t0 >= 1000000u && t1 - t0 < 1100000u, "pause de 100 ms", (u32)(t1 - t0), 1000000);
        check(KeTickCount - ticks >= 99u, "KeTickCount avance de 100 ms", KeTickCount - ticks, 100);
    }

    /* A pulse wakes the waiter and leaves the event non-signaled. */
    KeInitializeEvent((u32)ev_a, 0, 0);
    status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)pulse_waiter, (u32)ev_a, 0, 0, 0);
    KeDelayExecutionThread(0, 0, (u32)&zero);
    check(KePulseEvent((u32)ev_a, 0, 0) == 0 && ev_a[1] == 0, "KePulseEvent : l'evenement reste eteint", ev_a[1], 0);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);
    check(pulse_woke == 1, "KePulseEvent : le fil qui attendait repart", pulse_woke, 1);

    /* NtSignalAndWaitForSingleObjectEx. */
    {
        u32 ha, hb;
        NtCreateEvent((u32)&ha, 0, 1, 0);
        NtCreateEvent((u32)&hb, 0, 1, 0);
        KeInitializeEvent((u32)ev_a, 1, 0);
        KeInitializeEvent((u32)ev_b, 1, 0);
        status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)signal_helper, 0, 0, 0, 0);
        KeDelayExecutionThread(0, 0, (u32)&zero);
        KeSetEvent((u32)ev_a, 0, 0);
        status = KeWaitForSingleObject((u32)ev_b, 0, 0, 0, (u32)&hundred_ms);
        check(status == 0, "un fil aide reveille par un evenement", status, 0);
        NtSetEvent(ha, 0);
        status = NtSignalAndWaitForSingleObjectEx(hb, ha, 0, 0, (u32)&zero);
        check(status == 0, "NtSignalAndWaitForSingleObjectEx", status, 0);
        NtWaitForSingleObject(h, 0, 0);
        NtClose(h);
        NtClose(ha);
        NtClose(hb);
    }

    /* The DPCs: queued at DISPATCH_LEVEL, run when it is lowered. */
    {
        u32 old;
        KeInitializeDpc((u32)dpc, (u32)dpc_routine, 0x1234u);
        old = KeRaiseIrqlToDpcLevel();
        check(KeInsertQueueDpc((u32)dpc, 0x11u, 0x22u) == 1, "KeInsertQueueDpc", 0, 0);
        check(KeInsertQueueDpc((u32)dpc, 0x33u, 0x44u) == 0, "KeInsertQueueDpc d'un DPC deja en file", 0, 0);
        check(dpc_ran == 0, "pas de DPC a DISPATCH_LEVEL", dpc_ran, 0);
        KfLowerIrql(old);
        check(dpc_ran == 1 && dpc_args[0] == 0x1234u && dpc_args[1] == 0x11u && dpc_args[2] == 0x22u,
              "le DPC passe quand l'IRQL redescend", dpc_ran, dpc_args[1]);
        old = KeRaiseIrqlToDpcLevel();
        KeInsertQueueDpc((u32)dpc, 0, 0);
        check(KeRemoveQueueDpc((u32)dpc) == 1 && KeRemoveQueueDpc((u32)dpc) == 0, "KeRemoveQueueDpc", 0, 0);
        KfLowerIrql(old);
        check(dpc_ran == 1 && KeIsExecutingDpc() == 0, "un DPC retire ne passe pas", dpc_ran, 1);
        KeInitializeDpc((u32)dpc_timer, (u32)timer_dpc_routine, 0);
        KeInitializeTimerEx((u32)ktimer, 0);
        {
            s64 due = -20000;
            check(KeSetTimer((u32)ktimer, (u32)due, (u32)(due >> 32), (u32)dpc_timer) == 0, "KeSetTimer", 0, 0);
        }
        status = KeWaitForSingleObject((u32)ktimer, 0, 0, 0, 0);
        check(status == 0 && timer_dpc_ran == 1, "la minuterie signale et son DPC passe", status, timer_dpc_ran);
        check(KeCancelTimer((u32)ktimer) == 0, "KeCancelTimer d'une minuterie echue", 0, 0);
    }

    /* Suspend and resume. */
    {
        u32 count = 9;
        status = PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)suspended_one, 0, 1, 0, 0);
        KeDelayExecutionThread(0, 0, (u32)&zero);
        check(status == 0 && suspended_ran == 0, "fil cree suspendu", suspended_ran, 0);
        NtSuspendThread(h, (u32)&count);
        check(count == 1, "NtSuspendThread : compte precedent 1", count, 1);
        NtResumeThread(h, (u32)&count);
        KeDelayExecutionThread(0, 0, (u32)&zero);
        check(count == 2 && suspended_ran == 0, "toujours suspendu", count, suspended_ran);
        NtResumeThread(h, (u32)&count);
        NtWaitForSingleObject(h, 0, 0);
        check(suspended_ran == 1, "repris, le fil a tourne", suspended_ran, 1);
        NtClose(h);
    }
    return failures;
}
