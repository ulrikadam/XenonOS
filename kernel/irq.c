#include "irq.h"

/* See include/irq.h. Each thread writes only its own entries, whole words:
 * the kernel reads them without any lock. */
static struct {
    volatile u32 ticks[XO_IRQ_THREADS];
    volatile u32 stopped[XO_IRQ_THREADS];
    volatile u32 wakes[XO_IRQ_THREADS], wake_last[XO_IRQ_THREADS];
    volatile u32 first_srr0[XO_IRQ_THREADS], first_srr1[XO_IRQ_THREADS];
} irq;
static volatile u32 pace = XO_IRQ_HZ;

u32 xo_irq_reload(u32 now) {
    /* Just after zero the decrementer holds a small negative number: the
     * next interrupt is due one period after zero, not after now. A value
     * that is not in that range (the very first interrupt, or a thread
     * held up for more than a period) starts a whole period afresh. */
    u32 period = XO_TIMEBASE_HZ / pace;
    int next = (int)now + (int)period;
    if ((int)now >= 0 || next <= 0) return period;
    return (u32)next;
}

void xo_irq_rate(u32 hz) { pace = hz < 10u ? 10u : hz > 2000u ? 2000u : hz; }
u32 xo_irq_hz(void) { return pace; }
u32 xo_irq_may_pause(u32 now) { return (int)now > (int)XO_IRQ_PAUSE_MARGIN; }

u32 xo_irq_taken(u32 thread, u32 vector) {
    thread &= XO_IRQ_THREADS - 1u;
    if (vector == XO_VECTOR_TIMER) {
        irq.ticks[thread] = irq.ticks[thread] + 1u;
        return XO_IRQ_GO_ON;
    }
    if (!irq.stopped[thread]) irq.stopped[thread] = vector ? vector : 1u;
    return XO_IRQ_MASK;
}

u32 xo_irq_ticks(u32 thread) { return thread < XO_IRQ_THREADS ? irq.ticks[thread] : 0; }
u32 xo_irq_stopped(u32 thread) { return thread < XO_IRQ_THREADS ? irq.stopped[thread] : 0; }

void xo_irq_woken(u32 thread, u32 srr0, u32 srr1) {
    thread &= XO_IRQ_THREADS - 1u;
    if (!irq.wakes[thread]) {
        irq.first_srr0[thread] = srr0;
        irq.first_srr1[thread] = srr1;
    }
    irq.wake_last[thread] = srr1;
    irq.wakes[thread] = irq.wakes[thread] + 1u;
}

u32 xo_irq_wakes(u32 thread) { return thread < XO_IRQ_THREADS ? irq.wakes[thread] : 0; }
u32 xo_irq_wake_last(u32 thread) { return thread < XO_IRQ_THREADS ? irq.wake_last[thread] : 0; }
u32 xo_irq_wake_first(u32 thread, u32 *srr0) {
    if (thread >= XO_IRQ_THREADS) return 0;
    if (srr0) *srr0 = irq.first_srr0[thread];
    return irq.first_srr1[thread];
}

static struct { volatile u32 ticks, left, at; } user[XO_IRQ_THREADS];

void xo_irq_user(u32 thread, u32 at, u32 left) {
    thread &= XO_IRQ_THREADS - 1u;
    user[thread].at = at;
    if (left) user[thread].left = user[thread].left + 1u;
    user[thread].ticks = user[thread].ticks + 1u;
}

u32 xo_irq_user_ticks(u32 thread) { return thread < XO_IRQ_THREADS ? user[thread].ticks : 0; }
u32 xo_irq_user_left(u32 thread) { return thread < XO_IRQ_THREADS ? user[thread].left : 0; }
u32 xo_irq_user_at(u32 thread) { return thread < XO_IRQ_THREADS ? user[thread].at : 0; }

void xo_irq_user_reset(u32 thread) {
    if (thread < XO_IRQ_THREADS) user[thread].ticks = user[thread].left = user[thread].at = 0;
}

static struct { volatile u32 armed, count, none, at, odd_seen, odd, odd_after; } signal[XO_IRQ_THREADS];
static struct { volatile u32 armed, count, first, at; } clock[XO_IRQ_THREADS];
static struct { volatile u32 armed, count, serve; } smc[XO_IRQ_THREADS];
static struct { volatile u32 armed, count, serve; } hdd[XO_IRQ_THREADS];
static struct { volatile u32 armed, count; } dvd[XO_IRQ_THREADS];
/* V1.9.0: the devices served, one bit a number (number / 4), and their counts. */
static struct { volatile u32 served, count[32]; } device[XO_IRQ_THREADS];

static u32 servable(u32 number) {
    return number == XO_IRQ_DVD || number == XO_IRQ_OHCI0 || number == XO_IRQ_EHCI0 || number == XO_IRQ_OHCI1
           || number == XO_IRQ_EHCI1 || number == XO_IRQ_ENET || number == XO_IRQ_GRAPHICS;
}

void xo_irq_device_serve(u32 thread, u32 number, u32 on) {
    if (thread >= XO_IRQ_THREADS || !servable(number)) return;
    u32 bit = 1u << (number / 4u);
    if (on) {
        device[thread].count[number / 4u] = 0;
        device[thread].served = device[thread].served | bit;
    } else {
        device[thread].served = device[thread].served & ~bit;
    }
}

u32 xo_irq_device_serving(u32 thread, u32 number) {
    return thread < XO_IRQ_THREADS && number < 0x80u && (device[thread].served >> (number / 4u) & 1u);
}

u32 xo_irq_devices_served(u32 thread) { return thread < XO_IRQ_THREADS ? device[thread].served : 0; }

u32 xo_irq_device_count(u32 thread, u32 number) {
    return thread < XO_IRQ_THREADS && number < 0x80u ? device[thread].count[number / 4u] : 0;
}

void xo_irq_signal_arm(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) signal[thread].count = signal[thread].none = signal[thread].at = signal[thread].odd_seen = signal[thread].odd
                = signal[thread].odd_after = 0;
    signal[thread].armed = on ? 1u : 0u;
}

u32 xo_irq_signal_armed(u32 thread) { return thread < XO_IRQ_THREADS && signal[thread].armed; }

void xo_irq_clock_arm(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) {
        clock[thread].count = clock[thread].first = clock[thread].at = 0;
        signal[thread].none = signal[thread].odd_seen = signal[thread].odd = signal[thread].odd_after = 0;
    }
    clock[thread].armed = on ? 1u : 0u;
}

u32 xo_irq_clock_armed(u32 thread) { return thread < XO_IRQ_THREADS && clock[thread].armed; }

void xo_irq_smc_arm(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) {
        smc[thread].count = 0;
        signal[thread].none = signal[thread].odd_seen = signal[thread].odd = signal[thread].odd_after = 0;
    }
    smc[thread].armed = on ? 1u : 0u;
    smc[thread].serve = 0;
}

void xo_irq_smc_serve(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    xo_irq_smc_arm(thread, on);
    smc[thread].serve = on ? 1u : 0u;
}

u32 xo_irq_smc_serving(u32 thread) { return thread < XO_IRQ_THREADS && smc[thread].serve; }

void xo_irq_hdd_arm(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) {
        hdd[thread].count = 0;
        signal[thread].none = signal[thread].odd_seen = signal[thread].odd = signal[thread].odd_after = 0;
    }
    hdd[thread].armed = on ? 1u : 0u;
    hdd[thread].serve = 0;
}

void xo_irq_hdd_serve(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) hdd[thread].count = 0;
    hdd[thread].serve = on ? 1u : 0u;
    hdd[thread].armed = on ? 1u : 0u;
}

u32 xo_irq_hdd_serving(u32 thread) { return thread < XO_IRQ_THREADS && hdd[thread].serve; }

u32 xo_irq_hdd_armed(u32 thread) { return thread < XO_IRQ_THREADS && hdd[thread].armed; }

u32 xo_irq_smc_armed(u32 thread) { return thread < XO_IRQ_THREADS && smc[thread].armed; }

void xo_irq_dvd_arm(u32 thread, u32 on) {
    if (thread >= XO_IRQ_THREADS) return;
    if (on) {
        dvd[thread].count = 0;
        signal[thread].none = signal[thread].odd_seen = signal[thread].odd = signal[thread].odd_after = 0;
    }
    dvd[thread].armed = on ? 1u : 0u;
}

u32 xo_irq_dvd_armed(u32 thread) { return thread < XO_IRQ_THREADS && dvd[thread].armed; }

u32 xo_irq_external(u32 thread, u32 number, u32 now) {
    thread &= XO_IRQ_THREADS - 1u;
    u32 armed = signal[thread].armed || clock[thread].armed || smc[thread].armed || hdd[thread].armed
             || dvd[thread].armed || device[thread].served;
    if (number < 0x80u && (device[thread].served >> (number / 4u) & 1u)) {        /* V1.9.0. */
        device[thread].count[number / 4u] = device[thread].count[number / 4u] + 1u;
        return XO_IRQ_GO_ON;
    }
    if (hdd[thread].armed && number == XO_IRQ_HDD && (hdd[thread].serve || hdd[thread].count < XO_IRQ_HDD_LIMIT)) {
        hdd[thread].count = hdd[thread].count + 1u;
        return XO_IRQ_GO_ON;
    }
    if (dvd[thread].armed && number == XO_IRQ_DVD && dvd[thread].count < XO_IRQ_DVD_LIMIT) {
        dvd[thread].count = dvd[thread].count + 1u;
        return XO_IRQ_GO_ON;
    }
    if (smc[thread].armed && number == XO_IRQ_SMC && (smc[thread].serve || smc[thread].count < XO_IRQ_SMC_LIMIT)) {
        smc[thread].count = smc[thread].count + 1u;
        return XO_IRQ_GO_ON;
    }
    if (clock[thread].armed && number == XO_IRQ_CLOCK && clock[thread].count < XO_IRQ_CLOCK_LIMIT) {
        if (!clock[thread].count) clock[thread].first = now;
        clock[thread].at = now;
        clock[thread].count = clock[thread].count + 1u;
        return XO_IRQ_GO_ON;
    }
    if (signal[thread].armed && number == XO_IRQ_SIGNAL && signal[thread].count < XO_IRQ_SIGNAL_LIMIT) {
        signal[thread].at = now;
        signal[thread].count = signal[thread].count + 1u;
        return XO_IRQ_GO_ON;
    }
    if (armed && number == XO_IRQ_NOTHING && (smc[thread].serve || signal[thread].none < XO_IRQ_SIGNAL_LIMIT)) {
        signal[thread].none = signal[thread].none + 1u;
        return XO_IRQ_GO_ON;
    }
    if (armed && !signal[thread].odd_seen) {                    /* Kept to learn from (M72). */
        signal[thread].odd = number;
        signal[thread].odd_after = signal[thread].count;
        signal[thread].odd_seen = 1;
    }
    return xo_irq_taken(thread, XO_VECTOR_EXTERNAL);           /* Not expected: as before. */
}

u32 xo_irq_signals(u32 thread) { return thread < XO_IRQ_THREADS ? signal[thread].count : 0; }
u32 xo_irq_signal_none(u32 thread) { return thread < XO_IRQ_THREADS ? signal[thread].none : 0; }
u32 xo_irq_signal_at(u32 thread) { return thread < XO_IRQ_THREADS ? signal[thread].at : 0; }
u32 xo_irq_clocks(u32 thread) { return thread < XO_IRQ_THREADS ? clock[thread].count : 0; }
u32 xo_irq_clock_first(u32 thread) { return thread < XO_IRQ_THREADS ? clock[thread].first : 0; }
u32 xo_irq_clock_at(u32 thread) { return thread < XO_IRQ_THREADS ? clock[thread].at : 0; }
u32 xo_irq_smcs(u32 thread) { return thread < XO_IRQ_THREADS ? smc[thread].count : 0; }
u32 xo_irq_hdds(u32 thread) { return thread < XO_IRQ_THREADS ? hdd[thread].count : 0; }
u32 xo_irq_dvds(u32 thread) { return thread < XO_IRQ_THREADS ? dvd[thread].count : 0; }
u32 xo_irq_signal_odd(u32 thread, u32 *number, u32 *after) {
    if (thread >= XO_IRQ_THREADS || !signal[thread].odd_seen) return 0;
    if (number) *number = signal[thread].odd;
    if (after) *after = signal[thread].odd_after;
    return 1;
}

void xo_irq_reset(void) {
    for (u32 i = 0; i < XO_IRQ_THREADS; ++i)
        irq.ticks[i] = irq.stopped[i] = irq.wakes[i] = irq.wake_last[i] = irq.first_srr0[i] = irq.first_srr1[i] = 0;
}
