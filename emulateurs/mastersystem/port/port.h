/* SMS.XOA, the XenonOS port of SMS Plus GX: what the port's own files share. GPL-2.0. */
#ifndef SMS_PORT_H
#define SMS_PORT_H
#include <stddef.h>
#include <stdint.h>
/* The C library (libc.c, copied from N64.XOA's, itself VIDEO.XOA's): its memory, a stop, the time. Only on the
 * console: on the PC the program uses the PC's own library. */
void video_heap(void *base, size_t bytes);
uint32_t video_heap_used(void);
uint32_t video_heap_most(void);
uint32_t video_heap_failures(void);
void video_fatal(const char *why) __attribute__((noreturn));
uint32_t video_milliseconds(void);
/* region.c (from XNES 1.3): 1 when the file's name says the game is European (50 pictures a second). */
uint32_t sms_european(const char *name);
#endif
