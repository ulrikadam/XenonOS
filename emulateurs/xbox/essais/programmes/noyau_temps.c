/* XBOX.XOA (GPL-2.0): trial program noyau_temps: the kernel's time.
 *
 * KeQueryPerformanceFrequency (733 333 333), the performance counter and RDTSC growing, KeQuerySystemTime through
 * RtlTimeToTimeFields (it says the year: essai_noyau.py compares it with the PC's), RtlTimeFieldsToTime and back,
 * dates checked by hand, KeTickCount, KeSystemTime and KeInterruptTime (the variables), NtSetSystemTime,
 * KeStallExecutionProcessor. Says "OK ..." or "FAUX ...", returns its failures. */
#include "xboxkrnl.h"

static int failures;

static void check(int ok, const char *what, u32 a, u32 b) {
    if (ok) {
        DbgPrint("OK %s\n", what);
    } else {
        DbgPrint("FAUX %s %x %x\n", what, a, b);
        failures++;
    }
}

static u64 rdtsc(void) {
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (u64)lo | ((u64)hi << 32);
}

/* A KSYSTEM_TIME read as its writers expect: High1Time, LowPart, High2Time, again while they differ. */
static u64 ksystem_time(volatile u32 *t) {
    for (u32 i = 0; i < 100u; ++i) {
        u32 high1 = t[1], low = t[0], high2 = t[2];
        if (high1 == high2) return (u64)low | ((u64)high1 << 32);
    }
    return 0;
}

int main(void) {
    u64 a, b, t;
    u16 fields[8];
    s64 twenty_ms = -200000;

    check(KeQueryPerformanceFrequency() == 733333333ull, "KeQueryPerformanceFrequency 733333333",
          (u32)KeQueryPerformanceFrequency(), 733333333u);
    a = KeQueryPerformanceCounter();
    for (volatile u32 i = 0; i < 1000u; ++i) {}
    b = KeQueryPerformanceCounter();
    check(b > a && b - a < 1000000u, "KeQueryPerformanceCounter grandit", (u32)(b - a), 0);
    a = rdtsc();
    for (volatile u32 i = 0; i < 100u; ++i) {}
    b = rdtsc();
    check(b > a, "RDTSC grandit", (u32)(b - a), 0);

    KeQuerySystemTime((u32)&t);
    RtlTimeToTimeFields((u32)&t, (u32)fields);
    DbgPrint("ANNEE %d MOIS %d JOUR %d\n", fields[0], fields[1], fields[2]);
    check(fields[0] >= 2026u && fields[1] >= 1u && fields[1] <= 12u && fields[2] >= 1u && fields[2] <= 31u &&
              fields[3] < 24u && fields[7] < 7u,
          "KeQuerySystemTime puis RtlTimeToTimeFields", fields[0], fields[1]);
    {
        u64 back = 0;
        check(RtlTimeFieldsToTime((u32)fields, (u32)&back) == 1 && back <= t && t - back < 10000u,
              "RtlTimeFieldsToTime (aller et retour a la milliseconde)", (u32)(t - back), 0);
    }
    {
        /* 19 December 2026, 21:30:15.250, a Saturday. */
        u16 known[8] = {2026, 12, 19, 21, 30, 15, 250, 0}, out[8];
        u64 v = 0;
        check(RtlTimeFieldsToTime((u32)known, (u32)&v) == 1, "RtlTimeFieldsToTime (19/12/2026)", 0, 0);
        RtlTimeToTimeFields((u32)&v, (u32)out);
        check(out[0] == 2026u && out[1] == 12u && out[2] == 19u && out[3] == 21u && out[4] == 30u && out[5] == 15u &&
                  out[6] == 250u && out[7] == 6u,
              "19/12/2026 21:30:15.250, un samedi", out[2], out[7]);
        u16 leap_day[8] = {2000, 2, 29, 0, 0, 0, 0, 0};
        check(RtlTimeFieldsToTime((u32)leap_day, (u32)&v) == 1, "29 fevrier 2000 existe", 0, 0);
        u16 bad[8] = {2001, 2, 29, 0, 0, 0, 0, 0};
        check(RtlTimeFieldsToTime((u32)bad, (u32)&v) == 0, "29 fevrier 2001 n'existe pas", 0, 0);
        v = 0;
        RtlTimeToTimeFields((u32)&v, (u32)out);
        check(out[0] == 1601u && out[1] == 1u && out[2] == 1u && out[7] == 1u, "le temps 0 : lundi 1er janvier 1601",
              out[0], out[7]);
    }

    /* The variables. */
    {
        u32 ticks = KeTickCount;
        u64 it0 = KeQueryInterruptTime();
        KeDelayExecutionThread(0, 0, (u32)&twenty_ms);
        check(KeTickCount - ticks >= 19u && KeTickCount - ticks <= 22u, "KeTickCount avance (20 ms)",
              KeTickCount - ticks, 20);
        u64 it1 = KeQueryInterruptTime(), it_var = ksystem_time((volatile u32 *)&KeInterruptTime);
        check(it1 - it0 >= 200000u, "KeQueryInterruptTime avance (20 ms)", (u32)(it1 - it0), 200000);
        check(it_var <= it1 && it1 - it_var < 100000u, "la variable KeInterruptTime suit", (u32)(it1 - it_var), 0);
        KeQuerySystemTime((u32)&t);
        u64 st_var = ksystem_time((volatile u32 *)&KeSystemTime);
        check(st_var <= t && t - st_var < 100000u, "la variable KeSystemTime suit", (u32)(t - st_var), 0);
        check(*(volatile u32 *)&KeTimeIncrement == 10000u, "KeTimeIncrement 10000", KeTimeIncrement, 10000);
    }

    /* NtSetSystemTime: 1 January 2030, then the time given back. */
    {
        u16 f2030[8] = {2030, 1, 1, 0, 0, 0, 0, 0}, out[8];
        u64 v = 0, previous = 0, now = 0;
        RtlTimeFieldsToTime((u32)f2030, (u32)&v);
        KeQuerySystemTime((u32)&t);
        check(NtSetSystemTime((u32)&v, (u32)&previous) == 0 && previous >= t, "NtSetSystemTime", (u32)previous, 0);
        KeQuerySystemTime((u32)&now);
        RtlTimeToTimeFields((u32)&now, (u32)out);
        check(out[0] == 2030u && out[1] == 1u && out[2] == 1u, "l'heure mise au 1er janvier 2030", out[0], out[2]);
        NtSetSystemTime((u32)&previous, 0);
    }

    /* KeStallExecutionProcessor(1000): 1 ms of the machine's time at least. */
    a = KeQueryPerformanceCounter();
    KeStallExecutionProcessor(1000);
    b = KeQueryPerformanceCounter();
    check(b - a >= 733000u, "KeStallExecutionProcessor (1 ms)", (u32)(b - a), 733000);
    return failures;
}
