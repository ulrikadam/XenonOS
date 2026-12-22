/* XBOX.XOA (GPL-2.0): trial program noyau_revue: what the review of 19 December 2026 found in the kernel, tried.
 *
 * An Nt wait keeps its object: a handle closed while a thread waits does not give the object's block to the next
 * object made (the waiter still waits, then wakes when the first object is signaled); a WaitAll on an ended thread
 * whose handle was closed is not answered by the next thread made. A thread that ends owning mutants abandons them
 * (taken, made with an initial owner, taken twice, KeInitializeMutant's): the next to take one hears
 * STATUS_ABANDONED (0x80, 0x81 for a WaitAny's second object). The timers' table full (XBOX_TIMERS, 128): KeSetTimer
 * says it armed nothing, NtSetTimerEx says STATUS_INSUFFICIENT_RESOURCES, and a timer cancelled makes room again.
 * An export not written yet that returns an NTSTATUS says STATUS_NOT_IMPLEMENTED and writes nothing. RtlSnprintf and
 * RtlSprintf write long texts whole (no cut at 512 or 1023), RtlSnprintf says -1 when the text did not fit.
 * Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

#define STATUS_NOT_IMPLEMENTED 0xC0000002u
#define TIMERS 128u

static int failures;
static volatile u32 woke, woke_status, all_status, thread_ran;
static u32 handle_event, handle_b, handle_other_event, handle_mutant, handle_mutant2, handle_never, handle_go;
static u32 kmutant[8];
static u32 ktimers[TIMERS + 2u][10];
static char text[4096], long_text[2001];

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static void yield(void) {
    s64 zero = 0;
    KeDelayExecutionThread(0, 0, (u32)&zero);
}

/* Waits for handle_event (a notification event no one sets), says how it ended. */
static u32 XBOX_STDCALL waiter(u32 unused) {
    (void)unused;
    woke_status = NtWaitForSingleObject(handle_event, 0, 0);
    woke = 1;
    return 0;
}

static u32 XBOX_STDCALL ends_at_once(u32 unused) {
    (void)unused;
    thread_ran++;
    return 0;
}

/* WaitAll: the ended thread handle_b (signaled) and handle_other_event. */
static u32 XBOX_STDCALL wait_all(u32 unused) {
    u32 handles[2] = {handle_b, handle_other_event};
    (void)unused;
    all_status = NtWaitForMultipleObjectsEx(2, (u32)handles, XBOX_WAIT_ALL, 0, 0, 0);
    return 0;
}

static u32 XBOX_STDCALL waits_for_ever(u32 unused) {
    (void)unused;
    NtWaitForSingleObject(handle_never, 0, 0);
    return 0;
}

/* Takes the mutants it is given (in the ways the kernel knows), then ends without giving them back. */
static u32 XBOX_STDCALL owner_that_ends(u32 how) {
    if (how == 0) {
        NtWaitForSingleObject(handle_mutant, 0, 0);
    } else if (how == 1) {
        NtWaitForSingleObject(handle_mutant, 0, 0);
        NtWaitForSingleObject(handle_mutant, 0, 0);                    /* twice: its count -1 */
        NtWaitForSingleObject(handle_mutant2, 0, 0);
        NtWaitForSingleObject(handle_go, 0, 0);                         /* (another thread then waits for it) */
    } else if (how == 2) {
        NtCreateMutant((u32)&handle_mutant, 0, 1);                      /* made already owned */
    } else {
        KeInitializeMutant((u32)kmutant, 1);
    }
    thread_ran++;
    return 0;
}

/* WaitAny on an event no one sets and handle_mutant2. */
static u32 XBOX_STDCALL any_on_mutant(u32 unused) {
    u32 handles[2] = {handle_never, handle_mutant2};
    (void)unused;
    all_status = NtWaitForMultipleObjectsEx(2, (u32)handles, XBOX_WAIT_ANY, 0, 0, 0);
    return 0;
}

static void waits_keep_their_objects(void) {
    u32 status, h, h2, first = 0, second = 0, third, previous;
    s64 hundred_ms = -1000000;
    /* A thread waits on an event; its only handle is closed; a new event takes another block. */
    NtCreateEvent((u32)&handle_event, 0, 0, 0);
    ObReferenceObjectByHandle(handle_event, 0, (u32)&first);
    ObfDereferenceObject(first);                                         /* (its address known, no reference kept) */
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)waiter, 0, 0, 0, 0);
    yield();
    check(woke == 0, "le fil attend l'evenement", woke, 0);
    check(NtClose(handle_event) == 0, "NtClose de la seule poignee pendant l'attente", 0, 0);
    NtCreateEvent((u32)&h2, 0, 0, 1);
    ObReferenceObjectByHandle(h2, 0, (u32)&second);
    ObfDereferenceObject(second);
    check(second != first, "l'evenement suivant prend un autre bloc", second, first);
    status = NtWaitForSingleObject(h, 0, (u32)&hundred_ms);
    check(status == XBOX_STATUS_TIMEOUT && woke == 0, "le fil attend toujours son evenement", status, woke);
    third = *(volatile u32 *)(first - 16u);                              /* its header's PointerCount */
    check(third == 1u, "l'evenement ferme ne tient plus qu'a l'attente (1 reference)", third, 1);
    KeSetEvent(first, 0, 0);                                             /* the first event, still alive */
    status = NtWaitForSingleObject(h, 0, (u32)&hundred_ms);
    check(status == 0 && woke == 1 && woke_status == 0, "le premier evenement signale le reveille", status,
          woke_status);
    third = *(volatile u32 *)(first - 16u);
    check(third == 0u, "l'attente finie, sa reference est rendue (0)", third, 0);
    NtClose(h);
    NtClose(h2);

    /* WaitAll on an ended thread whose handle is closed; a new thread made meanwhile. */
    PsCreateSystemThreadEx((u32)&handle_b, 0, 0, 0, 0, (u32)ends_at_once, 0, 0, 0, 0);
    NtWaitForSingleObject(handle_b, 0, 0);
    NtCreateEvent((u32)&handle_other_event, 0, 0, 0);
    NtCreateEvent((u32)&handle_never, 0, 0, 0);
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)wait_all, 0, 0, 0, 0);
    yield();
    NtClose(handle_b);                                                   /* the ended thread's last handle */
    PsCreateSystemThreadEx((u32)&h2, 0, 0, 0, 0, (u32)waits_for_ever, 0, 0, 0, 0);
    yield();
    NtSetEvent(handle_other_event, (u32)&previous);
    status = NtWaitForSingleObject(h, 0, (u32)&hundred_ms);
    check(status == 0 && all_status == 0, "WaitAll sur un fil fini dont la poignee est fermee", status, all_status);
    NtSetEvent(handle_never, (u32)&previous);
    NtWaitForSingleObject(h2, 0, 0);
    NtClose(h);
    NtClose(h2);
    NtClose(handle_other_event);
    NtClose(handle_never);
}

static void mutants_abandoned(void) {
    u32 status, h, previous, info[2];
    s64 hundred_ms = -1000000;
    /* Taken, then its owner ends. */
    NtCreateMutant((u32)&handle_mutant, 0, 0);
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)owner_that_ends, 0, 0, 0, 0);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);
    status = NtWaitForSingleObject(handle_mutant, 0, (u32)&hundred_ms);
    check(status == XBOX_STATUS_ABANDONED, "mutant d'un fil fini : ABANDONED (0x80)", status, 0x80);
    check(NtQueryMutant(handle_mutant, (u32)info) == 0 && info[0] == 0 && (info[1] & 0xFFu) == 1 &&
              ((info[1] >> 8) & 0xFFu) == 0,
          "puis il est au nouveau proprietaire (non abandonne)", info[0], info[1]);
    check(NtReleaseMutant(handle_mutant, (u32)&previous) == 0 && previous == 0, "NtReleaseMutant du nouveau",
          previous, 0);
    /* Taken twice, and a second one another thread waits for (WaitAny) when its owner ends. */
    NtCreateEvent((u32)&handle_never, 0, 0, 0);
    NtCreateEvent((u32)&handle_go, 0, 0, 0);
    NtCreateMutant((u32)&handle_mutant2, 0, 0);
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)owner_that_ends, 1, 0, 0, 0);
    yield();                                                             /* it takes them, then waits */
    {
        u32 h_any;
        all_status = 0xFFFFFFFFu;
        PsCreateSystemThreadEx((u32)&h_any, 0, 0, 0, 0, (u32)any_on_mutant, 0, 0, 0, 0);
        yield();                                                         /* it waits for the owned mutant */
        check(all_status == 0xFFFFFFFFu, "un fil attend le mutant possede", all_status, 0);
        NtSetEvent(handle_go, 0);                                        /* the owner ends */
        NtWaitForSingleObject(h, 0, 0);
        status = NtWaitForSingleObject(h_any, 0, (u32)&hundred_ms);
        check(status == 0 && all_status == XBOX_STATUS_ABANDONED + 1u, "WaitAny reveille : ABANDONED + 1 (0x81)",
              status, all_status);
        NtClose(h_any);
    }
    NtClose(h);
    NtClose(handle_go);
    status = NtWaitForSingleObject(handle_mutant, 0, (u32)&hundred_ms);
    check(status == XBOX_STATUS_ABANDONED, "mutant pris deux fois puis abandonne : ABANDONED", status, 0x80);
    NtReleaseMutant(handle_mutant, 0);
    NtClose(handle_mutant);
    NtClose(handle_mutant2);
    NtClose(handle_never);
    /* Made already owned (NtCreateMutant), then its owner ends. */
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)owner_that_ends, 2, 0, 0, 0);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);
    status = NtWaitForSingleObject(handle_mutant, 0, (u32)&hundred_ms);
    check(status == XBOX_STATUS_ABANDONED, "NtCreateMutant(possede) puis fin du fil : ABANDONED", status, 0x80);
    NtClose(handle_mutant);
    /* KeInitializeMutant(owned), then its owner ends. */
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)owner_that_ends, 3, 0, 0, 0);
    NtWaitForSingleObject(h, 0, 0);
    NtClose(h);
    status = KeWaitForSingleObject((u32)kmutant, 0, 0, 0, (u32)&hundred_ms);
    check(status == XBOX_STATUS_ABANDONED && kmutant[1] == 0, "KeInitializeMutant(possede) puis fin : ABANDONED",
          status, kmutant[1]);
    check(KeReleaseMutant((u32)kmutant, 0, 0, 0) == 0 && kmutant[1] == 1 && kmutant[6] == 0,
          "KeReleaseMutant : libre, sans proprietaire", kmutant[1], kmutant[6]);
    check(thread_ran == 5u, "les fils proprietaires ont tourne", thread_ran, 5);
}

static void timers_full(void) {
    u32 refused = 0, armed = 0, status, h, state = 9;
    s64 far = -100000000;                                                /* 10 s */
    for (u32 i = 0; i <= TIMERS; ++i) {
        KeInitializeTimerEx((u32)ktimers[i], 0);
        if (KeSetTimer((u32)ktimers[i], (u32)far, (u32)(far >> 32), 0) != 0) refused++;
        if (((u8 *)ktimers[i])[3]) armed++;                              /* Inserted */
    }
    check(armed == TIMERS && refused == 0, "128 minuteries armees, la 129e refusee (KeSetTimer rend 0)", armed,
          refused);
    NtCreateTimer((u32)&h, 0, 0);
    status = NtSetTimerEx(h, (u32)&far, 0, 0, 0, 0, 0, (u32)&state);
    check(status == XBOX_STATUS_INSUFFICIENT_RESOURCES && state == 9, "NtSetTimerEx, table pleine : INSUFFICIENT",
          status, state);
    KeCancelTimer((u32)ktimers[0]);
    status = NtSetTimerEx(h, (u32)&far, 0, 0, 0, 0, 0, (u32)&state);
    check(status == 0 && state == 0, "une minuterie annulee : NtSetTimerEx arme", status, state);
    NtCancelTimer(h, 0);
    NtClose(h);
    for (u32 i = 0; i <= TIMERS; ++i) KeCancelTimer((u32)ktimers[i]);
}

static void not_written_and_texts(void) {
    u32 handle = 0x13371337u, status, n;
    status = NtCreateIoCompletion((u32)&handle, 0, 0, 0);
    check(status == STATUS_NOT_IMPLEMENTED && handle == 0x13371337u, "NtCreateIoCompletion : NOT_IMPLEMENTED",
          status, handle);
    check(FscGetCacheSize() == 0, "FscGetCacheSize (non ecrite, pas un NTSTATUS) : 0", 0, 0);
    for (u32 i = 0; i < 2000u; ++i) long_text[i] = (char)('A' + i % 26u);
    long_text[2000] = 0;
    for (u32 i = 0; i < sizeof(text); ++i) text[i] = '#';
    n = RtlSnprintf(text, 4096, "%s", long_text);
    check(n == 2000u && text[1999] == long_text[1999] && text[2000] == 0 && text[2001] == '#',
          "RtlSnprintf de 2000 signes : entier", n, 2000);
    for (u32 i = 0; i < sizeof(text); ++i) text[i] = '#';
    n = RtlSnprintf(text, 1500, "%s%s%s", long_text, long_text, long_text);
    check(n == 0xFFFFFFFFu && text[1499] == long_text[1499] && text[1500] == '#',
          "RtlSnprintf coupe a 1500 : -1, 1500 signes, pas de 0", n, (u32)text[1500]);
    for (u32 i = 0; i < sizeof(text); ++i) text[i] = '#';
    n = RtlSprintf(text, "%s|%s", long_text, "fin");
    check(n == 2004u && text[2000] == '|' && text[2003] == 'n' && text[2004] == 0, "RtlSprintf de 2004 signes", n,
          2004);
}

int main(void) {
    waits_keep_their_objects();
    mutants_abandoned();
    timers_full();
    not_written_and_texts();
    return failures;
}
