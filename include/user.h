#ifndef XENONOS_USER_H
#define XENONOS_USER_H
#include "xenonos.h"

/* What a program without rights may ask, and with what (docs/PROTECTION.md).
 * Plain checks and tables, apart from the processor and the devices so that
 * the PC tests run them. Everything here works on the program's own thread,
 * while the program waits: nothing it handed over changes meanwhile.
 * Each function takes the program first: its pages and its loans are its
 * own, and one that does not exist is refused. */

/* The place in memory of `bytes` bytes at a program's address, or 0: every
 * page of them must have been given to the program to write, one after the
 * other in memory too, and the address must be a multiple of `align`. */
u32 xo_user_memory(u32 program, u32 address, u32 bytes, u32 align);
/* The same for a text: it must end (a zero byte) within XO_USER_TEXT bytes. */
#define XO_USER_TEXT 4096u
u32 xo_user_text(u32 program, u32 address);
/* V1.23.4: the same, and how long the text was found to be (its zero left out): what is read of it later
 * must stop there, since the program's tasks may have changed it meanwhile. */
u32 xo_user_text_long(u32 program, u32 address, u32 *length);

/* Checks a request (its number, then six values) and writes the six values
 * to hand to thread 0, addresses turned into places in memory. Returns 1,
 * or 0 for a request that must not be carried out. Not for the requests
 * the kernel answers itself: exit, info, memory taken and given back. */
u32 xo_user_check(u32 program, const u32 *request, u32 *values);

/* A result a program may end with: the kernel's own codes are not among
 * them, so a program cannot pass for one that was stopped or lost. */
#define XO_USER_CODES 0xfffffff0u
u32 xo_user_result(u32 code);

/* Memory on request. A piece of the distributor's (a place in memory) is
 * shown to the program XO_USER_HEAP_SHIFT higher, and only while it holds
 * it. xo_user_lend returns the program's address, or 0 when the piece or
 * the table has no room for it; xo_user_take_back hides it again and
 * returns the place, or 0 for an address that is not the start of a piece
 * lent: the caller then makes the processor forget its translations before
 * the piece is given back. */
#define XO_USER_HEAP_SHIFT 0x21000000u
#define XO_USER_LOANS 64u
u32 xo_user_can_lend(u32 program, u32 bytes);
u32 xo_user_lend(u32 program, u32 place, u32 bytes);
u32 xo_user_take_back(u32 program, u32 address);
/* Nothing lent to it, no page given. */
void xo_user_reset(u32 program);

/* 1 for a name that ends with ".SAV": a save is reached through the save
 * services only, each program its own. */
u32 xo_user_is_save(const char *name);
/* 1 for the kernel's own save, WIFI.SAV, which holds a secret: it is never
 * a program's, whatever the program is called. */
u32 xo_user_is_kernel_save(const char *name);

#endif
