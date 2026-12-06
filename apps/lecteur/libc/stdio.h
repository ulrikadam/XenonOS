/* LECTEUR.XOA's own small C library: see stdint.h. faad2 writes a few
 * warnings to stderr: the program has nowhere to write them, they are let go. */
#ifndef LECTEUR_STDIO_H
#define LECTEUR_STDIO_H
#include <stddef.h>
typedef struct lecteur_file FILE;
extern FILE *stderr, *stdout;
int printf(const char *format, ...);
int fprintf(FILE *file, const char *format, ...);
#endif
