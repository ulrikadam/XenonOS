/* VIDEO.XOA's own small C library: see stdint.h. A program has no files of
 * its own to write: stdout and stderr go nowhere (FFmpeg's messages are
 * caught by the program itself, av_log_set_callback), and only the
 * formatting functions do real work. */
#ifndef VIDEO_STDIO_H
#define VIDEO_STDIO_H
#ifdef __cplusplus
extern "C" {                    /* N64.XOA: the RSP's .cpp files. */
#endif
#include <stddef.h>
#include <stdarg.h>
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define BUFSIZ 1024
typedef struct video_file FILE;
extern FILE *stderr, *stdout, *stdin;
int snprintf(char *out, size_t size, const char *format, ...) __attribute__((format(printf, 3, 4)));
int vsnprintf(char *out, size_t size, const char *format, va_list list);
int sprintf(char *out, const char *format, ...) __attribute__((format(printf, 2, 3)));
int vsprintf(char *out, const char *format, va_list list);
int printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
int vprintf(const char *format, va_list list);
int fprintf(FILE *file, const char *format, ...) __attribute__((format(printf, 2, 3)));
int vfprintf(FILE *file, const char *format, va_list list);
int sscanf(const char *text, const char *format, ...);
int puts(const char *text);
int fputs(const char *text, FILE *file);
int fputc(int c, FILE *file);
int putchar(int c);
int fflush(FILE *file);
/* No file can be opened: these always fail. */
FILE *fopen(const char *path, const char *mode);
FILE *fdopen(int descriptor, const char *mode);
int fclose(FILE *file);
size_t fread(void *out, size_t size, size_t count, FILE *file);
size_t fwrite(const void *data, size_t size, size_t count, FILE *file);
char *tempnam(const char *folder, const char *prefix);
/* N64.XOA: these fail too (no file is ever open). */
char *fgets(char *out, int size, FILE *file);
int fseek(FILE *file, long offset, int whence);
long ftell(FILE *file);
#ifdef __cplusplus
}
#endif
#endif
