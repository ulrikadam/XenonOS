/* VIDEO.XOA's own small C library: see stdint.h and fcntl.h. */
#ifndef VIDEO_SYS_STAT_H
#define VIDEO_SYS_STAT_H
#include <sys/types.h>
#define S_IRUSR 0400
#define S_IWUSR 0200
#define S_IFMT 0170000
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
typedef unsigned mode_t;
struct stat {
    mode_t st_mode;
    off_t st_size;
};
int stat(const char *path, struct stat *out);
int fstat(int descriptor, struct stat *out);
int mkdir(const char *path, mode_t mode);
#endif
