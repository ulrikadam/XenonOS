#ifndef XENONOS_SMC_H
#define XENONOS_SMC_H
#include "xenonos.h"

/* Asks the system management controller to power the console off, like its
 * power button. Returns 0 when the request was sent, 1 on timeout. */
u32 xo_smc_power_off(void);

#endif
