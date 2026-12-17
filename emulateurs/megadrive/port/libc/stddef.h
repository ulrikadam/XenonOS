/* VIDEO.XOA's own small C library: see stdint.h. */
#ifndef VIDEO_STDDEF_H
#define VIDEO_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef __cplusplus
typedef __WCHAR_TYPE__ wchar_t;
#endif
typedef struct { long long a __attribute__((aligned(8))); double b __attribute__((aligned(8))); } max_align_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define offsetof(type, member) __builtin_offsetof(type, member)
#endif
