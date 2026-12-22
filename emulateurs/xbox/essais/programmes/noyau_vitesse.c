/* XBOX.XOA (GPL-2.0): trial program noyau_vitesse: what a call to the kernel costs (a measure, not a check).
 *
 * Built four times by essai_noyau.py (NOYAU_PHASE 0 to 3), each run timed on the PC:
 *   0  the loop alone, its call going to a function of the program (what the loops cost without the kernel);
 *   1  200 000 times RtlEnterCriticalSection then RtlLeaveCriticalSection (400 000 calls);
 *   2  400 000 times KeGetCurrentIrql (the cheapest call);
 *   3  20 000 times two threads in turn on two synchronization events (40 000 thread switches, 80 000 calls).
 * Returns 0 (the time is the essai's). */
#include "xboxkrnl.h"

#ifndef NOYAU_PHASE
#define NOYAU_PHASE 0
#endif

static u32 cs[7], ev_a[4], ev_b[4];
static volatile u32 sink;

static u32 XBOX_STDCALL nothing(u32 v) {
    sink += v;
    return v;
}

static u32 XBOX_STDCALL other(u32 unused) {
    (void)unused;
    for (u32 i = 0; i < 20000u; ++i) {
        KeWaitForSingleObject((u32)ev_a, 0, 0, 0, 0);
        KeSetEvent((u32)ev_b, 0, 0);
    }
    return 0;
}

int main(void) {
    u32 (XBOX_STDCALL *volatile local)(u32) = nothing;
    if (NOYAU_PHASE == 0) {
        for (u32 i = 0; i < 400000u; ++i) local(i);
    } else if (NOYAU_PHASE == 1) {
        RtlInitializeCriticalSection((u32)cs);
        for (u32 i = 0; i < 200000u; ++i) {
            RtlEnterCriticalSection((u32)cs);
            RtlLeaveCriticalSection((u32)cs);
        }
    } else if (NOYAU_PHASE == 2) {
        for (u32 i = 0; i < 400000u; ++i) sink += KeGetCurrentIrql();
    } else {
        u32 h;
        KeInitializeEvent((u32)ev_a, 1, 0);
        KeInitializeEvent((u32)ev_b, 1, 0);
        PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)other, 0, 0, 0, 0);
        for (u32 i = 0; i < 20000u; ++i) {
            KeSetEvent((u32)ev_a, 0, 0);
            KeWaitForSingleObject((u32)ev_b, 0, 0, 0, 0);
        }
        NtWaitForSingleObject(h, 0, 0);
        NtClose(h);
    }
    return 0;
}
