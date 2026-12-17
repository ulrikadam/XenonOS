/* VIDEO.XOA's own small C library: see stdint.h. A program does not know
 * the date: time() answers 0 (1 January 1970), and the broken-down times
 * are computed from it as for UTC. */
#ifndef VIDEO_TIME_H
#define VIDEO_TIME_H
#include <stddef.h>
typedef long long time_t;
typedef long clock_t;
#define CLOCKS_PER_SEC 1000
struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};
struct timespec {
    time_t tv_sec;
    long tv_nsec;
};
time_t time(time_t *out);
clock_t clock(void);
struct tm *gmtime_r(const time_t *when, struct tm *out);
struct tm *localtime_r(const time_t *when, struct tm *out);
struct tm *gmtime(const time_t *when);
struct tm *localtime(const time_t *when);
time_t mktime(struct tm *when);
size_t strftime(char *out, size_t size, const char *format, const struct tm *when);
#endif
