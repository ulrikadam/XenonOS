/* MD.XOA, the XenonOS port of Mednafen's Mega Drive module: what the port's own files share. GPL-2.0. */
#ifndef MD_PORT_H
#define MD_PORT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The C library (libc.c, copied from SMS.XOA's, itself N64.XOA's and VIDEO.XOA's): its memory, a stop, the time.
 * Only on the console: on the PC the program uses the PC's own library. */
void video_heap(void *base, size_t bytes);
uint32_t video_heap_used(void);
uint32_t video_heap_most(void);
uint32_t video_heap_failures(void);
void video_fatal(const char *why) __attribute__((noreturn));
uint32_t video_milliseconds(void);
/* region.c (from XNES 1.3, as SMS.XOA's): 1 when the file's name says the game is European. */
uint32_t md_european(const char *name);
#ifdef __cplusplus
}
#endif
#endif
