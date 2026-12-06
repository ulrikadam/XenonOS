/* LECTEUR.XOA's own small C library: see stdint.h. */
#ifndef LECTEUR_STRING_H
#define LECTEUR_STRING_H
#include <stddef.h>
void *memcpy(void *to, const void *from, size_t bytes);
void *memmove(void *to, const void *from, size_t bytes);
void *memset(void *to, int value, size_t bytes);
int memcmp(const void *a, const void *b, size_t bytes);
size_t strlen(const char *text);
char *strchr(const char *text, int c);
void *memchr(const void *from, int c, size_t bytes);
char *strdup(const char *text);
#endif
