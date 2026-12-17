/* GB.XOA, the XenonOS port of Gambatte: what the port's own files share. GPL-2.0. */
#ifndef GB_PORT_H
#define GB_PORT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The C library (libc.c, copied from MD.XOA's, itself SMS.XOA's, N64.XOA's and VIDEO.XOA's): its memory, a stop,
 * the time. Only on the console: on the PC the program uses the PC's own library. */
void video_heap(void *base, size_t bytes);
uint32_t video_heap_used(void);
uint32_t video_heap_most(void);
uint32_t video_heap_failures(void);
void video_fatal(const char *why) __attribute__((noreturn));
uint32_t video_milliseconds(void);
/* Seconds since 1 January 1970 (the cartridges' clocks, libc.c's time()): main.c's, from the console's clock. */
long long video_seconds(void);
#ifdef __cplusplus
}
#endif
#endif
