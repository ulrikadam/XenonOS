/* LECTEUR.XOA's own small C library: see stdint.h. The memory comes from
 * the kernel (memory_take), handed out by the program (main.c). */
#ifndef LECTEUR_STDLIB_H
#define LECTEUR_STDLIB_H
#include <stddef.h>
void *malloc(size_t bytes);
void *calloc(size_t count, size_t bytes);
void *realloc(void *old, size_t bytes);
void free(void *block);
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));
int abs(int value);
#ifndef alloca
#define alloca(bytes) __builtin_alloca(bytes)
#endif
#endif
