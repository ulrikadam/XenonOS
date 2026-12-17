/* VIDEO.XOA's own small C library: see stdint.h. The memory comes from
 * the kernel (memory_take), handed out by libc.c's allocator. */
#ifndef VIDEO_STDLIB_H
#define VIDEO_STDLIB_H
#ifdef __cplusplus
extern "C" {                    /* N64.XOA: the RSP's .cpp files. */
#endif
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7fffffff
typedef struct { int quot, rem; } div_t;
typedef struct { long quot, rem; } ldiv_t;
typedef struct { long long quot, rem; } lldiv_t;
void *malloc(size_t bytes);
void *calloc(size_t count, size_t bytes);
void *realloc(void *old, size_t bytes);
void free(void *block);
void *aligned_alloc(size_t alignment, size_t bytes);
int posix_memalign(void **out, size_t alignment, size_t bytes);
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t count, size_t size, int (*compare)(const void *, const void *));
int abs(int value);
long labs(long value);
long long llabs(long long value);
div_t div(int a, int b);
int atoi(const char *text);
long atol(const char *text);
long long atoll(const char *text);
double atof(const char *text);
long strtol(const char *text, char **end, int base);
unsigned long strtoul(const char *text, char **end, int base);
long long strtoll(const char *text, char **end, int base);
unsigned long long strtoull(const char *text, char **end, int base);
double strtod(const char *text, char **end);
float strtof(const char *text, char **end);
char *getenv(const char *name);
int rand(void);
void srand(unsigned seed);
_Noreturn void abort(void);
_Noreturn void exit(int status);
int atexit(void (*function)(void));
#ifndef alloca
#define alloca(bytes) __builtin_alloca(bytes)
#endif
#ifdef __cplusplus
}
#endif
#endif
