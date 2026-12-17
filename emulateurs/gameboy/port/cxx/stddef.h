/* MD.XOA: the C library's <stddef.h> from C++: NULL is C++'s (no guard: NULL is set again each time). GPL-2.0. */
#include_next <stddef.h>
#undef NULL
#define NULL __null
