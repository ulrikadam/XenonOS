/* VIDEO.XOA's own small C library: see stdint.h. As in a release build
 * (NDEBUG): FFmpeg checks what it reads with its own av_assert. */
#undef assert
#define assert(condition) ((void)0)
#ifndef static_assert
#define static_assert _Static_assert
#endif
