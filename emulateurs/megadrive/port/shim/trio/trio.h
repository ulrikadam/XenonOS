/* MD.XOA: Mednafen's trio (its printf) is the C library's. GPL-2.0. */
#ifndef MD_SHIM_TRIO_H
#define MD_SHIM_TRIO_H
#include <stdio.h>
#define trio_snprintf snprintf
#define trio_vprintf vprintf
#define trio_vsnprintf vsnprintf
#endif
