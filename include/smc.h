#ifndef XENONOS_SMC_H
#define XENONOS_SMC_H
#include "xenonos.h"

/* Asks the system management controller to power the console off, like its
 * power button. Returns 0 when the request was sent, 1 on timeout. */
u32 xo_smc_power_off(void);

/* Asks the controller for its four temperature sensors, in whole degrees
 * Celsius: processor, graphics chip, memory (EDRAM), motherboard. Read
 * only: nothing is set, the controller keeps driving the fans by itself.
 * Returns 0 when read, 1 when the controller is not ready, 2 when it does
 * not answer, 3 when the answer is not believable. */
u32 xo_smc_sensors(u32 degrees[4]);

/* Asks the controller which video cable is plugged (message 0x0f, read
 * only). Same return codes; the answer is a code, see kernel/hardware.c. */
u32 xo_smc_cable(u32 *code);

/* Asks the controller for its clock (message 0x04, read only, as
 * libxenon's gettimeofday does): seconds and milliseconds since 15
 * November 2001, 0 h, universal time. Same return codes as the sensors.
 * The clock is never set from here. */
#define XO_SMC_CLOCK_BASE 1005782400u   /* That day, in seconds since 1970. */
u32 xo_smc_clock(u32 *seconds, u32 *milliseconds);

/* A date, from seconds since 1970 (universal time). */
struct xo_date {
    u32 year, month, day, hour, minute, second;
    u32 weekday;                        /* 0 Sunday ... 6 Saturday. */
};
void xo_date_from_seconds(u32 seconds, struct xo_date *out);

/* What the controller says by itself (messages that start with 0x83): a
 * button of the console, a key of the remote control, the disc tray. The
 * three kinds are those libxenon tells apart (xenon_smc_handle_bulk);
 * anything else is kept as XO_SMC_OTHER. They are only read: nothing is
 * answered. xo_smc_poll takes what is waiting; xo_smc_event hands the
 * messages over one by one, oldest first, and returns 0 when none is left. */
enum { XO_SMC_OTHER, XO_SMC_POWER, XO_SMC_REMOTE, XO_SMC_TRAY };
struct xo_smc_event {
    u32 kind;
    u32 code;                           /* Second byte of the message. */
    u32 first, second;                  /* Third and fourth bytes; a remote key is in `second`. */
};
u32 xo_smc_poll(void);                  /* How many messages it took, four at most. */
u32 xo_smc_event(struct xo_smc_event *out);
u32 xo_smc_events_lost(void);           /* Messages dropped because sixteen were already waiting. */

#endif
