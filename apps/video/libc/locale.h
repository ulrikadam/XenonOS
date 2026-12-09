/* VIDEO.XOA's own small C library: see stdint.h. The "C" locale only. */
#ifndef VIDEO_LOCALE_H
#define VIDEO_LOCALE_H
#define LC_ALL 0
#define LC_NUMERIC 4
char *setlocale(int category, const char *locale);
#endif
