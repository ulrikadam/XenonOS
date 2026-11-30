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

#endif
