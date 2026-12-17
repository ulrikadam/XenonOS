/* VIDEO.XOA's own small C library: see stdint.h. A program opens no file of
 * its own (it reads its document through the kernel): open() always fails. */
#ifndef VIDEO_FCNTL_H
#define VIDEO_FCNTL_H
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0x40
#define O_EXCL 0x80
#define O_TRUNC 0x200
#define O_APPEND 0x400
#define O_NONBLOCK 0x800
#define O_CLOEXEC 0x80000
int open(const char *path, int flags, ...);
#endif
