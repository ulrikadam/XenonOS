/* LECTEUR.XOA's own small C library: see stdint.h. */
#ifndef LECTEUR_STDDEF_H
#define LECTEUR_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define offsetof(type, member) __builtin_offsetof(type, member)
#endif
