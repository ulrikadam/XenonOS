/* VIDEO.XOA's own small C library: see stdint.h. */
#ifndef VIDEO_STRINGS_H
#define VIDEO_STRINGS_H
#include <stddef.h>
int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t most);
#endif
