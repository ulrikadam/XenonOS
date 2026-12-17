/* VIDEO.XOA's own small C library: see stdint.h. */
#ifndef VIDEO_STRING_H
#define VIDEO_STRING_H
#ifdef __cplusplus
extern "C" {                    /* N64.XOA: the RSP's .cpp files. */
#endif
#include <stddef.h>
void *memcpy(void *to, const void *from, size_t bytes);
void *memmove(void *to, const void *from, size_t bytes);
void *memset(void *to, int value, size_t bytes);
int memcmp(const void *a, const void *b, size_t bytes);
void *memchr(const void *from, int c, size_t bytes);
size_t strlen(const char *text);
size_t strnlen(const char *text, size_t most);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t most);
char *strcpy(char *to, const char *from);
char *strncpy(char *to, const char *from, size_t most);
char *strcat(char *to, const char *from);
char *strncat(char *to, const char *from, size_t most);
char *strchr(const char *text, int c);
char *strrchr(const char *text, int c);
char *strstr(const char *text, const char *part);
size_t strspn(const char *text, const char *accept);
size_t strcspn(const char *text, const char *reject);
char *strpbrk(const char *text, const char *accept);
char *strdup(const char *text);
char *strndup(const char *text, size_t most);
char *strerror(int number);
char *strtok_r(char *text, const char *separators, char **rest);
int strcoll(const char *a, const char *b);
/* N64.XOA: POSIX's, as glibc's string.h gives them (mupen64-360 includes string.h only). */
#include <strings.h>
#ifdef __cplusplus
}
#endif
#endif
